/* SPDX-License-Identifier: MIT
 * Host tests: triangle setup, packet encoding, validator, ring. Needs no emulator. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "model.h"
#include "../driver/vs3d_core.h"

static int passed, failed;
#define CHECK(cond, ...) do { \
	if (cond) passed++; \
	else { failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

static unsigned char vram[VS3D_VRAM_BYTES];
static unsigned dw[VS3D_MAX_CMD_BYTES / 4];
static unsigned short tex[128 * 128];

static double rnd(double lo, double hi) { return lo + (hi - lo) * (rand() / (double)RAND_MAX); }

static struct vs3d_cmdbuf compile(const struct vs3d_vertex *v, int tris, unsigned base)
{
	struct vs3d_cmdbuf c;
	int i;

	vs3d_cmdbuf_init(&c, dw, sizeof(dw) / 4, 20);
	for (i = 0; i < tris; i++)
		vs3d_emit(&c, v + 3 * i, base);
	return c;
}

static void write_ppm(const char *path, const unsigned short *px)
{
	FILE *f = fopen(path, "wb");
	int i;

	if (!f)
		return;
	fprintf(f, "P6 320 240 255\n");
	for (i = 0; i < 320 * 240; i++) {
		fputc((px[i] >> 10 & 31) * 255 / 31, f);
		fputc((px[i] >> 5 & 31) * 255 / 31, f);
		fputc((px[i] & 31) * 255 / 31, f);
	}
	fclose(f);
}

/* The setup code against the reference. Pixel centres that lie on an edge may differ. */
static void test_images(void)
{
	static unsigned char cover[320 * 240];
	static unsigned short want[320 * 240];
	unsigned short *got = (unsigned short *)(vram + VS3D_BUF0);
	int round, i, textured;
	long pixels = 0, off = 0, color_off = 0;

	for (round = 0; round < 600; round++) {
		struct vs3d_vertex v[3];
		struct vs3d_check ck;
		struct vs3d_cmdbuf c;
		double m = round % 3 == 2 ? 200 : 0;	/* a third of them crosses the edges */

		textured = round & 1;
		for (i = 0; i < 3; i++) {
			v[i].x = rnd(-m, 320 + m);
			v[i].y = rnd(-m, 240 + m);
			v[i].u = rnd(0, 128);
			v[i].v = rnd(0, 128);
			v[i].r = rnd(0, 255);
			v[i].g = rnd(0, 255);
			v[i].b = rnd(0, 255);
		}
		memset(cover, 0, sizeof(cover));
		for (i = 0; i < 320 * 240; i++)
			want[i] = got[i] = 0x8000;
		reference(v, textured ? tex : NULL, cover, want);
		c = compile(v, 1, textured ? VS3D_TEX_BASE : 0);
		CHECK(!vs3d_validate(dw, c.n, &ck), "round %d: code %u dword %u reg %#x value %#x",
		      round, ck.code, ck.dword, ck.reg, ck.value);
		model_run(vram, VS3D_BUF0, dw, c.n);
		for (i = 0; i < 320 * 240; i++) {
			pixels += cover[i];
			if ((want[i] == 0x8000) != (got[i] == 0x8000))
				off++;
			else if (want[i] != got[i]) {
				int dr = abs((want[i] >> 10) - (got[i] >> 10));
				int dg = abs((want[i] >> 5 & 31) - (got[i] >> 5 & 31));
				int db = abs((want[i] & 31) - (got[i] & 31));

				color_off += dr > 1 || dg > 1 || db > 1;
			}
		}
	}
	printf("images: %ld pixels, %ld coverage and %ld colour differences\n", pixels, off, color_off);
	CHECK(pixels > 1000000, "test drew too little");
	CHECK(off <= 2, "coverage differs");
	CHECK(color_off <= 2, "colours differ");
}

/* Narrower than a pixel: the colour can change by more per pixel than the registers hold. The
 * result must then lie between the colour of the long side (black) and the exact colour. */
