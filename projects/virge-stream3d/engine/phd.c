/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>
#include "phd.h"

enum { TILE = 128, ORIGINS = 3, BACK_X = 5, BACK_Y = 4, CORNERS = 16 };
enum { TILES = PHD_PAGES * ORIGINS * ORIGINS, BACKS = BACK_X * BACK_Y };

/* Kinds of records. A record is a list of 16 bit words that starts with its kind. */
enum { TEXTURE, TEXTURE_KEY, PERSPECTIVE, PERSPECTIVE_KEY, LINE, FLAT, GOURAUD, SHADOW, SPRITE, KINDS };

struct corner { double x, y, g, u, v, w; };	/* u, v: texels */

struct tile {
	unsigned short *pixels;
	int handle, ready;
	unsigned hash;
};

struct phd {
	struct tile tile[TILES], back[BACKS];
	unsigned short background[256];
	unsigned short color[256];	/* of the palette, for textures */
	unsigned char palette[768], shown[768];
	int have_fade;
	unsigned full[3];
	const unsigned char *page[PHD_PAGES];
	double r, g, b;			/* the palette on the screen divided by that of the level */
	double sx, sy, ox, oy;
	const struct phd_scene *s;
	struct phd_stats n;
};

struct phd *phd_open(void) { return calloc(1, sizeof(struct phd)); }

void phd_close(struct phd *p)
{
	int i;

	for (i = 0; i < TILES; i++)
		free(p->tile[i].pixels);
	for (i = 0; i < BACKS; i++)
		free(p->back[i].pixels);
	free(p);
}

void phd_new_textures(struct phd *p)
{
	int i;

	for (i = 0; i < TILES; i++)
		p->tile[i].ready = 0;
}

void phd_stats(struct phd *p, struct phd_stats *out)
{
	*out = p->n;
	memset(&p->n, 0, sizeof(p->n));
}

/* --- Textures */

static int prepare(struct tile *t, struct potok *g)
{
	if (!t->pixels) {
		t->pixels = calloc(TILE * TILE, 2);
		if (!t->pixels)
			return -1;
		t->handle = potok_form(g, t->pixels);
		if (t->handle < 0) {
			free(t->pixels);
			t->pixels = NULL;
			return -1;
		}
	} else {
		potok_changed(g, t->handle);
	}
	return 0;
}

/* A part of 128x128 texels of a page, from a multiple of 64. */
static int texture(struct phd *p, struct potok *g, int page, int ox, int oy)
{
	struct tile *t = &p->tile[(page * ORIGINS + oy) * ORIGINS + ox];
	const unsigned char *from = p->s->page[page] + oy * 64 * 256 + ox * 64;
	int x, y;

	if (t->ready)
		return t->handle;
	if (prepare(t, g))
		return -1;
	for (y = 0; y < TILE; y++)
		for (x = 0; x < TILE; x++)
			t->pixels[y * TILE + x] = p->color[from[y * 256 + x]];
	t->ready = 1;
	p->n.tiles++;
	return t->handle;
}

static unsigned rgb(const unsigned char *c)
{
	return (c[0] & 63) >> 1 << 10 | (c[1] & 63) >> 1 << 5 | (c[2] & 63) >> 1;
}

static void look_at_palette(struct phd *p)
{
	const struct phd_scene *s = p->s;
	unsigned now[3] = { 0 }, *full = p->full, i;

	int changed = memcmp(p->palette, s->palette, 768);
	if (!p->have_fade || changed)
		for (i = 0; i < 256; i++)
			p->background[i] = 0x8000 | rgb(s->palette + 3 * i);
	if (changed || memcmp(p->page, s->page, sizeof(p->page))) {
		memcpy(p->palette, s->palette, 768);
		memcpy(p->page, s->page, sizeof(p->page));
		/* Colour 0 is the hole in textures with holes, and black in the others. */
		for (i = 0; i < 256; i++)
			p->color[i] = rgb(s->palette + 3 * s->light[16 * 256 + i]) | (i ? 0x8000 : 0);
		phd_new_textures(p);
		full[0] = full[1] = full[2] = 0;
		for (i = 0; i < 768; i += 3) {
			full[0] += s->palette[i] & 63;
			full[1] += s->palette[i + 1] & 63;
			full[2] += s->palette[i + 2] & 63;
		}
		p->have_fade = 0;
	}
	/* The game updates these bytes in place. A pointer match cannot detect fades. */
	if (p->have_fade && !memcmp(p->shown, s->shown, sizeof(p->shown)))
		return;
	memcpy(p->shown, s->shown, sizeof(p->shown));
	p->have_fade = 1;
	for (i = 0; i < 768; i += 3) {
		now[0] += s->shown[i] & 63;
		now[1] += s->shown[i + 1] & 63;
		now[2] += s->shown[i + 2] & 63;
	}
	p->r = full[0] ? (double)now[0] / full[0] : 1;
	p->g = full[1] ? (double)now[1] / full[1] : 1;
	p->b = full[2] ? (double)now[2] / full[2] : 1;
}

