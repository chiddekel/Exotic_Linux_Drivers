/* SPDX-License-Identifier: MIT */
#include <math.h>
#include "setup.h"
#include "../driver/vs3d_regs.h"

#define WIDTH 320
#define HEIGHT 240
#define MAX_TRI_DW 32	/* CMD_SET 4, TEX_BASE 3, two packets of 9, one of 7 */

void vs3d_cmdbuf_init(struct vs3d_cmdbuf *c, unsigned *dw, unsigned max, int uv_shift)
{
	c->dw = dw;
	c->n = 0;
	c->max = max;
	c->uv_shift = uv_shift;
	c->set = c->tex = c->triangles = 0;
	c->overflow = c->lit = 0;
	c->pixels = 0;
}

/* Slopes of almost horizontal edges can exceed any register; they are used for one line only. */
static unsigned fix(double v, int bits)
{
	double max = 2147483647.0 / (1 << bits);

	v = v > max ? max : v < -max ? -max : v;
	return vs3d_floor(v * (1 << bits) + 0.5);
}

/* Two S8.7 values in one register. */
static double s8_7(double v)
{
	return v < -256 ? -256 : v > 255.99 ? 255.99 : v;
}

static unsigned pair(double hi, double lo)
{
	return (fix(s8_7(hi), 7) & 0xffff) << 16 | (fix(s8_7(lo), 7) & 0xffff);
}

static double start_color(double v)
{
	return v < 0 ? 0 : v > 255.99 ? 255.99 : v;
}

/* Vertices are inside the screen. Pixel (x, y) is drawn if its centre is inside; a centre on
 * an edge belongs to the triangle on its right or above, so neighbours never share pixels. */
static void setup(struct vs3d_cmdbuf *c, const struct vs3d_vertex *a, const struct vs3d_vertex *b,
		  const struct vs3d_vertex *d, unsigned tex_base)
{
	const struct vs3d_vertex *v0 = a, *v1 = b, *v2 = d, *t;
	double x0, y0, x1, y1, x2, y2, e02, e01, e12, xs, area, dir, inv;
	unsigned set = !tex_base ? CMD_FLAT : c->lit ? CMD_LIT : CMD_TEX, *p;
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
	double m##x = ((v1->m - v0->m) * (y2 - y0) - (v2->m - v0->m) * (y1 - y0)) * inv, \
	       m##y = ((v2->m - v0->m) * (x1 - x0) - (v1->m - v0->m) * (x2 - x0)) * inv, \
	       m##s = v0->m + m##x * (xs - x0) + m##y * (ys - y0), \
	       m##e = m##x * e02 - m##y
	if (tex_base) {
		GRAD(u);
		GRAD(v);
		int s = c->uv_shift;

		/* The start value must not be negative; textures repeat every 128 texels. */
		us -= 128 * vs3d_floor(us * (1 / 128.)) - 128;
		vs -= 128 * vs3d_floor(vs * (1 / 128.)) - 128;
		*p++ = PKT(TDVDX, 8);
		*p++ = fix(vx * dir, s);
		*p++ = fix(ux * dir, s);
		*p++ = 0;
		*p++ = fix(ve, s);
		*p++ = fix(ue, s);
		*p++ = 0;
		*p++ = fix(vs, s);
		*p++ = fix(us, s);
	}
	if (!tex_base || c->lit) {
		GRAD(r);
		GRAD(g);
		GRAD(b);

		*p++ = PKT(TDGDX_DBDX, 6);
		*p++ = pair(gx * dir, bx * dir);
		*p++ = pair(0, rx * dir);
		*p++ = pair(ge, be);
		*p++ = pair(0, re);
		*p++ = pair(start_color(gs), start_color(bs));
		*p++ = pair(255, start_color(rs));
	}
#undef GRAD

	*p++ = PKT(TDXDY12, 8);
	*p++ = fix(e12, 20);
	*p++ = fix(fmax(0, x1 + e12 * (y1 - fy1)), 20);
	*p++ = fix(e01, 20);
	*p++ = fix(fmax(0, x0 + e01 * (y0 - ys)), 20);
	*p++ = fix(e02, 20);
	*p++ = fix(fmax(0, xs), 20);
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
	struct vs3d_vertex a[8], b[8];
	int i, n;

	/* Most triangles are inside, with the limits of the clipping below. */
	for (i = 0; i < 3; i++)
		if (!(v[i].x >= 0.5 && v[i].x <= WIDTH && v[i].y >= 0 && v[i].y <= HEIGHT))
			break;
	if (i == 3) {
		setup(c, &v[0], &v[1], &v[2], tex_base);
		return;
	}
	/* Completely outside: nothing to do. */
	if ((v[0].x < 0.5 && v[1].x < 0.5 && v[2].x < 0.5) || (v[0].y < 0 && v[1].y < 0 && v[2].y < 0) ||
	    (v[0].x > WIDTH && v[1].x > WIDTH && v[2].x > WIDTH) ||
	    (v[0].y > HEIGHT && v[1].y > HEIGHT && v[2].y > HEIGHT))
		return;
	/* The left limit is the centre of pixel 0: start values must not be negative. */
	n = clip(a, v, 3, 0, 1, 0.5);
	n = clip(b, a, n, 0, -1, WIDTH);
	n = clip(a, b, n, 1, 1, 0);
	n = clip(b, a, n, 1, -1, HEIGHT);
	for (i = 1; i + 1 < n; i++)
		setup(c, &b[0], &b[i], &b[i + 1], tex_base);
}
