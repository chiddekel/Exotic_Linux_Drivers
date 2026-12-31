/* SPDX-License-Identifier: MIT */
#include <math.h>
#include <string.h>
#include "model.h"
#include "../driver/vs3d_regs.h"

static unsigned reg[0x400];
int model_pitch = 640, model_clobber;
#define R(r) reg[((r) - 0xb000) / 4]

static int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

/* The card multiplies 8-bit values, so the 5 bits of the texture are widened first. */
static int lit(int texel, unsigned light)
{
	return (texel << 3 | texel >> 2) * clamp255((int)light >> 7) >> 8 >> 3;
}

static int mix(int new, int old, int cover)
{
	return ((new << 3 | new >> 2) * cover + (old << 3 | old >> 2) * (255 - cover)) / 255 >> 3;
}

static void half(unsigned char *vram, unsigned dest, int *y, int count, unsigned *x02, unsigned x2,
		 unsigned dx2, unsigned *a)
{
	unsigned set = R(CMD_SET);
	int ltr = R(TY01_Y12) >> 31, dir = ltr ? 1 : -1, k;

	for (; count > 0; count--) {
		int x = ((int)*x02 + 0xfffffLL) >> 20, xe = ((int)x2 + 0xfffffLL) >> 20;
		int frac = ltr ? (int)(x * (1u << 20) - *x02) : (int)(*x02 - ((unsigned)(x - 1) << 20));
		unsigned at[8];
		static const unsigned dxreg[8] = { 0xb520, 0xb51c };

		if (!ltr)
			x--, xe--;
		for (k = 0; k < 2; k++)
			at[k] = a[k] + (unsigned)(((long long)(int)R(dxreg[k]) * frac) >> 20);
		at[2] = a[2] + (((long long)(short)(R(0xb540)) * frac) >> 20);
		at[3] = a[3] + (((long long)(short)(R(0xb53c) >> 16) * frac) >> 20);
		at[4] = a[4] + (((long long)(short)(R(0xb53c)) * frac) >> 20);
		for (; dir * (xe - x) > 0; x += dir) {
			if (x >= (int)(R(CLIP_L_R) >> 16) && x <= (int)(R(CLIP_L_R) & 0x7ff)) {
				unsigned short px, under;
				int cover = 255;

				if (set >> 27 & 15) {
					unsigned t = (at[1] >> 20 & 127) << 7 | (at[0] >> 20 & 127);

					memcpy(&px, vram + R(TEX_BASE) + 2 * t, 2);
					if ((set >> 18 & 3) == 2)
						cover = px >> 15 ? 255 : 0;
					px &= 0x7fff;
					if ((set >> 27 & 15) == 1)
						px = lit(px >> 10, at[2]) << 10 |
						     lit(px >> 5 & 31, at[3]) << 5 |
						     lit(px & 31, at[4]);
				} else {
					px = clamp255((int)at[2] >> 7) >> 3 << 10 |
					     clamp255((int)at[3] >> 7) >> 3 << 5 |
					     clamp255((int)at[4] >> 7) >> 3;
					if ((set >> 18 & 3) == 3)
						cover = clamp255((int)(R(0xb550) >> 16) >> 7);
				}
				memcpy(&under, vram + dest + *y * model_pitch + 2 * x, 2);
				if (cover != 255)
					px = mix(px >> 10, under >> 10 & 31, cover) << 10 |
					     mix(px >> 5 & 31, under >> 5 & 31, cover) << 5 |
					     mix(px & 31, under & 31, cover);
				memcpy(vram + dest + *y * model_pitch + 2 * x, &px, 2);
			}
			at[0] += R(0xb520);
			at[1] += R(0xb51c);
			at[2] += (short)R(0xb540);
			at[3] += (short)(R(0xb53c) >> 16);
			at[4] += (short)R(0xb53c);
		}
		*x02 += R(TDXDY02);
		x2 += dx2;
		a[0] += R(0xb52c);
		a[1] += R(0xb528);
		a[2] += (short)R(0xb548);
		a[3] += (short)(R(0xb544) >> 16);
		a[4] += (short)R(0xb544);
		--*y;
	}
}

