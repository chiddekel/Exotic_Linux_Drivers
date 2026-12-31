/* SPDX-License-Identifier: MIT
 * Rectangles of the 2D engine inside frames (VS3D_RELATE). On the host with the card of
 * tests/card.c, in the guest with the driver. What must come out is computed here pixel by pixel
 * from the meaning of an operation; nothing is taken from the driver or from the model. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../lib/vs3d.h"

enum { W = VS3D_WIDTH, H = VS3D_HEIGHT, SIDE = 128, SURFACES = 3 };
static struct vs3d *g;
static int dma;		/* only then operations after the triangles are possible */
static int passed, failed;
static unsigned short previous[H][W], current[H][W], surface[SURFACES][SIDE][SIDE], seen[H][W];
static int handle[SURFACES];
static unsigned seed = 5;

static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	ok ? passed++ : failed++;
}

static int any(int n)
{
	seed = seed * 1103515245 + 12345;
	return (seed >> 8 & 0xffffff) % n;
}

/* Surfaces of the test: -2 the frame before, -1 this frame, 0.. */
static unsigned short *at(int s, int x, int y)
{
	return s == -2 ? &previous[y][x] : s == -1 ? &current[y][x] : &surface[s][y][x];
}

static int code(int s) { return s == -2 ? VS3D_PREVIOUS : s == -1 ? VS3D_CURRENT : vs3d_slot(g, handle[s]); }

static int add(int dst, int src, struct vs3d_op o)
{
	int x, y, k;

	o.dst = code(dst);
	o.src = code(src);
	if (vs3d_op(g, &o))
		return -1;
	for (y = 0; y < o.h; y++)
		for (x = 0; x < o.w; x++) {
			unsigned short *to = at(dst, o.dx + x, o.dy + y), s = *at(src, o.sx + x, o.sy + y);
			int row = (o.dy + y) & 7, column = (o.dx + x) & 7, out = 0;
			int bit = o.pattern[row / 4] >> (row % 4 * 8) >> (7 - column) & 1;
			unsigned p = bit ? o.fg : o.bg;

			for (k = 0; k < 16; k++)
				out |= (o.rop >> ((p >> k & 1) * 4 + (s >> k & 1) * 2 + (*to >> k & 1)) & 1) << k;
			*to = out;
		}
	return 0;
}

static int begin(void)
{
	/* Two buffers take turns: what is not drawn is from the frame before the last one. */
	memcpy(seen, previous, sizeof(seen));
	memcpy(previous, current, sizeof(seen));
	memcpy(current, seen, sizeof(seen));
	return vs3d_begin(g);
}

/* A rectangle of one colour with triangles. */
static int box(int x0, int y0, int x1, int y1, int c)
{
	/* The card dithers: it adds 0 to 7 before it drops three bits. */
	double r = (c >> 10 & 31) * 8 + 0.5, gr = (c >> 5 & 31) * 8 + 0.5, b = (c & 31) * 8 + 0.5;
	struct vs3d_vertex q[4] = { { x0, y0, 0, 0, r, gr, b }, { x1, y0, 0, 0, r, gr, b },
				    { x1, y1, 0, 0, r, gr, b }, { x0, y1, 0, 0, r, gr, b } };
	struct vs3d_vertex a[3] = { q[0], q[1], q[2] }, d[3] = { q[0], q[2], q[3] };
	int x, y;

	for (y = y0; y < y1; y++)
		for (x = x0; x < x1; x++)
			current[y][x] = c;
	return vs3d_triangle(g, a, -1) || vs3d_triangle(g, d, -1);
}

static int same(void)
{
	const unsigned short *is = &seen[0][0], *want = &current[0][0];
	int i, n = 0;

	if (vs3d_end(g) || vs3d_read(g, &seen[0][0]))
		return 0;
	for (i = 0; i < W * H; i++)
		if (is[i] != want[i] && !n++)
			printf("     first wrong pixel: x %d, y %d, %04x instead of %04x\n", i % W, i / W,
			       is[i], want[i]);
	return !n;
}

/* Both buffers and all surfaces get known contents without counting on an earlier frame. */
static int known(void)
{
	struct vs3d_op fill = { 0 };
	int i, k, ok = 1;

	for (k = 0; k < 2; k++) {
		begin();
		fill.rop = 0xf0;
		fill.fg = 0x1234 + k;
		fill.bg = 0x4a5b;
		fill.pattern[0] = 0x0f1e3c78;
		fill.pattern[1] = 0x55aa9966;
		fill.w = W;
		fill.h = H;
		ok &= !add(-1, -1, fill);
		fill.w = fill.h = SIDE;
		for (i = 0; i < SURFACES; i++) {
			fill.fg = 0x8000 + 0x1357 * (i + 1);
			ok &= !add(i, i, fill);
		}
		ok &= same();
	}
	return ok;
}