static void test_thin(void)
{
	static unsigned char cover[320 * 240];
	static unsigned short want[320 * 240];
	unsigned short *got = (unsigned short *)(vram + VS3D_BUF0);
	long pixels = 0, outside = 0, error = 0;
	int round, i;

	for (round = 0; round < 500; round++) {
		double x = rnd(10, 300), w = rnd(0.2, 1);
		struct vs3d_vertex v[3] = { { x, 10, 0, 0, 0, 0, 0 },
					    { x + w, rnd(20, 220), 0, 0, 255, 255, 255 },
					    { x, 230, 0, 0, 0, 0, 0 } };
		struct vs3d_cmdbuf c;

		memset(cover, 0, sizeof(cover));
		for (i = 0; i < 320 * 240; i++)
			want[i] = got[i] = 0x8000;
		reference(v, NULL, cover, want);
		c = compile(v, 1, 0);
		model_run(vram, VS3D_BUF0, dw, c.n);
		for (i = 0; i < 320 * 240; i++)
			if (cover[i] && got[i] != 0x8000) {
				pixels++;
				outside += (got[i] & 31) > (want[i] & 31) + 1;
				error += abs((want[i] & 31) - (got[i] & 31));
			}
	}
	printf("thin triangles: %ld pixels, %ld outside the range, mean error %.1f of 31\n", pixels,
	       outside, (double)error / pixels);
	CHECK(pixels > 10000 && !outside && error < 5 * pixels, "thin triangles have wrong colours");
}

/* A lit texture is the texture times the Gouraud colour, pixel by pixel. */
static void test_lit(void)
{
	struct vs3d_vertex v[3] = { { 20, 15, 0, 0, 255, 0, 40 }, { 300, 40, 128, 0, 0, 255, 90 },
				    { 90, 230, 0, 128, 128, 128, 250 } };
	static unsigned short image[3][320 * 240];
	int k, i, s, wrong = 0, drawn = 0;

	for (k = 0; k < 3; k++) {	/* texture, colour, both */
		struct vs3d_check ck;
		struct vs3d_cmdbuf c;

		memset(vram + VS3D_BUF0, 0, 320 * 240 * 2);
		vs3d_cmdbuf_init(&c, dw, sizeof(dw) / 4, 20);
		c.lit = k == 2;
		vs3d_emit(&c, v, k == 1 ? 0 : VS3D_TEX_BASE);
		CHECK(!vs3d_validate(dw, c.n, &ck) && ck.textures == (k != 1), "lit %d is refused", k);
		model_run(vram, VS3D_BUF0, dw, c.n);
		memcpy(image[k], vram + VS3D_BUF0, sizeof(image[k]));
	}
	for (i = 0; i < 320 * 240; i++)
		for (s = 0; s < 15; s += 5) {
			int texel = image[0][i] >> s & 31, light = (image[1][i] >> s & 31) * 8;
			int got = image[2][i] >> s & 31;

			/* 8-bit values are multiplied; the picture of the light lost its low 3 bits */
			texel = texel << 3 | texel >> 2;

			drawn += got != 0;
			wrong += got < texel * light >> 11 || got > texel * (light + 7) >> 11;
		}
	CHECK(drawn > 10000 && !wrong, "lit textures: %d of %d values are wrong", wrong, drawn);
}

/* The buffer ends after `max` dwords: nothing may be written behind it. */
static void test_overflow(void)
{
	struct vs3d_vertex v[3] = { { 10, 10, 0, 0, 9, 9, 9 }, { 90, 20, 50, 0, 9, 9, 9 },
				    { 30, 90, 0, 50, 9, 9, 9 } };
	unsigned max;

	for (max = 0; max < 80; max++) {
		struct vs3d_cmdbuf c;

		dw[max] = 0x5a5a5a5a;
		vs3d_cmdbuf_init(&c, dw, max, 20);
		vs3d_emit(&c, v, 0);
		vs3d_emit(&c, v, VS3D_TEX_BASE);
		vs3d_emit(&c, v, 0);
		CHECK(dw[max] == 0x5a5a5a5a && c.n <= max && (c.overflow || c.triangles == 3),
		      "a buffer of %u dwords overflows", max);
	}
}