/* --- Polygons */

static void place(struct phd *p, struct potok_point *q, const struct corner *c, const double color[3])
{
	double m = 2 - c->g * (1 / 4096.);

	p->n.corners++;
	if (m > 1) {
		p->n.bright += m > 1.03;
		m = 1;
	}
	m = m < 0 ? 0 : m;
	q->x = p->ox + c->x * p->sx;
	q->y = p->oy + c->y * p->sy;
	q->u = c->u;
	q->v = c->v;
	q->r = m * color[0];
	q->g = m * color[1];
	q->b = m * color[2];
}

static void textured(struct phd *p, struct potok *g, const struct corner *c, int tex, int key)
{
	double white[3] = { 255.99 * p->r, 255.99 * p->g, 255.99 * p->b };
	struct potok_link *l = potok_link(g, key ? POTOK_HOLES : POTOK_LIGHT, tex);
	int i;

	for (i = 0; i < 3; i++)
		place(p, &l->p[i], &c[i], white);
	p->n.triangles++;
}

/* The card interpolates texels evenly on the screen. A triangle that comes near is cut in the
 * middle of its longest side until the error of that is about a texel. Here u and v are texels,
 * not yet multiplied by w. */
static void perspective(struct phd *p, struct potok *g, const struct corner *c, int tex, int key, int depth)
{
	struct corner m, t[3];
	const struct corner *a, *b;
	double most = 0;
	int i, side = -1;

	/* In the middle of a side the mean value is wrong by d * (wb - wa) / (wa + wb) / 2 texels. */
	for (i = 0; i < 3 && depth < 5; i++) {
		double du, dv, dw, sum, e;

		a = &c[i];
		b = &c[i == 2 ? 0 : i + 1];
		du = a->u - b->u;
		dv = a->v - b->v;
		dw = a->w - b->w;
		sum = a->w + b->w;
		e = (du * du + dv * dv) * dw * dw;
		if (e > 4 * sum * sum && e > most) {
			most = e;
			side = i;
		}
	}
	if (side < 0) {
		textured(p, g, c, tex, key);
		return;
	}
	a = &c[side];
	b = &c[side == 2 ? 0 : side + 1];
	m.w = a->w + b->w;
	most = 1 / m.w;
	m.u = (a->u * a->w + b->u * b->w) * most;
	m.v = (a->v * a->w + b->v * b->w) * most;
	m.w /= 2;
	m.x = (a->x + b->x) / 2;
	m.y = (a->y + b->y) / 2;
	m.g = (a->g + b->g) / 2;
	t[0] = *a;
	t[1] = m;
	t[2] = c[side == 0 ? 2 : side - 1];
	perspective(p, g, t, tex, key, depth + 1);
	t[0] = m;
	t[1] = *b;
	perspective(p, g, t, tex, key, depth + 1);
}

/* First multiple of 64 for a tile that holds all texels, multiples of 128 if possible. */
static int origin(double least, double most)
{
	int o = (int)least >> 6;

	o = o > 2 ? 2 : o < 0 ? 0 : o;
	return (o & 1) && most <= (o + 1) * 64 ? o - 1 : o;
}

static int texture_polygon(struct phd *p, struct potok *g, struct corner *c, int n, int page, int near, int key)
{
	double u0 = 256, v0 = 256, u1 = 0, v1 = 0;
	int i, ox, oy, tex;

	if (page < 0 || page >= PHD_PAGES || !p->s->page[page])
		return 1;
	for (i = 0; i < n; i++) {
		double u = c[i].u, v = c[i].v;

		u0 = u < u0 ? u : u0;
		u1 = u > u1 ? u : u1;
		v0 = v < v0 ? v : v0;
		v1 = v > v1 ? v : v1;
	}
	ox = origin(u0, u1);
	oy = origin(v0, v1);
	tex = texture(p, g, page, ox, oy);
	if (tex < 0)
		return -1;
	for (i = 0; i < n; i++) {
		c[i].u -= 64 * ox;
		c[i].v -= 64 * oy;
	}
	for (i = 1; i + 1 < n; i++) {
		struct corner t[3] = { c[0], c[i], c[i + 1] };

		if (near)
			perspective(p, g, t, tex, key, 0);
		else
			textured(p, g, t, tex, key);
	}
	return 0;
}