static void random_op(struct vs3d_op *o, int *dst, int *src)
{
	int width, height;

	memset(o, 0, sizeof(*o));
	*dst = any(SURFACES + 1) - 1;
	do
		*src = any(SURFACES + 2) - 2;
	while (*src == *dst);
	width = *dst >= 0 || *src >= 0 ? SIDE : W;
	height = *dst >= 0 || *src >= 0 ? SIDE : H;
	o->w = 1 + any(any(3) ? 40 : width);
	o->h = 1 + any(any(3) ? 40 : height);
	o->dx = any((*dst < 0 ? W : SIDE) - o->w + 1);
	o->dy = any((*dst < 0 ? H : SIDE) - o->h + 1);
	o->sx = any((*src < 0 ? W : SIDE) - o->w + 1);
	o->sy = any((*src < 0 ? H : SIDE) - o->h + 1);
	o->rop = any(256);
	o->pattern[0] = any(1 << 24) * 257u;
	o->pattern[1] = any(1 << 24) * 263u;
	o->fg = any(65536);
	o->bg = any(65536);
}

static void test_codes(void)
{
	int rop, i, ok = known();
	struct vs3d_op show = { 0 };

	for (rop = 0; rop < 256 && ok; rop += 32) {
		begin();
		for (i = 0; i < 32; i++) {
			struct vs3d_op o = { 0 };

			o.rop = rop + i;
			o.dx = i % 8 * 40 + 1, o.dy = i / 8 * 30 + 3;
			o.sx = i * 3, o.sy = i * 2;
			o.w = 32, o.h = 24;
			o.pattern[0] = 0x33cc0ff0 + i, o.pattern[1] = 0x12345678;
			o.fg = 0x7c1f, o.bg = 0x03a5;
			ok &= !add(-1, i % SURFACES, o);
		}
		ok &= same();
	}
	result(ok, "all 256 functions of pattern, source and destination");
	begin();
	show.rop = 0xcc;
	show.w = show.h = 128;
	for (i = 0; i < SURFACES - 1; i++) {
		show.dx = 130 * i;
		ok &= !add(-1, i, show);
	}
	result(ok && same(), "surfaces keep their contents between frames");
}

static void test_random(int frames)
{
	int f, i, ok = known();
	char what[80];

	for (f = 0; f < frames && ok; f++) {
		int before = any(20), after = dma ? any(20) : 0;

		begin();
		for (i = 0; i < before; i++) {
			struct vs3d_op o;
			int dst, src;

			random_op(&o, &dst, &src);
			ok &= !add(dst, src, o);
		}
		for (i = any(4); i > 0; i--) {
			int x = any(280), y = any(200);

			ok &= !box(x, y, x + 1 + any(40), y + 1 + any(40), any(32768));
		}
		for (i = 0; i < after; i++) {
			struct vs3d_op o;
			int dst, src;

			random_op(&o, &dst, &src);
			o.flags = VS3D_OP_AFTER;
			ok &= !add(dst, src, o);
		}
		ok &= same();
	}
	sprintf(what, "%d frames of random operations before and after triangles", f);
	result(ok, what);
}

/* The frame before as the texture of this one: what a game needs to go on drawing over it. */
static void test_previous(void)
{
	static const int texel[3][2] = { { 0, 0 }, { 128, 0 }, { 0, 128 } };
	struct vs3d_op copy = { 0 }, keep = { 0 };
	struct vs3d_vertex v[3];
	int ok = known(), i, x, y, wrong = 0;

	begin();
	ok &= !box(0, 0, W, H, 0x1ce7) && !box(100, 50, 164, 114, 0x7fff);
	ok &= same();
	begin();
	copy.rop = 0xcc, copy.w = copy.h = 128, copy.sx = 64, copy.sy = 20;
	ok &= !add(0, -2, copy);
	keep.rop = 0xcc, keep.w = W, keep.h = H;
	ok &= !add(-1, -2, keep);
	for (i = 0; i < 3; i++) {
		v[i].x = v[i].u = texel[i][0];
		v[i].y = v[i].v = texel[i][1];
		v[i].r = v[i].g = v[i].b = 128;
	}
	ok &= !vs3d_triangle_lit(g, v, handle[0]) && !vs3d_end(g) && !vs3d_read(g, &seen[0][0]);
	for (y = 0; y < H; y++)
		for (x = 0; x < W; x++) {
			if (x + y < 126) {	/* inside: half as bright, one texel of tolerance */
				if (x >= 38 && x < 98 && y >= 32 && y < 92)
					wrong += (seen[y][x] & 31) < 14 || (seen[y][x] & 31) > 16;
				else if (x < 34 || y < 28)
					wrong += (seen[y][x] & 31) < 2 || (seen[y][x] & 31) > 4;
			} else if (x + y > 130 || x > 130 || y > 130) {
				wrong += seen[y][x] != current[y][x];
			}
		}
	result(ok && !wrong, "the frame before becomes a texture of this frame");
	memcpy(current, seen, sizeof(seen));
}

