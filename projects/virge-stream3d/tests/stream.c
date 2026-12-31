/* SPDX-License-Identifier: MIT
 * Guest test: 16 MiB of textures on a 2 MiB card (1.5 MiB of it for textures).
 *	vs3d-streamtest */
#include <stdio.h>
#include <string.h>
#include <time.h>
#include "../demos/scene.h"
#include "../lib/vs3d.h"

#define SIZE 40			/* 8 x 3 patches of 40x40 pixels, one texture each */
#define CHECK_FRAMES 192	/* checking every third frame reaches all 512 textures */
#define FLIGHT 1231		/* one flight past all 512 textures, none of them twice */

static int pass, bad;

static void ok(int good, const char *what)
{
	printf("%s %s\n", good ? "ok  " : "FAIL", what);
	good ? pass++ : bad++;
}

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

/* The card may dither: each channel is the texel or one step above it. */
static int shows(unsigned got, unsigned texel)
{
	int shift;

	for (shift = 0; shift < 15; shift += 5) {
		int step = (int)(got >> shift & 31) - (int)(texel >> shift & 31);

		if (step < 0 || step > 1)
			return 0;
	}
	return 1;
}

static int patch(struct vs3d *g, int i, int tex, int off)
{
	float x = i % 8 * SIZE, y = i / 8 * SIZE, o = off;
	struct vs3d_vertex a = { x, y, o, o }, b = { x + SIZE, y, o + SIZE, o },
			   c = { x + SIZE, y + SIZE, o + SIZE, o + SIZE }, d = { x, y + SIZE, o, o + SIZE };
	struct vs3d_vertex t1[3] = { a, b, c }, t2[3] = { a, c, d };

	return vs3d_triangle(g, t1, tex) || vs3d_triangle(g, t2, tex);
}

/* 24 new textures in each frame. Reading back only every third frame keeps the uploads of the
 * other frames overlapped with drawing. */
static void check_pixels(struct vs3d *g, struct scene *s)
{
	static unsigned short image[VS3D_WIDTH * VS3D_HEIGHT];
	static char seen[SCENE_MAX_TEXTURES];
	int f, i, x, y, wrong = 0, count = 0, failed = 0;
	struct vs3d_counters n;

	vs3d_counters(g, &n);
	for (f = 0; f < CHECK_FRAMES && !failed; f++) {
		int off = f * 13 % (128 - SIZE);

		failed = vs3d_begin(g);
		for (i = 0; i < 24 && !failed; i++)
			failed = patch(g, i, s->tex[(f * 24 + i) % s->textures], off);
		failed = failed || vs3d_end(g);
		if (failed || f % 3 != 2)
			continue;
		failed = vs3d_read(g, image);
		for (i = 0; i < 24 && !failed; i++) {
			int tex = (f * 24 + i) % s->textures, errors = 0;
			const unsigned short *p = s->pixels + tex * VS3D_TEX_BYTES / 2;

			for (y = 1; y < SIZE - 1; y++)
				for (x = 1; x < SIZE - 1; x++)
					errors += !shows(image[(i / 8 * SIZE + y) * VS3D_WIDTH + i % 8 * SIZE + x],
							 p[(off + y) * 128 + off + x]);
			if (errors && wrong++ < 5)
				printf("     frame %d, texture %d: %d wrong pixels\n", f, tex, errors);
			if (!errors)
				seen[tex] = 1;
		}
	}
	failed = failed || vs3d_finish(g);
	vs3d_counters(g, &n);
	for (i = 0; i < s->textures; i++)
		count += seen[i];
	printf("     %d of %d textures seen, %u uploads, %u of them while the card was drawing\n",
	       count, s->textures, n.uploads, n.overlapped);
	ok(!failed && !wrong && count == s->textures, "every texture of the 16 MiB is drawn correctly");
	ok(n.uploads == 24 * CHECK_FRAMES, "nothing stays on the card when every frame needs new textures");
}

static double fly(struct vs3d *g, struct scene *s, const char *config, struct vs3d_counters *n)
{
	int f, failed = vs3d_configure(g, vs3d_config_find(config));
	double t;

	vs3d_counters(g, n);
	t = now();
	for (f = 0; f < FLIGHT && !failed; f++)
		failed = vs3d_begin(g) || scene_draw(s, g, f) || vs3d_end(g);
	failed = failed || vs3d_finish(g);
	t = now() - t;
	vs3d_counters(g, n);
	printf("     %-5s %6.1f MiB sent, %5u uploads, %5u overlapped, %5u from the card, %6.1f s, %5.1f frames/s\n",
	       config, n->uploads * (VS3D_TEX_BYTES / 1048576.0), n->uploads, n->overlapped,
	       n->cache_hits, t, FLIGHT / t);
	ok(!failed && n->frames == FLIGHT, "the flight past 16 MiB of textures ends");
	return t;
}

int main(void)
{
	struct vs3d *g = vs3d_open(vs3d_config_find("ALL"));
	struct vs3d_counters base, all;
	struct scene s;

	if (!g || scene_open(&s, g, "16MB")) {
		ok(0, "open the card and make the textures");
	} else {
		ok(s.textures * VS3D_TEX_BYTES == 16 << 20, "the scene has 16 MiB of textures");
		check_pixels(g, &s);
		fly(g, &s, "BASE", &base);
		fly(g, &s, "ALL", &all);
		ok(all.uploads == (unsigned)s.textures, "ALL sends each texture once");
		/* Both flights need the same textures; walls behind the camera need none. */
		ok(base.uploads == all.uploads + all.cache_hits, "BASE sends every texture a frame needs");
	}
	if (g)
		vs3d_close(g);
	printf("VS3D-RESULT pass=%d fail=%d\n", pass, bad);
	return bad != 0;
}