/* A mesh must touch each pixel exactly once: no gaps and no double drawing. */
static void test_mesh(void)
{
	static int count[320 * 240];
	unsigned short *px = (unsigned short *)(vram + VS3D_BUF0);
	struct vs3d_vertex p[9][9], v[6];
	int x, y, i, bad = 0;

	for (y = 0; y < 9; y++)
		for (x = 0; x < 9; x++) {
			memset(&p[y][x], 0, sizeof(p[y][x]));
			p[y][x].x = x * 40 + (x % 8 ? rnd(-12, 12) : x ? 5 : -5);
			p[y][x].y = y * 30 + (y % 8 ? rnd(-9, 9) : y ? 5 : -5);
		}
	for (y = 0; y < 8; y++)
		for (x = 0; x < 8; x++) {
			struct vs3d_cmdbuf c;
			int t;

			v[0] = v[3] = p[y][x];
			v[1] = p[y][x + 1];
			v[2] = v[4] = p[y + 1][x + 1];
			v[5] = p[y + 1][x];
			for (t = 0; t < 2; t++) {
				for (i = 0; i < 320 * 240; i++)
					px[i] = 0x8000;
				c = compile(v + 3 * t, 1, 0);
				model_run(vram, VS3D_BUF0, dw, c.n);
				for (i = 0; i < 320 * 240; i++)
					count[i] += px[i] != 0x8000;
			}
		}
	for (i = 0; i < 320 * 240; i++)
		bad += count[i] != 1;
	/* S11.20 edges are rounded, so a centre almost on an edge can go either way. */
	CHECK(bad <= 4, "%d pixels are not drawn exactly once", bad);
}

/* Triangles that touch every border must not change the memory around the buffer. */
static void test_guards(void)
{
	static const double at[] = { -50, 0, 0.5, 100, 239.5, 240, 319.5, 320, 400 };
	int a, b, i, bad = 0;

	memset(vram, 0xa5, sizeof(vram));
	for (a = 0; a < 729; a++)
		for (b = 0; b < 9; b++) {
			struct vs3d_vertex v[3] = { { 0 } };
			struct vs3d_check ck;
			struct vs3d_cmdbuf c;

			v[0].x = at[a % 9];
			v[0].y = at[a / 9 % 9];
			v[1].x = at[a / 81];
			v[1].y = at[b];
			v[2].x = rnd(-100, 420);
			v[2].y = rnd(-100, 340);
			c = compile(v, 1, 0);
			if (vs3d_validate(dw, c.n, &ck))
				bad++;
			else
				model_run(vram, VS3D_BUF1, dw, c.n);
		}
	CHECK(!bad, "%d buffers rejected", bad);
	for (bad = i = 0; i < (int)sizeof(vram); i++)
		if (i < VS3D_BUF1 || i >= VS3D_BUF1 + VS3D_PITCH * VS3D_HEIGHT)
			bad += vram[i] != 0xa5;
	CHECK(!bad, "%d guard bytes changed", bad);
}

