/* SPDX-License-Identifier: MIT */
#include <math.h>
#include "setup.h"
#include "../driver/vs3d_regs.h"

#define MAX_TRI_DW 32	/* CMD_SET 4, TEX_BASE 3, two packets of 9, one of 7 */

void vs3d_cmdbuf_init(struct vs3d_cmdbuf *c, unsigned *dw, unsigned max, int uv_shift)
{
	c->dw = dw;
	c->n = 0;
	c->max = max;
	c->uv_shift = uv_shift;
	c->set = c->tex = c->triangles = 0;
	c->overflow = c->lit = c->key = 0;
	c->alpha = 255;
	c->pixels = 0;
	c->width = 320;
	c->height = 240;
	c->left = 0;
}

/* Doubles read as integers: comparisons of the FPU take longer than its additions. */
typedef unsigned bits __attribute__((may_alias));
#define LOW(d) (((const bits *)&(d))[0])
#define HIGH(d) (((const bits *)&(d))[1])

/* v * scale, rounded, its lowest 32 bits. The sum has them in its lowest bits. On a Pentium this
 * takes about 8 cycles, a conversion with a check of the range 60. */
static inline unsigned wrapped(double v, double scale)
{
	double sum = v * scale + 6755399441055744.0;	/* 1.5 * 2^52 */

	return LOW(sum);
}

/* Slopes of almost horizontal edges can exceed any register; they are used for one line only. */
static inline int scaled(double v, double scale)
{
	double r = v * scale;

	if ((HIGH(r) & 0x7fffffff) >= 0x41dfffff)	/* 2^31, almost */
		return HIGH(r) >> 31 ? -0x7fffffff : 0x7fffffff;
	return wrapped(r, 1);
}
#define fix(v, bits) scaled(v, (double)(1 << (bits)))

static inline int limit(int v, int least, int most) { return v < least ? least : v > most ? most : v; }

/* Two S8.7 values in one register. */
static inline unsigned pair(double hi, double lo)
{
	return limit(fix(hi, 7), -32768, 32767) << 16 | (limit(fix(lo, 7), -32768, 32767) & 0xffff);
}

static inline unsigned color(double v) { return limit(fix(v, 7), 0, 32767); }

static inline int same(const double *a, const double *b) { return LOW(*a) == LOW(*b) && HIGH(*a) == HIGH(*b); }
static inline int gray(const struct vs3d_vertex *v) { return same(&v->r, &v->g) && same(&v->r, &v->b); }

/* Vertices are inside the screen. Pixel (x, y) is drawn if its centre is inside; a centre on
 * an edge belongs to the triangle on its right or above, so neighbours never share pixels. */