/* A blit of the 2D engine; r[0] is BLT_SRC_BASE. The bits, not a table: another way than the driver. */
static void blit(unsigned char *vram, const unsigned *r)
{
	unsigned rop = r[11] >> 17 & 255, w = (r[12] >> 16) + 1, h = r[12] & 0x7ff, x, y, k;

	for (y = 0; y < h; y++)
		for (x = 0; x < w; x++) {
			unsigned dx = (r[14] >> 16) + x, dy = (r[14] & 0x7ff) + y;
			unsigned char *to = vram + r[1] + dy * (r[4] >> 16) + 2 * dx;
			unsigned short s, d, p, out = 0;

			if (dx < r[2] >> 16 || dx > (r[2] & 0x7ff) || dy < r[3] >> 16 || dy > (r[3] & 0x7ff))
				continue;
			memcpy(&s, vram + r[0] + ((r[13] & 0x7ff) + y) * (r[4] & 0xffff) + 2 * ((r[13] >> 16) + x), 2);
			memcpy(&d, to, 2);
			/* the most significant bit of each byte is the left pixel */
			p = r[5 + (dy >> 2 & 1)] >> (8 * (dy & 3) + 7 - (dx & 7)) & 1 ? r[8] : r[7];
			for (k = 0; k < 16; k++)
				out |= (rop >> ((p >> k & 1) << 2 | (s >> k & 1) << 1 | (d >> k & 1)) & 1) << k;
			memcpy(to, &out, 2);
		}
}

int model_run(unsigned char *vram, unsigned dest, const unsigned *cmd, unsigned n)
{
	unsigned pos = 0, i;
	int tris = 0;

	memset(reg, 0, sizeof(reg));
	R(CLIP_L_R) = model_pitch / 2 - 1;
	while (pos < n) {
		unsigned r = PKT_REG(cmd[pos]), len = PKT_LEN(cmd[pos]);

		if (r == BLT_SRC_BASE && len == BLT_REGS) {
			blit(vram, cmd + pos + 1);
			pos += len + 1;
			continue;
		}
		for (i = 1; i <= len; i++, r += 4) {
			R(r) = cmd[pos + i];
			if (r == TY01_Y12) {
				unsigned a[5] = { R(0xb538), R(0xb534), R(0xb550) & 0xffff,
						  R(0xb54c) >> 16, R(0xb54c) & 0xffff };
				unsigned x02 = R(TXS);
				int y = R(TYS);

				half(vram, dest, &y, R(TY01_Y12) >> 16 & 0x7ff, &x02, R(TXEND01),
				     R(TDXDY01), a);
				half(vram, dest, &y, R(TY01_Y12) & 0x7ff, &x02, R(TXEND12),
				     R(TDXDY12), a);
				tris++;
				if (model_clobber)	/* a card that works in its registers */
					R(TYS) = y, R(TXS) = x02;
			}
		}
		pos += len + 1;
	}
	return tris;
}

void reference(const struct vs3d_vertex v[3], const unsigned short *tex,
	       unsigned char *coverage, unsigned short *color)
{
	const struct vs3d_vertex *a = &v[0], *b = &v[1], *c = &v[2];
	double area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
	int x, y;

	if (fabs(area) < 1e-9)
		return;
	for (y = 0; y < 240; y++)
		for (x = 0; x < 320; x++) {
			double px = x + 0.5, py = y + 0.5;
			double wb = ((px - a->x) * (c->y - a->y) - (c->x - a->x) * (py - a->y)) / area;
			double wc = ((b->x - a->x) * (py - a->y) - (px - a->x) * (b->y - a->y)) / area;
			double wa = 1 - wb - wc;

			if (wa < 0 || wb < 0 || wc < 0)
				continue;
			coverage[y * 320 + x]++;
			if (!color)
				continue;
#define AT(f) (wa * a->f + wb * b->f + wc * c->f)
			if (tex)
				color[y * 320 + x] = tex[((int)floor(AT(v)) & 127) * 128 +
							 ((int)floor(AT(u)) & 127)] & 0x7fff;
			else
				color[y * 320 + x] = ((int)AT(r) >> 3) << 10 |
						     ((int)AT(g) >> 3) << 5 | (int)AT(b) >> 3;
#undef AT
		}
}

void model_scanout(const unsigned char *vram, unsigned buffer, const struct vs3d_wide *w,
		   const struct vs3d_scan *s, unsigned short *out)
{
	unsigned pitch = 640 + 4 * w->margin, line, x;
	unsigned from = buffer + s->start;
	int acc_y = s->acc_y;

	for (line = 0; line < 480; line++) {
		const unsigned char *p = vram + buffer + line / 2 * pitch + 2 * w->margin;
		int acc = s->acc_x;

		if (!w->zoom) {
			p = line < s->lines ? vram + buffer + line / 2 * pitch + s->start :
					      vram + (line - s->lines) / 2 * pitch;
			memcpy(out + line * 320, p, 640);
			continue;
		}
		memcpy(out + line * 320, p, 640);	/* the primary stream */
		if (line >= s->lines)
			continue;
		p = vram + from;
		for (x = 0; x < s->width; x++) {
			memcpy(out + line * 320 + s->x + x, p, 2);
			if (acc >= 0) {
				p += 2;
				acc += 2 * s->k2_x;
			} else {
				acc += 2 * s->k1_x;
			}
		}
		acc_y += 2 * s->k1_y;
		if (acc_y >= 0) {
			acc_y += 2 * (s->k2_y - s->k1_y);
			from += pitch;
		}
	}
}