static void test_validator(void)
{
	static const struct { const char *what; unsigned code, n, cmd[12]; } t[] = {
		{ "empty", VS3D_E_NONE, 0, { 0 } },
		{ "image data", VS3D_E_HEADER, 3, { 1u << 31 | 2, 0, 0 } },
		{ "reserved bit", VS3D_E_HEADER, 3, { 1u << 30 | PKT(CMD_SET, 2), CMD_FLAT, 0 } },
		{ "no registers", VS3D_E_HEADER, 1, { PKT(CMD_SET, 0) } },
		{ "one register", VS3D_E_HEADER, 2, { PKT(CMD_SET, 1), CMD_FLAT } },
		{ "too long", VS3D_E_HEADER, 3, { PKT(CMD_SET, 65), CMD_FLAT, 0 } },
		{ "truncated", VS3D_E_TRUNCATED, 3, { PKT(CMD_SET, 3), CMD_FLAT, 0 } },
		{ "destination", VS3D_E_REGISTER, 3, { PKT(DEST_BASE, 2), 0, 0 } },
		{ "clip", VS3D_E_REGISTER, 3, { PKT(CLIP_T_B, 2), 0, 0 } },
		{ "stride", VS3D_E_REGISTER, 3, { PKT(DEST_SRC_STR, 2), 0, 0 } },
		{ "2D engine", VS3D_E_REGISTER, 3, { PKT(0xa500, 2), 0, 0 } },
		{ "DMA base", VS3D_E_REGISTER, 3, { PKT(CDMA_BASE, 2), 0, 0 } },
		{ "past the last register", VS3D_E_REGISTER, 3, { PKT(TY01_Y12 + 4, 2), 0, 0 } },
		{ "TEX_BASE in a display buffer", VS3D_E_VALUE, 3, { PKT(TEX_BASE, 2), VS3D_BUF0, 0 } },
		{ "TEX_BASE unaligned", VS3D_E_VALUE, 3, { PKT(TEX_BASE, 2), VS3D_TEX_BASE + 8, 0 } },
		{ "TEX_BASE past the end", VS3D_E_VALUE, 3, { PKT(TEX_BASE, 2), VS3D_VRAM_BYTES, 0 } },
		{ "TEX_BASE last slot", VS3D_E_NONE, 3,
		  { PKT(TEX_BASE, 2), VS3D_VRAM_BYTES - VS3D_TEX_BYTES, 0 } },
		{ "512x512 texture", VS3D_E_VALUE, 3, { PKT(CMD_SET, 2), CMD_TEX + 0x200, 0 } },
		{ "no clipping", VS3D_E_VALUE, 3, { PKT(CMD_SET, 2), CMD_FLAT & ~2u, 0 } },
		{ "texture offset", VS3D_E_VALUE, 3, { PKT(CMD_SET, 2), CMD_FLAT, 1 } },
		{ "negative x", VS3D_E_VALUE, 3, { PKT(TXS, 2), 1u << 31, 0 } },
		{ "start line 240", VS3D_E_VALUE, 3, { PKT(TXS, 2), 0, 240 } },
		{ "no CMD_SET", VS3D_E_STATE, 4, { PKT(TXS, 3), 0, 9, 10 } },
		{ "smallest triangle", VS3D_E_NONE, 6,
		  { PKT(CMD_SET, 2), CMD_FLAT, 0, PKT(TYS, 2), 0, 1 } },
		{ "no TEX_BASE", VS3D_E_STATE, 7,
		  { PKT(CMD_SET, 2), CMD_TEX, 0, PKT(TXS, 3), 0, 9, 10 } },
		{ "top line", VS3D_E_NONE, 7, { PKT(CMD_SET, 2), CMD_FLAT, 0, PKT(TXS, 3), 0, 9, 10 } },
		{ "above the top", VS3D_E_LINES, 7,
		  { PKT(CMD_SET, 2), CMD_FLAT, 0, PKT(TXS, 3), 0, 9, 11 } },
		{ "above the top in two parts", VS3D_E_LINES, 7,
		  { PKT(CMD_SET, 2), CMD_FLAT, 0, PKT(TXS, 3), 0, 9, 6 << 16 | 5 } },
		{ "lit without TEX_BASE", VS3D_E_STATE, 7,
		  { PKT(CMD_SET, 2), CMD_LIT, 0, PKT(TXS, 3), 0, 9, 10 } },
		{ "no lines", VS3D_E_LINES, 7, { PKT(CMD_SET, 2), CMD_FLAT, 0, PKT(TXS, 3), 0, 9, 0 } },
		{ "reserved count bits", VS3D_E_VALUE, 7,
		  { PKT(CMD_SET, 2), CMD_FLAT, 0, PKT(TXS, 3), 0, 9, 0x8000 } },
	};
	struct vs3d_check c;
	unsigned i, k;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		int ret = vs3d_validate(t[i].cmd, t[i].n, &c);

		CHECK(c.code == t[i].code && !ret == !t[i].code, "%s: code %u", t[i].what, c.code);
	}

	/* Random damage to a good buffer: whatever is accepted must stay inside the back buffer
	 * and must read only the slots that the validator reports. */
	for (i = 0; i < 20000; i++) {
		struct vs3d_vertex v[3] = { { rnd(0, 320), rnd(0, 240), 0, 0, 0, 0, 0 },
					    { rnd(0, 320), rnd(0, 240), 90, 0, 0, 0, 0 },
					    { rnd(0, 320), rnd(0, 240), 0, 90, 0, 0, 0 } };
		struct vs3d_cmdbuf b = compile(v, 1, VS3D_TEX_BASE);

		if (!b.n)
			continue;
		for (k = 0; k < 3; k++)
			dw[rand() % b.n] ^= 1u << (rand() & 31);
		if (vs3d_validate(dw, b.n, &c))
			continue;
		if (c.triangles && c.textures && (c.textures >> VS3D_TEX_SLOTS))
			CHECK(0, "texture outside the slots");
		memset(vram + VS3D_BUF0 - 640, 0xa5, 640);
		memset(vram + VS3D_BUF0 + VS3D_PITCH * VS3D_HEIGHT, 0xa5, 640);
		model_run(vram, VS3D_BUF0, dw, b.n);
		for (k = 0; k < 640; k++)
			if (vram[VS3D_BUF0 - 1 - k] != 0xa5 ||
			    vram[VS3D_BUF0 + VS3D_PITCH * VS3D_HEIGHT + k] != 0xa5)
				break;
		if (k < 640)
			CHECK(0, "damaged buffer %u was accepted and wrote outside", i);
	}
	passed++;
}

/* Reads the ring like the card: a decoder with state, stopped by the write pointer. */
struct reader { unsigned rd, left, reg, empty; };

