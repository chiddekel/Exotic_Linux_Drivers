/* SPDX-License-Identifier: MIT
 * Runs Potok on the processor alone. It knows only pixel centres and planes, shares no code with
 * the way to the card, and so tells what a picture should be. Slow. */
#include <fcntl.h>
#include <linux/fb.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>
#include "potok.h"

enum { FORMS = POTOK_FORMS, KEPT = 2, PENDING = 64, W = POTOK_WIDTH, H = POTOK_HEIGHT };

struct cpu {
	const unsigned short *form[FORMS];
	unsigned short *own[FORMS];	/* of derived ones */
	struct { int form; struct potok_relation r; } pending[PENDING];
	int pendings;
	int forms;
	double area;
	unsigned short state[2][W * H];
	int now;		/* the finished one */
	unsigned short kept[KEPT][W * H];
	int used[KEPT];
	int fd;
	unsigned char *fb;
	size_t bytes;
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo f;
};

static void *open_cpu(const struct potok_options *o)
{
	struct cpu *c = calloc(1, sizeof(*c));

	if (!c)
		return NULL;
	if (o->margin || o->zoom || o->fixed || o->way) {
		fprintf(stderr, "potok: the processor has only one way and no moving view\n");
		free(c);
		return NULL;
	}
	c->fd = -1;
	if (!o->screen)
		return c;
	c->fd = open(o->screen, O_RDWR);
	if (c->fd >= 0 && !ioctl(c->fd, FBIOGET_VSCREENINFO, &c->v) && !ioctl(c->fd, FBIOGET_FSCREENINFO, &c->f) &&
	    c->v.bits_per_pixel == 16 && c->v.xres >= W && c->v.yres >= H) {
		c->bytes = c->f.smem_len;
		c->fb = mmap(NULL, c->bytes, PROT_READ | PROT_WRITE, MAP_SHARED, c->fd, 0);
		if (c->fb != MAP_FAILED)
			return c;
	}
	fprintf(stderr, "potok: %s: %ux%u with %u bits; needed are 320x240 and 16 bits\n", o->screen,
		c->v.xres, c->v.yres, c->v.bits_per_pixel);
	if (c->fd >= 0)
		close(c->fd);
	free(c);
	return NULL;
}

static void close_cpu(void *x)
{
	struct cpu *c = x;
	int i;

	for (i = 0; i < c->forms; i++)
		free(c->own[i]);
	if (c->fb)
		munmap(c->fb, c->bytes);
	if (c->fd >= 0)
		close(c->fd);
	free(c);
}

static int form(void *x, const unsigned short *pixels)
{
	struct cpu *c = x;

	if (c->forms == FORMS)
		return -1;
	c->form[c->forms] = pixels;
	return c->forms++;
}

static void changed(void *x, int f) { (void)x, (void)f; }

static int derived(void *x)
{
	struct cpu *c = x;
	int i = form(x, NULL);

	if (i < 0)
		return -1;
	c->own[i] = calloc(POTOK_SIDE * POTOK_SIDE, 2);
	c->form[i] = c->own[i];
	return c->own[i] ? i : -1;
}

static int relate(void *x, int f, const struct potok_relation *r)
{
	struct cpu *c = x;

	if (c->pendings == PENDING)
		return -1;
	c->pending[c->pendings].form = f;
	c->pending[c->pendings++].r = *r;
	return 0;
}

static void compute(struct cpu *c, unsigned short *to, const struct potok_relation *r)
{
	const unsigned short *a = r->a < 0 ? to : c->form[r->a], *b = r->b < 0 ? to : c->form[r->b],
			     *d = r->d < 0 ? to : c->form[r->d];
	int i, k;

	for (i = 0; i < POTOK_SIDE * POTOK_SIDE; i++) {
		unsigned p = r->pattern[i / POTOK_SIDE & 7] >> (7 - (i & 7)) & 1 ? r->one : r->zero, out = 0;
		unsigned in[4] = { d[i], b[i], a[i], p };

		for (k = 0; k < 16; k++) {
			unsigned at = (in[3] >> k & 1) << 3 | (in[2] >> k & 1) << 2 | (in[1] >> k & 1) << 1 | (in[0] >> k & 1);

			out |= (r->law >> at & 1) << k;
		}
		to[i] = out;
	}
}