static void setup(struct vs3d_cmdbuf *c, const struct vs3d_vertex *a, const struct vs3d_vertex *b,
		  const struct vs3d_vertex *d, unsigned tex_base)
{
	const struct vs3d_vertex *v0 = a, *v1 = b, *v2 = d, *t;
	double x0, y0, x1, y1, x2, y2, e02, e01, e12, xs, area, dir, inv;
	double dx1, dx2, dy1, dy2, from_x, from_y;
	unsigned set = !tex_base ? c->alpha < 255 ? CMD_MIX : CMD_FLAT :
			c->lit ? c->key ? CMD_LIT_KEY : CMD_LIT : CMD_TEX, *p;
	int ys, fy1, n01, n12;

	/* v0 is the lowest point on the screen (largest y), v2 the highest. */
#define SWAP(p, q) (t = p, p = q, q = t)
	if (v0->y < v1->y) SWAP(v0, v1);
	if (v1->y < v2->y) SWAP(v1, v2);
	if (v0->y < v1->y) SWAP(v0, v1);
#undef SWAP
	/* From here on, pixel centres are at integer coordinates. */
	x0 = v0->x - 0.5, y0 = v0->y - 0.5;
	x1 = v1->x - 0.5, y1 = v1->y - 0.5;
	x2 = v2->x - 0.5, y2 = v2->y - 0.5;
	ys = vs3d_floor(y0);
	fy1 = vs3d_floor(y1);
	n01 = ys - fy1;
	n12 = fy1 - vs3d_floor(y2);
	area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
	if (n01 + n12 <= 0 || fabs(area) < 1e-9)
		return;
	if (c->n + MAX_TRI_DW > c->max) {
		c->overflow = 1;
		return;
	}

	inv = 1 / area;		/* one division for all gradients */

	/* X change for one line upwards along each side. */
	e02 = (x2 - x0) / (y0 - y2);
	e01 = n01 ? (x1 - x0) / (y0 - y1) : 0;
	e12 = n12 ? (x2 - x1) / (y1 - y2) : 0;
	xs = x0 + e02 * (y0 - ys);
	dir = x0 + e02 * (y0 - y1) < x1 ? 1 : -1;	/* side 02 is on the left */

	p = c->dw + c->n;
	if (c->set != set) {
		*p++ = PKT(CMD_SET, 3);
		*p++ = c->set = set;
		*p++ = 0;
		*p++ = 0;
	}
	if (tex_base && c->tex != tex_base) {
		*p++ = PKT(TEX_BASE, 2);
		*p++ = c->tex = tex_base;
		*p++ = 0;
	}

	/* Attribute gradients. dX is per pixel in drawing direction, dY per line along side 02. */
#define GRAD(m) \
	double m##x = ((v1->m - v0->m) * dy2 - (v2->m - v0->m) * dy1) * inv, \
	       m##y = ((v2->m - v0->m) * dx1 - (v1->m - v0->m) * dx2) * inv, \
	       m##s = v0->m + m##x * from_x + m##y * from_y, \
	       m##e = m##x * e02 - m##y
	dx1 = x1 - x0, dx2 = x2 - x0, dy1 = y1 - y0, dy2 = y2 - y0;
	from_x = xs - x0, from_y = ys - y0;
	if (tex_base) {
		GRAD(u);
		GRAD(v);
		double s = 1 << c->uv_shift, sx = s * dir;
		/* The start value must not be negative; textures repeat every 128 texels. */
		unsigned repeat = 128u << c->uv_shift;

		*p++ = PKT(TDVDX, 8);
		*p++ = scaled(vx, sx);
		*p++ = scaled(ux, sx);
		*p++ = 0;
		*p++ = scaled(ve, s);
		*p++ = scaled(ue, s);
		*p++ = 0;
		*p++ = (wrapped(vs, s) & (repeat - 1)) | repeat;
		*p++ = (wrapped(us, s) & (repeat - 1)) | repeat;
	}
	if (!tex_base || c->lit) {
		unsigned alpha = color(tex_base ? 255 : c->alpha) << 16;
		GRAD(r);

		*p++ = PKT(TDGDX_DBDX, 6);
		if (gray(v0) && gray(v1) && gray(v2)) {
			unsigned x = pair(0, rx * dir), e = pair(0, re), first = color(rs);

			*p++ = x << 16 | x;
			*p++ = x;
			*p++ = e << 16 | e;
			*p++ = e;
			*p++ = first << 16 | first;
			*p++ = alpha | first;
		} else {
			GRAD(g);
			GRAD(b);

			*p++ = pair(gx * dir, bx * dir);
			*p++ = pair(0, rx * dir);
			*p++ = pair(ge, be);
			*p++ = pair(0, re);
			*p++ = color(gs) << 16 | color(bs);
			*p++ = alpha | color(rs);
		}
	}
#undef GRAD

	*p++ = PKT(TDXDY12, 8);
	*p++ = fix(e12, 20);
	*p++ = limit(fix(x1 + e12 * (y1 - fy1), 20), 0, 0x7fffffff);
	*p++ = fix(e01, 20);
	*p++ = limit(fix(x0 + e01 * (y0 - ys), 20), 0, 0x7fffffff);
	*p++ = fix(e02, 20);
	*p++ = limit(fix(xs, 20), 0, 0x7fffffff);
	*p++ = ys;
	*p++ = (dir > 0 ? 1u << 31 : 0) | n01 << 16 | n12;
	c->n = p - c->dw;
	c->triangles++;
	c->pixels += fabs(area) / 2;
}

/* Keep the part of the polygon where sign * coordinate >= sign * limit. */
static int clip(struct vs3d_vertex *out, const struct vs3d_vertex *in, int n, int on_y,
		double sign, double limit)
{
	int i, m = 0;

	for (i = 0; i < n; i++) {
		const struct vs3d_vertex *a = &in[i], *b = &in[(i + 1) % n];
		double da = sign * ((on_y ? a->y : a->x) - limit);
		double db = sign * ((on_y ? b->y : b->x) - limit);

		if (da >= 0)
			out[m++] = *a;
		if ((da < 0) != (db < 0)) {
			double t = da / (da - db);
			struct vs3d_vertex *o = &out[m++];

#define MIX(f) o->f = a->f + t * (b->f - a->f)
			MIX(x); MIX(y); MIX(u); MIX(v); MIX(r); MIX(g); MIX(b);
#undef MIX
			if (on_y)
				o->y = limit;
			else
				o->x = limit;
		}
	}
	return m;
}

void vs3d_emit(struct vs3d_cmdbuf *c, const struct vs3d_vertex v[3], unsigned tex_base)
{
	struct vs3d_vertex a[8], b[8], moved[3];
	double width = c->width, height = c->height;
	int i, n;

	if (c->left) {
		for (i = 0; i < 3; i++) {
			moved[i] = v[i];
			moved[i].x += c->left;
		}
		v = moved;
	}

	/* Most triangles are inside, with the limits of the clipping below. */
	for (i = 0; i < 3; i++)
		if (!(v[i].x >= 0.5 && v[i].x <= width && v[i].y >= 0 && v[i].y <= height))
			break;
	if (i == 3) {
		setup(c, &v[0], &v[1], &v[2], tex_base);
		return;
	}
	/* Completely outside: nothing to do. */
	if ((v[0].x < 0.5 && v[1].x < 0.5 && v[2].x < 0.5) || (v[0].y < 0 && v[1].y < 0 && v[2].y < 0) ||
	    (v[0].x > width && v[1].x > width && v[2].x > width) ||
	    (v[0].y > height && v[1].y > height && v[2].y > height))
		return;
	/* The left limit is the centre of pixel 0: start values must not be negative. */
	n = clip(a, v, 3, 0, 1, 0.5);
	n = clip(b, a, n, 0, -1, width);
	n = clip(a, b, n, 1, 1, 0);
	n = clip(b, a, n, 1, -1, height);
	for (i = 1; i + 1 < n; i++)
		setup(c, &b[0], &b[i], &b[i + 1], tex_base);
}