static void drain(struct reader *r, const struct vs3d_ring *ring, unsigned max, unsigned *out,
		  unsigned *n)
{
	while (max-- && r->rd != ring->wr) {
		unsigned v = ring->mem[r->rd];

		if (!r->left) {
			r->left = PKT_LEN(v);
			r->empty += !r->left;	/* a header alone is not described in the data book */
			r->reg = PKT_REG(v);
		} else {
			out[(*n)++] = r->reg;
			out[(*n)++] = v;
			r->reg += 4;
			r->left--;
		}
		r->rd = (r->rd + 1) & (ring->size - 1);
	}
}

static unsigned flatten(const unsigned *cmd, unsigned n, unsigned *out)
{
	unsigned pos = 0, i, m = 0;

	for (; pos < n; pos += PKT_LEN(cmd[pos]) + 1)
		for (i = 0; i < PKT_LEN(cmd[pos]); i++) {
			out[m++] = PKT_REG(cmd[pos]) + 4 * i;
			out[m++] = cmd[pos + 1 + i];
		}
	return m;
}

static void test_ring(void)
{
	static unsigned mem[256], cmd[4096], want[16384], got[16384];
	unsigned start, len, round;

	/* Every space before the end with every packet length, twice in a row. */
	for (start = 0; start < 255; start++)
		for (len = 2; len <= VS3D_MAX_PACKET; len++) {
			struct vs3d_ring r = { mem, 256, start };
			struct reader rd = { start, 0, 0, 0 };
			unsigned n = 0, k, pos = 0, m = 0, w, guard = 0;

			for (k = 0; k < 2 * (len + 1); k++)
				cmd[n++] = k % (len + 1) ? 0x1000 + k : PKT(0xb400, len);
			w = flatten(cmd, n, want);
			while (pos < n && guard++ < 100) {
				pos = vs3d_ring_fill(&r, rd.rd, cmd, pos, n, 4096);
				if (r.wr == 255)
					break;
				drain(&rd, &r, 7, got, &m);
			}
			drain(&rd, &r, 1000, got, &m);
			if (pos != n || m != w || memcmp(want, got, 4 * w) || rd.left || rd.empty) {
				CHECK(0, "start %u length %u: pos %u of %u", start, len, pos, n);
				return;
			}
		}
	passed++;

	for (round = 0; round < 300; round++) {
		struct vs3d_ring r = { mem, 256, 0 };
		struct reader rd = { 0, 0, 0, 0 };
		unsigned n = 0, pos = 0, m = 0, w, turns = 0;

		while (n < 3000) {
			unsigned l = 2 + rand() % (VS3D_MAX_PACKET - 1), k;

			cmd[n++] = PKT(0xb400, l);
			for (k = 0; k < l; k++)
				cmd[n++] = rand();
		}
		w = flatten(cmd, n, want);
		while ((pos < n || rd.rd != r.wr) && turns++ < 1000000) {
			unsigned old = r.wr, max = 66 + rand() % 200;

			pos = vs3d_ring_fill(&r, rd.rd, cmd, pos, n, max);
			if (((r.wr - old) & 255) > max)
				CHECK(0, "more than %u dwords written", max);
			drain(&rd, &r, rand() % 90, got, &m);
		}
		if (pos != n || m != w || memcmp(want, got, 4 * w) || rd.empty) {
			CHECK(0, "round %u: %u of %u register writes", round, m / 2, w / 2);
			return;
		}
	}
	passed++;
}

static void test_guest_validator(void)
{
	static const struct { __u32 cmd[4], n, code; } t[] = {
		{ { PKT(0xa4d8, 2), 1, 2 }, 3, VS3D_E_NONE },
		{ { PKT(TYS, 2), 1, 2 }, 3, VS3D_E_NONE },
		{ { PKT(BLT_CMD_SET, 2), 0, 2 }, 3, VS3D_E_NONE },
		{ { PKT(BLT_CMD_SET, 2), BLT_FROM_CPU, 2 }, 3, VS3D_E_VALUE },
		{ { PKT(LINE_CMD_SET, 2), BLT_FROM_CPU, 2 }, 3, VS3D_E_VALUE },
		{ { PKT(TY01_Y12, 2), 1, 2 }, 3, VS3D_E_REGISTER },
		{ { PKT(0x9ffc, 2), 1, 2 }, 3, VS3D_E_REGISTER },
		{ { PKT(CDMA_BASE, 2), 1, 2 }, 3, VS3D_E_REGISTER },
		{ { PKT(SUBSYS, 2), 1, 2 }, 3, VS3D_E_REGISTER },
		{ { PKT(0xa4d8, 1), 1 }, 2, VS3D_E_HEADER },
		{ { PKT(0xa4d8, 3), 1, 2 }, 3, VS3D_E_TRUNCATED },
		{ { PKT(0xa4d8, 2) | 1u << 31, 1, 2 }, 3, VS3D_E_HEADER },
	};
	struct vs3d_check c;
	unsigned i;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++) {
		int bad = vs3d_validate_guest(t[i].cmd, t[i].n, &c);

		CHECK(c.code == t[i].code && !bad == !t[i].code, "guest validator, case %u: code %u", i, c.code);
	}
	passed++;
}