static int ready(void *x, int f) { (void)x, (void)f; return 1; }
static int expect(void *x, const int *f, int n) { (void)x, (void)f, (void)n; return 0; }
static int view(void *x, double pan, double pan_step, double zoom, double zoom_step)
{
	(void)x;
	return pan || pan_step || zoom || zoom_step ? -1 : 0;
}
static int fixed(void *x, const unsigned short *pixels) { (void)x, (void)pixels; return -1; }

static int begin(void *x)
{
	struct cpu *c = x;
	int i;

	for (i = 0; i < c->pendings; i++)
		compute(c, c->own[c->pending[i].form], &c->pending[i].r);
	c->pendings = 0;
	return 0;
}

static int keep(void *x)
{
	struct cpu *c = x;
	int i;

	for (i = 0; i < KEPT && c->used[i]; i++)
		;
	if (i == KEPT)
		return -1;
	c->used[i] = 1;
	memcpy(c->kept[i], c->state[c->now], sizeof(c->kept[i]));
	return i;
}

static void forget(void *x, int kept) { ((struct cpu *)x)->used[kept] = 0; }

static int byte(double v) { return v < 0 ? 0 : v > 255 ? 255 : (int)v; }
static int wide(int five) { return five << 3 | five >> 2; }

/* Along a line every value changes by the same amount, so it is computed once for the first pixel
 * and then only added: 16 bits behind the point, 20 for places in a form. */
static void triangle(struct cpu *c, const struct potok_link *l)
{
	const struct potok_point *a = &l->p[0], *b = &l->p[1], *d = &l->p[2];
	double bx = b->x - a->x, by = b->y - a->y, dx = d->x - a->x, dy = d->y - a->y;
	double area = bx * dy - dx * by, inv, side[3][3];
	double y0 = fmin(a->y, fmin(b->y, d->y)), y1 = fmax(a->y, fmax(b->y, d->y));
	const unsigned short *form = l->law >= POTOK_FORM && l->law <= POTOK_HOLES ? c->form[l->form] : NULL;
	int cover = l->law == POTOK_MIX ? byte(l->cover) : 255, y, k;

	if (fabs(area) < 1e-9)
		return;
	c->area += fabs(area) / 2;
	inv = 1 / area;
	/* Shares of the corners: 1, change with x, change with y. A pixel inside has no negative one. */
	side[1][0] = 0, side[1][1] = dy * inv, side[1][2] = -dx * inv;
	side[2][0] = 0, side[2][1] = -by * inv, side[2][2] = bx * inv;
	side[0][0] = 1, side[0][1] = -side[1][1] - side[2][1], side[0][2] = -side[1][2] - side[2][2];
	for (y = y0 < 0 ? 0 : y0; y < H && y < y1; y++) {
		unsigned short *to = c->state[!c->now] + y * W;
		double py = y + 0.5 - a->y, from = 0, till = W, px;
		int x, end, at[5] = { 0 }, step[5] = { 0 };

		for (k = 0; k < 3; k++) {
			double v = side[k][0] + side[k][2] * py, edge;

			if (side[k][1] == 0) {
				if (v < 0)
					till = 0;
				continue;
			}
			edge = a->x - 0.5 - v / side[k][1];	/* the column where the share is 0 */
			if (side[k][1] > 0)
				from = edge > from ? edge : from;
			else
				till = edge < till ? edge : till;
		}
		if (till <= from)
			continue;
		x = ceil(from);
		end = floor(till) + 1;
		end = end > W ? W : end;
		if (x >= end)
			continue;
		px = x + 0.5 - a->x;
#define LINE(i, m, one) \
		do { \
			double mb = b->m - a->m, md = d->m - a->m; \
			double mx = side[1][1] * mb + side[2][1] * md, my = side[1][2] * mb + side[2][2] * md; \
			at[i] = (int)(long long)floor((a->m + mx * px + my * py) * (one) + 0.5); \
			step[i] = (int)(long long)floor(mx * (one) + 0.5); \
		} while (0)
		LINE(0, r, 65536.);
		LINE(1, g, 65536.);
		LINE(2, b, 65536.);
		if (form) {
			LINE(3, u, 1048576.);
			LINE(4, v, 1048576.);
		}
#undef LINE
		for (; x < end; x++) {
			int out[3], light[3];

			for (k = 0; k < 3; k++) {
				light[k] = at[k] < 0 ? 0 : at[k] > 0xffffff ? 255 : at[k] >> 16;
				at[k] += step[k];
			}
			if (form) {
				int texel = form[(at[4] >> 20 & (POTOK_SIDE - 1)) * POTOK_SIDE + (at[3] >> 20 & (POTOK_SIDE - 1))];

				at[3] += step[3];
				at[4] += step[4];
				if (l->law == POTOK_HOLES && !(texel >> 15))
					continue;
				if (l->law == POTOK_FORM) {
					to[x] = texel & 0x7fff;
					continue;
				}
				for (k = 0; k < 3; k++)
					out[k] = wide(texel >> (10 - 5 * k) & 31) * light[k] >> 11;
			} else {
				for (k = 0; k < 3; k++) {
					out[k] = light[k] >> 3;
					if (cover != 255)
						out[k] = (wide(out[k]) * cover + wide(to[x] >> (10 - 5 * k) & 31) *
							  (255 - cover)) / 255 >> 3;
				}
			}
			to[x] = out[0] << 10 | out[1] << 5 | out[2];
		}
	}
}