static int color_polygon(struct phd *p, struct potok *g, const struct corner *c, int n, int color, double cover)
{
	const unsigned char *e = p->s->shown + 3 * (color & 255);
	double light[3] = { (e[0] & 63) * 4, (e[1] & 63) * 4, (e[2] & 63) * 4 };
	struct potok_point q[3];
	int i;

	place(p, &q[0], &c[0], light);
	place(p, &q[2], &c[1], light);
	for (i = 2; i < n; i++) {
		struct potok_link *l = potok_link(g, cover < 255 ? POTOK_MIX : POTOK_COLOR, -1);

		q[1] = q[2];
		place(p, &q[2], &c[i], light);
		p->n.triangles++;
		l->cover = cover;
		memcpy(l->p, q, sizeof(q));
	}
	return 0;
}

/* A quad one pixel wide; the game draws bars and frames with such lines. */
static int line(struct phd *p, struct potok *g, const short *r)
{
	struct corner c[4] = { { 0 } };
	int wide = abs(r[2] - r[0]) >= abs(r[3] - r[1]), swap = wide ? r[2] < r[0] : r[3] < r[1], i;
	int ax = r[swap ? 2 : 0], ay = r[swap ? 3 : 1], bx = r[swap ? 0 : 2], by = r[swap ? 1 : 3];

	for (i = 0; i < 4; i++)
		c[i].g = 4096;
	c[0].x = ax;
	c[0].y = ay;
	c[1].x = bx + wide;
	c[1].y = by + !wide;
	c[2].x = bx + 1;
	c[2].y = by + 1;
	c[3].x = ax + !wide;
	c[3].y = ay + wide;
	return color_polygon(p, g, c, 4, r[4], 255);
}

static int sprite(struct phd *p, struct potok *g, const short *r)
{
	struct corner c[4];
	unsigned short e[4];	/* page, first texel, size in 1/256 texel */
	int i;

	if (r[4] < 0 || r[4] >= 512)
		return 1;
	memcpy(e, p->s->sprite + 16 * r[4], sizeof(e));
	for (i = 0; i < 4; i++) {
		int right = i == 1 || i == 2, low = i >= 2;

		c[i].x = r[right ? 2 : 0];
		c[i].y = r[low ? 3 : 1];
		c[i].g = r[5];
		c[i].u = (e[1] & 255) + (right ? e[2] * (1 / 256.) : 0);
		c[i].v = (e[1] >> 8) + (low ? e[3] * (1 / 256.) : 0);
	}
	return texture_polygon(p, g, c, 4, e[0], 0, 1);
}

/* 0: drawn, 1: record that is not understood, -1: failed */
static int polygon(struct phd *p, struct potok *g, const short *r)
{
	struct corner c[CORNERS];
	int kind = r[0], n = r[2], i;

	if (kind == LINE)
		return line(p, g, r + 1);
	if (kind == SPRITE)
		return sprite(p, g, r + 1);
	if (kind < 0 || kind >= KINDS || n < 3 || n > CORNERS)
		return 1;
	for (i = 0; i < n; i++) {
		const short *q = r + 3;

		c[i].g = 4096;
		c[i].u = c[i].v = 0;
		c[i].w = 1;
		switch (kind) {
		case TEXTURE:
		case TEXTURE_KEY:
			q += 5 * i;
			c[i].g = q[2];
			c[i].u = (unsigned short)q[3] * (1 / 256.);
			c[i].v = (unsigned short)q[4] * (1 / 256.);
			break;
		case PERSPECTIVE:
		case PERSPECTIVE_KEY: {
			float f[3];

			q += 9 * i;
			c[i].g = q[2];
			memcpy(f, q + 3, sizeof(f));
			if (!(f[0] > 0))
				return 1;
			c[i].w = f[0];
			f[0] = 1 / (256 * f[0]);
			c[i].u = f[1] * f[0];
			c[i].v = f[2] * f[0];
			break;
		}
		case GOURAUD:
			q += 3 * i;
			c[i].g = q[2];
			break;
		default:
			q += 2 * i;
		}
		c[i].x = q[0];
		c[i].y = q[1];
	}
	if (kind <= PERSPECTIVE_KEY)
		return texture_polygon(p, g, c, n, r[1], kind >= PERSPECTIVE, kind & 1);
	if (kind != SHADOW)
		return color_polygon(p, g, c, n, r[1], 255);
	/* Not a colour but the number of a table that makes the picture below darker. */
	return color_polygon(p, g, c, n, 0, r[1] <= 16 ? 0 : (r[1] - 16) * 16);
}