/* Blits whose picture the card reads from the ring. */
static void test_image_packets(void)
{
	enum { IDS16 = BLT_FROM_CPU | 1u << 2 | 2u << 10 };	/* 16 bits, lines of whole dwords */
	const unsigned blit[] = { PKT(BLT_CMD_SET, 2), 0, 3u << 16 | 5,		/* 4 x 5: 10 dwords */
				  PKT(BLT_CMD_SET, 4), IDS16 | BLT_AUTOEXEC, 3u << 16 | 5, 0, 7 };
	static unsigned cmd[8192], mem[4096], back[8192];
	struct vs3d_check c;
	unsigned i, start, n = sizeof(blit) / 4;

	memcpy(cmd, blit, sizeof(blit));
	for (i = n; i < 64; i++)
		cmd[i] = 0x11110000 + i;
#define CASE(len, want, text) CHECK((vs3d_validate_guest(cmd, len, &c), c.code == (want)), "image packets, " text ": code %u", c.code)
	CASE(n, VS3D_E_TRUNCATED, "no picture");
	cmd[n] = PKT_IMAGE(10);
	CASE(n + 11, VS3D_E_VALUE, "blit still armed at the end");
	cmd[n + 11] = PKT(BLT_CMD_SET, 2);
	cmd[n + 12] = CMD_NOP;
	cmd[n + 13] = 0;
	CASE(n + 14, VS3D_E_NONE, "complete");
	cmd[n] = PKT_IMAGE(9);
	CASE(n + 10, VS3D_E_TRUNCATED, "one dword missing");
	cmd[n] = PKT_IMAGE(11);
	CASE(n + 12, VS3D_E_HEADER, "one dword too many");
	cmd[n] = PKT_IMAGE(4);
	cmd[n + 5] = PKT_IMAGE(6);
	cmd[n + 12] = PKT(BLT_CMD_SET, 2);
	cmd[n + 13] = CMD_NOP;
	CASE(n + 15, VS3D_E_NONE, "in two pieces");
	cmd[n + 5] = PKT(0xa4d8, 2);
	CASE(n + 15, VS3D_E_HEADER, "registers in the middle");
	cmd[4] = IDS16 | BLT_AUTOEXEC | 2u << 27;
	CASE(n + 15, VS3D_E_VALUE, "not a blit");
	cmd[4] = IDS16;
	CASE(n + 15, VS3D_E_VALUE, "registers after the start");
#undef CASE

	/* A picture of 5000 dwords through a small ring, from every seventh place. */
	for (start = 0; start < 4095; start += 7) {
		struct vs3d_ring r = { mem, 4096, start };
		unsigned rd = start, pos = 0, m = 0, w = 0, len = 0, left = 5000, guard = 0;

		while (left) {
			unsigned k, l = left > VS3D_MAX_IMAGE_PACKET ? VS3D_MAX_IMAGE_PACKET : left;

			cmd[w++] = PKT_IMAGE(l);
			for (k = 0; k < l; k++)
				cmd[w++] = 5000 - left--;
		}
		while ((pos < w || rd != r.wr) && guard++ < 100) {
			pos = vs3d_ring_fill(&r, rd, cmd, pos, w, 4096);
			while (rd != r.wr) {
				if (!len) {
					len = PKT_LEN(mem[rd]);
					if (mem[rd] != PKT_IMAGE(len))
						guard = 1000;
				} else {
					back[m++] = mem[rd];
					len--;
				}
				rd = (rd + 1) & 4095;
			}
		}
		for (i = 0; i < 5000 && back[i] == i; i++)
			;
		if (m != 5000 || i != 5000 || len) {
			CHECK(0, "picture through the ring from %u: %u dwords, first wrong %u", start, m, i);
			return;
		}
	}
	passed++;
}