static int recall(struct cpu *c, const struct potok_link *l)
{
	const struct potok_point *p = &l->p[0];
	int light[3] = { byte(p->r), byte(p->g), byte(p->b) }, i, k;

	if (l->form < 0 || l->form >= KEPT || !c->used[l->form])
		return -1;
	c->area += W * H;
	for (i = 0; i < W * H; i++) {
		int v = c->kept[l->form][i], out = 0;

		for (k = 0; k < 3; k++) {
			int five = v >> (10 - 5 * k) & 31;

			out = out << 5 | (light[k] == 255 ? five : wide(five) * light[k] >> 11);
		}
		c->state[!c->now][i] = out;
	}
	return 0;
}

static int links(void *x, const struct potok_link *l, int n)
{
	int bad = 0;

	for (; n-- && !bad; l++)
		if (l->law == POTOK_RECALL)
			bad = recall(x, l);
		else
			triangle(x, l);
	return bad;
}

/* In the middle of the screen, each pixel twice in both directions if there is room. */
static void show(struct cpu *c)
{
	const unsigned short *from = c->state[c->now];
	int by = c->v.xres >= 2 * W && c->v.yres >= 2 * H ? 2 : 1, left = (c->v.xres - by * W) / 2,
	    top = (c->v.yres - by * H) / 2 + c->v.yoffset, x, y;

	for (y = 0; y < by * H; y++) {
		unsigned short *to = (unsigned short *)(c->fb + (top + y) * c->f.line_length) + left;

		for (x = 0; x < by * W; x++) {
			unsigned v = from[y / by * W + x / by];

			to[x] = c->v.green.length == 6 ? (v & 0x7fe0) << 1 | (v & 31) : v;
		}
	}
}

static int commit(void *x)
{
	struct cpu *c = x;

	c->now = !c->now;
	if (c->fb)
		show(c);
	return 0;
}

static int observe(void *x, unsigned short *pixels)
{
	struct cpu *c = x;

	memcpy(pixels, c->state[c->now], sizeof(c->state[0]));
	return 0;
}

static void stats(void *x, struct potok_stats *out)
{
	struct cpu *c = x;

	out->area = c->area;
	c->area = 0;
}

const struct potok_executor potok_cpu = {
	"cpu", open_cpu, close_cpu, form, changed, derived, relate, keep, forget,
	ready, expect, view, fixed, begin, links, commit, observe, stats
};