/* A surface may not be lost while the texture cache is turned over completely. */
static void test_pinned(void)
{
	static unsigned short t[60][SIDE * SIDE];
	static int tex[60];
	struct vs3d_op o = { 0 };
	int i, k, ok = known(), free_one;

	for (i = 0; i < 60; i++) {
		for (k = 0; k < SIDE * SIDE; k++)
			t[i][k] = 0x8000 | i * 500;
		tex[i] = vs3d_texture(g, t[i]);
	}
	for (i = 0; i < 60; i++) {
		struct vs3d_vertex v[3] = { { 0, 0 }, { 50, 0, 50, 0 }, { 0, 50, 0, 50 } };

		ok &= !vs3d_begin(g) && !vs3d_triangle(g, v, tex[i]) && !vs3d_triangle(g, v, tex[(i + 7) % 60]) &&
		      !vs3d_end(g);
	}
	begin();
	o.rop = 0xcc, o.w = o.h = 128;
	for (i = 0; i < 2; i++) {
		o.dx = 140 * i;
		ok &= !add(-1, i, o);
	}
	result(ok && same(), "surfaces stay while 60 textures go through the cache");
	free_one = vs3d_surface(g);
	vs3d_surface_free(g, free_one);
	begin();
	result(vs3d_slot(g, free_one) < 0, "a freed surface cannot be used");
	vs3d_begin(g);
	result(!box(0, 0, W, H, 3) && same() && vs3d_surface(g) == free_one, "its number is given again");
	vs3d_surface_free(g, free_one);
}

static void test_errors(void)
{
	struct vs3d_op good = { VS3D_CURRENT, VS3D_CURRENT, 0xcc, 0, 0, 0, 20, 0, 10, 10 }, bad[12];
	int i, n = 0, ok = 1;

	for (i = 0; i < 12; i++)
		bad[i] = good;
	bad[n++].dx = 311;
	bad[n++].dy = 231;
	bad[n++].sx = 311;
	bad[n++].sy = 65535;
	bad[n++].w = 0;
	bad[n++].h = 0;
	bad[n++].dst = VS3D_PREVIOUS;
	bad[n++].src = 2;
	bad[n++].dst = VS3D_SLOT(VS3D_TEX_SLOTS);
	bad[n++].sx = 9;			/* overlaps itself */
	bad[n++].flags = 2;
	bad[n++].fg = 0x10000;
	for (i = 0; i < n; i++)
		ok &= !vs3d_begin(g) && !vs3d_op(g, &good) && (vs3d_op(g, &bad[i]) || vs3d_end(g));
	result(ok, "operations outside a surface are rejected");
	vs3d_begin(g);
	good.flags = VS3D_OP_AFTER;
	result((!vs3d_op(g, &good) && !vs3d_end(g)) == dma, dma ? "after the triangles: possible" : "after the triangles: rejected without DMA");
	if (dma)
		begin();	/* that frame has used a buffer */
	good.flags = 0;
	begin();
	ok = !box(0, 0, W, H, 99);
	result(ok && same(), "and nothing of them is in the next frame");
	vs3d_begin(g);
	good.dst = vs3d_slot(g, vs3d_texture(g, &seen[0][0]));
	result(vs3d_op(g, &good) < 0, "a texture cannot be a destination");
	vs3d_begin(g);
	for (i = 0, good.dst = VS3D_CURRENT; i < VS3D_MAX_OPS; i++)
		ok &= !vs3d_op(g, &good);
	result(ok && vs3d_op(g, &good) < 0 && !vs3d_end(g), "64 operations fit, not more");
}

int main(int argc, char **argv)
{
	const char *config = argc > 1 ? argv[1] : "ALL+clock";
	int i;

	g = vs3d_open(vs3d_config_find(config));
	if (!g)
		return 1;
	dma = vs3d_config_find(config)->dma;
	for (i = 0; i < SURFACES; i++)
		handle[i] = vs3d_surface(g);
	test_codes();
	test_random(argc > 2 ? atoi(argv[2]) : 60);
	test_previous();
	test_pinned();
	test_errors();
	vs3d_close(g);
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