/* Triangles as feed_paced() gives them with VS3D_SUBMIT_DELTA. */
static unsigned delta(const unsigned *cmd, unsigned n, unsigned *out, int trigger)
{
	struct vs3d_shadow s = { { 0 } };
	unsigned pos = 0, m = 0, i;

	while (pos < n) {
		unsigned reg = PKT_REG(cmd[pos]), len = PKT_LEN(cmd[pos]);

		for (i = 1; i <= len; i++, reg += 4)
			if (vs3d_shadow_write(&s, reg, cmd[pos + i]) && (trigger || reg != TY01_Y12)) {
				out[m++] = PKT(reg, 1);
				out[m++] = cmd[pos + i];
			}
		pos += len + 1;
	}
	return m;
}

static void test_delta(void)
{
	static unsigned few[2 * VS3D_MAX_CMD_BYTES / 4];
	static unsigned short full[320 * 240];
	unsigned short *got = (unsigned short *)(vram + VS3D_BUF0);
	struct vs3d_shadow s = { { 0 } };
	struct vs3d_vertex v[3 * 60];
	struct vs3d_cmdbuf c;
	int round, i, same = 0, caught = 0, drawn = 0;
	long all = 0, kept = 0;

	for (round = 0; round < 40; round++) {
		int base = round & 1 ? VS3D_TEX_BASE : 0, tris, less;

		for (i = 0; i < 60; i++) {	/* a strip of tiles, with the same triangle twice at times */
			double x = i % 10 * 32, y = i / 10 * 40, z = rnd(0, 20);
			struct vs3d_vertex t[3] = { { x + 1, y + 1, 0, 0, 90, 90, 90 },
						    { x + 30, y + 1 + z, 64, 0, 90, 90, 90 },
						    { x + 1, y + 38, 0, 64, 90, 90, 90 } };

			memcpy(v + 3 * i, i % 7 == 6 ? v + 3 * i - 3 : t, sizeof(t));
		}
		c = compile(v, 60, base);
		memset(got, 0, sizeof(full));
		tris = model_run(vram, VS3D_BUF0, dw, c.n);
		memcpy(full, got, sizeof(full));
		less = delta(dw, c.n, few, 1);
		for (i = 0; i < (int)c.n; i += PKT_LEN(dw[i]) + 1)
			all += PKT_LEN(dw[i]);
		kept += less / 2;
		memset(got, 0, sizeof(full));
		same += model_run(vram, VS3D_BUF0, few, less) == tris && !memcmp(full, got, sizeof(full));
		/* The comparison must be able to fail: a card that changes its registers ... */
		model_clobber = 1;
		memset(got, 0, sizeof(full));
		model_run(vram, VS3D_BUF0, few, less);
		caught += memcmp(full, got, sizeof(full)) != 0;
		memset(got, 0, sizeof(full));
		model_run(vram, VS3D_BUF0, dw, c.n);	/* ... must still draw complete commands */
		drawn += !memcmp(full, got, sizeof(full));
		model_clobber = 0;
	}
	printf("register delta: %ld of %ld writes stay\n", kept, all);
	CHECK(same == 40, "%d of 40 pictures are the same with fewer writes", same);
	CHECK(kept < all, "nothing was left out");
	CHECK(caught == 40, "a card that changes its registers was noticed in %d of 40 pictures", caught);
	CHECK(drawn == 40, "complete commands do not depend on old registers: %d of 40", drawn);
	{
		int less = delta(dw, c.n, few, 0);

		memset(got, 0, sizeof(full));
		CHECK(!model_run(vram, VS3D_BUF0, few, less) && memcmp(full, got, sizeof(full)),
		      "a lost trigger is not noticed");
	}
	CHECK(vs3d_shadow_write(&s, TXS, 0), "0 in an unknown register must be written");
	CHECK(!vs3d_shadow_write(&s, TXS, 0) && vs3d_shadow_write(&s, TXS, 1), "known register");
	CHECK(vs3d_shadow_write(&s, TY01_Y12, 5) && vs3d_shadow_write(&s, TY01_Y12, 5), "the trigger is always written");
	CHECK(vs3d_shadow_write(&s, DEST_BASE, 5) && vs3d_shadow_write(&s, DEST_BASE, 5), "other registers are always written");
	CHECK(vs3d_bad_status(~0u) && vs3d_bad_status(17 << 8) && !vs3d_bad_status(16 << 8 | ST_IDLE) && !vs3d_bad_status(0),
	      "status check");
}

