/* SPDX-License-Identifier: MIT */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "scene.h"

#define SECTION 2.0		/* corridor section length */
#define VISIBLE 11		/* sections; two textures each, 24 allowed per frame */
#define SPEED 0.4		/* per frame: two new textures every five frames */
#define NEAR 0.25
#define FOCAL 200.0

static const struct { const char *name; int grid, textures; } variants[] = {
	{ "small", 4, 96 }, { "medium", 2, 96 }, { "large", 1, 96 }, { "16MB", 2, 512 },
};

struct point { double x, y, z, u, v; };

/* Integer noise: the same on every machine. */
static void make_texture(unsigned short *p, int n)
{
	unsigned seed = n * 7919 + 17;
	int x, y, hue = n % 6, brick = 16 + 8 * (n % 3);

	for (y = 0; y < 128; y++)
		for (x = 0; x < 128; x++) {
			int row = y / brick, c, r, g, b;
			int joint = y % brick < 2 || (x + (row & 1) * brick) % (2 * brick) < 2;

			seed = seed * 1103515245 + 12345;
			c = joint ? 8 : 16 + (int)(seed >> 16 & 7) + (row * 5 + n) % 7;
			r = hue == 0 || hue == 3 || hue == 4 ? c : c / 2;
			g = hue == 1 || hue == 3 || hue == 5 ? c : c / 2;
			b = hue == 2 || hue == 4 || hue == 5 ? c : c / 2;
			p[y * 128 + x] = 0x8000 | r << 10 | g << 5 | b;
		}
}

static unsigned hash(unsigned h, const void *data, unsigned n)
{
	const unsigned char *p = data;

	while (n--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

int scene_open(struct scene *s, void *to, const char *name)
{
	int i;
	unsigned v = SCENE_VERSION;

	memset(s, 0, sizeof(*s));
	for (i = 0; i < (int)(sizeof(variants) / sizeof(*variants)); i++)
		if (!strcmp(variants[i].name, name)) {
			s->name = variants[i].name;
			s->grid = variants[i].grid;
			s->textures = variants[i].textures;
		}
	if (!s->name) {
		fprintf(stderr, "unknown scene \"%s\"; use small, medium, large or 16MB\n", name);
		return -1;
	}
	s->pixels = malloc(s->textures * (2 * SCENE_SIDE * SCENE_SIDE));
	if (!s->pixels)
		return -1;
	s->hash = hash(2166136261u, &v, sizeof(v));
	s->hash = hash(s->hash, &s->grid, sizeof(s->grid));
	for (i = 0; i < s->textures; i++) {
		unsigned short *p = s->pixels + i * (2 * SCENE_SIDE * SCENE_SIDE) / 2;

		make_texture(p, i);
		s->hash = hash(s->hash, p, (2 * SCENE_SIDE * SCENE_SIDE));
		s->tex[i] = scene_form(to, p);
		if (s->tex[i] < 0)
			return -1;
	}
	return 0;
}

void scene_close(struct scene *s)
{
	free(s->pixels);
}

struct camera { double x, y, z, sin, cos; };

static struct camera camera_at(int frame)
{
	struct camera c;
	double t = frame * 0.02, yaw = 0.25 * sin(t * 1.7);

	c.x = 0.4 * sin(t);
	c.y = 0.2 * sin(t * 2.3);
	c.z = frame * SPEED;
	c.sin = sin(yaw);
	c.cos = cos(yaw);
	return c;
}

static int triangle(void *to, const struct camera *cam, const struct point *a,
		    const struct point *b, const struct point *c, int tex)
{
	const struct point *in[3] = { a, b, c };
	struct point p[3], q[4];
	struct scene_point v[4], t[3];
	int i, n = 0;

	for (i = 0; i < 3; i++) {
		double x = in[i]->x - cam->x, z = in[i]->z - cam->z;

		p[i] = *in[i];
		p[i].x = x * cam->cos - z * cam->sin;
		p[i].y -= cam->y;
		p[i].z = x * cam->sin + z * cam->cos;
	}
	for (i = 0; i < 3; i++) {
		const struct point *s = &p[i], *e = &p[(i + 1) % 3];

		if (s->z >= NEAR)
			q[n++] = *s;
		if ((s->z < NEAR) != (e->z < NEAR)) {
			double k = (NEAR - s->z) / (e->z - s->z);

			q[n].x = s->x + k * (e->x - s->x);
			q[n].y = s->y + k * (e->y - s->y);
			q[n].z = NEAR;
			q[n].u = s->u + k * (e->u - s->u);
			q[n++].v = s->v + k * (e->v - s->v);
		}
	}
	for (i = 0; i < n; i++) {
		memset(&v[i], 0, sizeof(v[i]));
		v[i].x = 160 + FOCAL * q[i].x / q[i].z;
		v[i].y = 120 + FOCAL * q[i].y / q[i].z;
		v[i].u = q[i].u;
		v[i].v = q[i].v;
	}
	for (i = 1; i + 1 < n; i++) {
		t[0] = v[0];
		t[1] = v[i];
		t[2] = v[i + 1];
		if (scene_triangle(to, t, tex))
			return -1;
	}
	return 0;
}

int scene_draw(struct scene *s, void *to, int frame)
{
	/* Corner k to corner k+1: floor, right wall, ceiling, left wall. */
	static const double corner[5][2] = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 }, { -1, 1 } };
	static const struct scene_point sky[6] = {
		{ 0, 0, 0, 0, 16, 16, 40 }, { 320, 0, 0, 0, 16, 16, 40 }, { 320, 240, 0, 0, 0, 0, 8 },
		{ 0, 0, 0, 0, 16, 16, 40 }, { 320, 240, 0, 0, 0, 0, 8 }, { 0, 240, 0, 0, 0, 0, 8 },
	};
	struct camera cam = camera_at(frame);
	int first = (int)floor((cam.z - 0.5) / SECTION), i, wall, a, b, n = s->grid;

	if (first < 0)
		first = 0;
	if (scene_triangle(to, sky, -1) || scene_triangle(to, sky + 3, -1))
		return -1;
	/* Back to front. The walls of one section never cover each other. */
	for (i = first + VISIBLE - 1; i >= first; i--)
		for (wall = 0; wall < 4; wall++) {
			int tex = s->tex[(2 * i + (wall & 1)) % s->textures];
			const double *c0 = corner[wall], *c1 = corner[wall + 1];

			for (b = n - 1; b >= 0; b--)
				for (a = 0; a < n; a++) {
					struct point p[4];
					int k;

					for (k = 0; k < 4; k++) {
						double f = (a + (k == 1 || k == 2)) / (double)n;
						double h = (b + (k >= 2)) / (double)n;

						p[k].x = c0[0] + f * (c1[0] - c0[0]);
						p[k].y = c0[1] + f * (c1[1] - c0[1]);
						p[k].z = (i + h) * SECTION;
						p[k].u = f * 128;
						p[k].v = h * 128;
					}
					if (triangle(to, &cam, &p[0], &p[1], &p[2], tex) ||
					    triangle(to, &cam, &p[0], &p[2], &p[3], tex))
						return -1;
				}
		}
	return 0;
}