/* --- What the game drew itself: menus lie on a picture, the 3D view lies on black. */

static int below(struct phd *p, struct potok *g)
{
	const struct phd_scene *s = p->s;
	const unsigned *w = (const unsigned *)s->picture;
	unsigned any = 0;
	int i, x, y, tx, ty, step = s->width > 320 ? 2 : 1;
	struct corner c[4];

	if (s->below >= 0) {
		const double white[3] = { 255, 255, 255 };
		struct potok_link *l = potok_link(g, POTOK_RECALL, s->below);
		struct corner q = { 0 };

		q.g = s->shade * 256;
		place(p, &l->p[0], &q, white);
		p->n.recalled++;
		return 0;
	}
	for (i = 0; i < s->width * s->height / 4 && !any; i += 64)
		any = w[i] | w[i + 21] | w[i + 43];
	memset(c, 0, sizeof(c));
	for (i = 0; i < 4; i++) {
		c[i].x = i == 1 || i == 2 ? s->width : 0;
		c[i].y = i >= 2 ? s->height : 0;
		c[i].x -= s->left;
		c[i].y -= s->top;
		c[i].g = 4096;
	}
	if (!any || s->width / step > BACK_X * TILE || s->height / step > BACK_Y * TILE) {
		const double black[3] = { 0, 0, 0 };

		for (i = 0; i < 2; i++) {
			struct potok_link *l = potok_link(g, POTOK_COLOR, -1);

			place(p, &l->p[0], &c[0], black);
			place(p, &l->p[1], &c[1 + i], black);
			place(p, &l->p[2], &c[2 + i], black);
		}
		return 0;
	}
	p->n.pictures++;
	for (ty = 0; ty * TILE * step < s->height; ty++)
		for (tx = 0; tx * TILE * step < s->width; tx++) {
			struct tile *t = &p->back[ty * BACK_X + tx];
			unsigned hash = 1;
			int wide = s->width / step - tx * TILE, high = s->height / step - ty * TILE;

			wide = wide > TILE ? TILE : wide;
			high = high > TILE ? TILE : high;
			for (y = 0; y < high; y++) {
				const unsigned char *from = s->picture + ((ty * TILE + y) * s->width + tx * TILE) * step;

				for (x = 0; x < wide * step / 4; x++)
					hash = (hash << 5 | hash >> 27) + ((const unsigned *)from)[x];
			}
			for (i = 0; i < 768; i += 4) {
				unsigned v;

				memcpy(&v, s->palette + i, 4);
				hash = (hash << 5 | hash >> 27) + v;
			}
			if (!t->ready || t->hash != hash) {
				if (prepare(t, g))
					return -1;
				for (y = 0; y < high; y++)
					for (x = 0; x < wide; x++)
						t->pixels[y * TILE + x] = p->background[
							s->picture[((ty * TILE + y) * s->width + tx * TILE + x) * step]];
				t->hash = hash;
				t->ready = 1;
				p->n.tiles++;
			}
			for (i = 0; i < 4; i++) {
				c[i].u = i == 1 || i == 2 ? wide : 0;
				c[i].v = i >= 2 ? high : 0;
				c[i].x = (tx * TILE + c[i].u) * step - s->left;
				c[i].y = (ty * TILE + c[i].v) * step - s->top;
			}
			for (i = 0; i < 2; i++) {
				struct corner q[3] = { c[0], c[1 + i], c[2 + i] };

				textured(p, g, q, t->handle, 0);
			}
		}
	return 0;
}

int phd_draw(struct phd *p, struct potok *g, const struct phd_scene *s)
{
	int i, ret;

	if (s->items < 0 || s->items > PHD_MAX_ITEMS || s->width < 320 || s->width > 640 || s->height < 200 ||
	    s->height > 480)
		return -1;
	p->s = s;
	p->sx = 320. / s->width;
	p->sy = 240. / s->height;	/* 200 lines filled the monitor too */
	p->ox = s->left * p->sx;
	p->oy = s->top * p->sy;
	look_at_palette(p);
	if (below(p, g))
		return -1;
	for (i = 0; i < s->items; i++) {
		ret = polygon(p, g, (const short *)(unsigned long)s->item[i][0]);
		if (ret < 0)
			return -1;
		p->n.unknown += ret;
	}
	p->n.polygons += s->items;
	p->n.frames++;
	return 0;
}