/* Every value reaches its register, no read leaves the buffer, and the pixels are the right ones. */
static void test_scan(void)
{
	static unsigned short out[320 * 480];
	int margin, hud, zoom, i, n = 0, x, y, worst_x = 0, worst_y = 0;

	for (i = 0; i < 2000; i++) {
		struct vs3d_wide w = { rand() % 9 * 4, rand() % (VS3D_MAX_HUD + 1), i & 1 };
		struct vs3d_scan s;
		int pan = (int)rnd(-40, 40) * 256 + rand() % 256, z = i % 6 == 1 ? 0 : (int)rnd(-5, 90) * 256 + rand() % 256;
		int pitch = 320 + 2 * w.margin, w0, shift, rows = 240 - w.hud;
		unsigned short *buf = (unsigned short *)(vram + VS3D_BUF0);

		margin = w.margin;
		hud = w.hud;
		vs3d_scan(&w, pan, z, &s);
		CHECK(!(s.start & (w.zoom ? 7 : 3)) && s.x < 4 && s.x + s.width == 320 && s.lines == 2u * rows,
		      "start %#x, x %u, width %u, lines %u", s.start, s.x, s.width, s.lines);
		CHECK(abs(s.acc_x) < 2048 && abs(s.k1_x) < 1024 && abs(s.k2_x) < 1024 && abs(s.acc_y) < 2048 &&
		      abs(s.k1_y) < 1024 && abs(s.k2_y) < 1024, "a counter does not fit into its register");
		if (n++ % 10 > 1)
			continue;
		/* pixel = its column, then its line; the HUD of the CRTC is at address 0 */
		pan = pan < -margin * 256 && !w.zoom ? -margin * 256 : pan > margin * 256 && !w.zoom ? margin * 256 : pan;
		zoom = !w.zoom || z < 0 ? 0 : z > 80 * 256 ? 80 * 256 : z;
		w0 = 320 - (zoom + 128) / 256;
		shift = margin * 256 + (320 - w0) * 128 + pan;
		if (w.zoom)
			shift = shift < 0 ? 0 : shift > (pitch - w0) * 256 ? (pitch - w0) * 256 : shift;
		for (y = 0; y < 240 * pitch; y++)
			buf[y] = y % pitch;
		memset(vram, 0xff, 0x10000);
		model_scanout(vram, VS3D_BUF0, &w, &s, out);
		for (x = s.x; x < 320; x++) {
			int d = abs(out[x] * 256 + 128 - shift - (int)((x + 0.5) * w0 / 320 * 256));

			worst_x = d > worst_x ? d : worst_x;
		}
		for (y = 0; y < 240 * pitch; y++)
			buf[y] = y / pitch;
		model_scanout(vram, VS3D_BUF0, &w, &s, out);
		for (y = 0; y < 2 * rows; y++) {
			double want = 120 + ((y + 0.5) / 2 - 120) * w0 / 320;
			int d = fabs(out[y * 320 + 100] + 0.5 - want) * 256;

			worst_y = d > worst_y ? d : worst_y;
		}
		CHECK(!hud || out[479 * 320 + 100] == (w.zoom ? 239 : 0xffff), "HUD line shows %#x", out[479 * 320 + 100]);
	}
	printf("scanout: at most %.2f columns and %.2f lines beside the wanted place\n", worst_x / 256., worst_y / 256.);
	CHECK(worst_x <= 2 * 256 && worst_y <= 256 * 5 / 4, "the scanout shows the wrong place");
}

int main(int argc, char **argv)
{
	static unsigned char cover[320 * 240];
	static unsigned short image[320 * 240];
	const struct vs3d_vertex first[3] = { { 160, 30, 0, 0, 248, 0, 0 },
					      { 280, 210, 0, 0, 0, 248, 0 },
					      { 40, 210, 0, 0, 0, 0, 248 } };
	int i;

	srand(1);
	for (i = 0; i < 128 * 128; i++)
		tex[i] = 0x8000 | (i >> 8 & 31) << 5 | (i >> 2 & 31);
	memcpy(vram + VS3D_TEX_BASE, tex, sizeof(tex));
	test_images();
	test_thin();
	test_lit();
	test_overflow();
	test_mesh();
	test_guards();
	test_validator();
	test_guest_validator();
	test_image_packets();
	test_ring();
	test_delta();
	test_scan();
	reference(first, NULL, cover, image);
	if (argc > 1)
		write_ppm(argv[1], image);
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
