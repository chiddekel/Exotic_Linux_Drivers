/* SPDX-License-Identifier: MIT
 * Runs Potok on an S3 ViRGE: triangles of its 3D engine, forms in its memory. The only file
 * between the games and the card. */
#include <stdio.h>
#include <stdlib.h>
#include "potok.h"
#include "relation.h"
#include "../lib/vs3d.h"

typedef char same_margin[POTOK_MARGIN == VS3D_MAX_MARGIN ? 1 : -1];
/* Points are given to the card library without copying them. */
typedef char same_point[sizeof(struct potok_point) == sizeof(struct vs3d_vertex) ? 1 : -1];
typedef struct vs3d_vertex vertex;	/* read in another file only */

/* A kept state is six surfaces in video memory. The 2D engine copies it there from the buffer on
 * the screen, together with the next transition; no pixel comes near the processor. */
enum { KEPT = 2, TILES = 6 };
struct kept {
	int used, copied;	/* copied: by a transition that was committed */
	int tile[TILES];
};
/* Derived forms are surfaces, computed by the 2D engine before the triangles with the shortest plan
 * of potok/relation.c. Some laws need or gain from a bank with a function of A and B; it stays, so
 * the next relation of the same forms finds it. */
enum { BANKS = 2, STEPS = VS3D_MAX_OPS - (KEPT + 1) * TILES };
struct bank {
	int a, b, surface;	/* surface -1: this bank does not exist */
	int holds;		/* function, REL_UNKNOWN: nothing useful */
	unsigned used;
};
struct pending {
	int dst, src;		/* forms */
	unsigned char code;
	struct potok_relation r;	/* for the pattern */
};
/* The search for a plan is slow on a Pentium, and programs use few laws. */
enum { PLANS = 64 };
struct known {
	int bank;		/* 1 + the argument of relation_compile(), 0: free */
	struct relation_plan p;
};
struct card {
	struct vs3d *g;
	struct bank bank[BANKS];
	struct known known[PLANS];
	unsigned clock;
	struct pending step[STEPS];
	int steps;		/* not yet in a transition that was committed */
	struct kept kept[KEPT];
	int first;		/* no link of this transition was given yet */
};

static int tile_width(int i) { return i % 3 == 2 ? POTOK_WIDTH - 2 * POTOK_SIDE : POTOK_SIDE; }
static int tile_height(int i) { return i / 3 ? POTOK_HEIGHT - POTOK_SIDE : POTOK_SIDE; }

static int copy(struct card *c, int dst, int src, int dx, int dy, int sx, int sy, int i)
{
	struct vs3d_op o = { 0 };

	if (dst < 0 || src < 0)
		return -1;
	o.dst = dst;
	o.src = src;
	o.rop = 0xcc;
	o.dx = dx, o.dy = dy;
	o.sx = sx, o.sy = sy;
	o.w = tile_width(i), o.h = tile_height(i);
	return vs3d_op(c->g, &o);
}

static void *open_card(const struct potok_options *o)
{
	struct card *c = calloc(1, sizeof(*c));
	const struct vs3d_config *way = vs3d_config_find(o->way ? o->way : "ALL+clock");
	struct vs3d *g = c && way ? vs3d_open(way) : NULL;

	if (!way)
		fprintf(stderr, "potok: unknown way \"%s\"; see vs3d-bench --list\n", o->way);
	if (g && (o->margin || o->zoom || o->fixed) && vs3d_wide(g, o->margin, o->fixed, o->zoom)) {
		vs3d_close(g);
		g = NULL;
	}
	if (!g) {
		free(c);
		return NULL;
	}
	c->g = g;
	c->bank[0].surface = c->bank[1].surface = -1;
	vs3d_vsync(g, way->frames == 1);	/* with two the next one may be drawn before the retrace */
	vs3d_pace(g, o->retraces ? o->retraces : 1);
	vs3d_frame_limit(g, o->forms ? o->forms : VS3D_FRAME_TEXTURES);
	return c;
}

static void close_card(void *x)
{
	struct card *c = x;

	vs3d_close(c->g);
	free(c);
}

static int form(void *x, const unsigned short *pixels) { return vs3d_texture(((struct card *)x)->g, pixels); }

static void banks_forget(struct card *c, int f)
{
	int i;

	for (i = 0; i < BANKS; i++)
		if (c->bank[i].a == f || c->bank[i].b == f)
			c->bank[i].holds = REL_UNKNOWN;
}

static void changed(void *x, int tex)
{
	vs3d_texture_changed(((struct card *)x)->g, tex);
	banks_forget(x, tex);
}

static int derived(void *x) { return vs3d_surface(((struct card *)x)->g); }

static struct bank *find_bank(struct card *c, int a, int b, int make)
{
	struct bank *k = &c->bank[0];
	int i;

	for (i = 0; i < BANKS; i++) {
		if (c->bank[i].surface >= 0 && c->bank[i].a == a && c->bank[i].b == b)
			return &c->bank[i];
		if (c->bank[i].surface < 0 || (k->surface >= 0 && c->bank[i].used < k->used))
			k = &c->bank[i];
	}
	if (!make || (k->surface < 0 && (k->surface = vs3d_surface(c->g)) < 0))
		return NULL;
	k->a = a;
	k->b = b;
	k->holds = REL_UNKNOWN;
	return k;
}

static const struct relation_plan *plan(struct card *c, unsigned law, int before, int bank)
{
	struct known *k = &c->known[(law * 31 + (law >> 8) + before * 7 + bank) % PLANS];

	if (k->bank != 1 + bank || k->p.law != law || k->p.before != before) {
		relation_compile(law, before, bank, &k->p);
		k->bank = 1 + bank;
	}
	return &k->p;
}

static int relate(void *x, int f, const struct potok_relation *r)
{
	struct card *c = x;
	struct bank *k;
	const struct relation_plan *p;
	int i, in[5], bank = 0;

	/* Only potok_update can pass D == f. Keep the existing surface as D. */
	if (r->d == f) {
		struct pending *s;

		if (c->steps >= STEPS)
			return -1;
		s = &c->step[c->steps++];
		s->dst = f;
		s->src = r->a < 0 ? f : r->a;
		s->code = (r->law & 3) | ((r->law >> 2) & 12) |
		          ((r->law >> 4) & 48) | ((r->law >> 6) & 192);
		s->r = *r;
		banks_forget(c, f);
		return 0;
	}
	k = find_bank(c, r->a, r->b, 0);
	p = plan(c, r->law, k ? k->holds : REL_UNKNOWN, r->a >= 0 && r->b >= 0);
	for (i = 0; i < p->steps; i++)
		bank |= p->step[i].dst == REL_C || p->step[i].src == REL_C;
	if (bank && !k && !(k = find_bank(c, r->a, r->b, 1)))
		p = plan(c, r->law, REL_UNKNOWN, bank = 0);	/* no room for it */
	if (relation_verify(p) || c->steps + p->steps > STEPS)
		return -1;
	/* An input that the law does not use can be anything; the result itself always exists. */
	in[REL_A] = r->a < 0 ? f : r->a;
	in[REL_B] = r->b < 0 ? f : r->b;
	in[REL_D] = r->d < 0 ? f : r->d;
	in[REL_C] = bank ? k->surface : f;
	in[REL_X] = f;
	for (i = 0; i < p->steps; i++) {
		struct pending *s = &c->step[c->steps++];

		s->dst = in[p->step[i].dst];
		s->src = in[p->step[i].src];
		s->code = p->step[i].code;
		s->r = *r;
	}
	banks_forget(c, f);
	if (bank) {
		k->holds = p->after;
		k->used = ++c->clock;
	}
	return 0;
}

static int give_steps(struct card *c)
{
	int i, bad = 0;

	for (i = 0; i < c->steps && !bad; i++) {
		const struct pending *s = &c->step[i];
		const unsigned char *row = s->r.pattern;
		struct vs3d_op o = { 0 };
		int dst = vs3d_slot(c->g, s->dst), src = vs3d_slot(c->g, s->src);

		if (dst < 0 || src < 0)
			return -1;
		o.dst = dst;
		o.src = src;
		o.rop = s->code;
		o.w = o.h = POTOK_SIDE;
		o.pattern[0] = row[0] | row[1] << 8 | row[2] << 16 | (unsigned)row[3] << 24;
		o.pattern[1] = row[4] | row[5] << 8 | row[6] << 16 | (unsigned)row[7] << 24;
		o.fg = s->r.one;
		o.bg = s->r.zero;
		bad = vs3d_op(c->g, &o);
	}
	return bad;
}

static void forget(void *x, int kept)
{
	struct card *c = x;
	int i;

	for (i = 0; i < TILES && c->kept[kept].used; i++)
		if (c->kept[kept].tile[i] >= 0)
			vs3d_surface_free(c->g, c->kept[kept].tile[i]);
	c->kept[kept].used = 0;
}

static int keep(void *x)
{
	struct card *c = x;
	int k, i;

	for (k = 0; k < KEPT && c->kept[k].used; k++)
		;
	if (k == KEPT)
		return -1;
	c->kept[k].used = 1;
	c->kept[k].copied = 0;
	for (i = 0; i < TILES; i++)
		c->kept[k].tile[i] = -1;
	for (i = 0; i < TILES; i++) {
		c->kept[k].tile[i] = vs3d_surface(c->g);
		if (c->kept[k].tile[i] < 0) {
			forget(x, k);
			return -1;
		}
	}
	return k;
}

static int ready(void *x, int f) { return vs3d_is_resident(((struct card *)x)->g, f); }
static int expect(void *x, const int *f, int n) { return vs3d_hint(((struct card *)x)->g, f, n); }
static int view(void *x, double pan, double pan_step, double zoom, double zoom_step)
{
	return vs3d_motion(((struct card *)x)->g, pan, pan_step, zoom, zoom_step);
}
static int fixed(void *x, const unsigned short *pixels) { return vs3d_hud(((struct card *)x)->g, pixels); }

static int begin(void *x)
{
	struct card *c = x;
	int k, i, bad = vs3d_begin(c->g);

	c->first = 1;
	for (k = 0; k < KEPT; k++)
		for (i = 0; i < TILES && !bad && c->kept[k].used && !c->kept[k].copied; i++)
			bad = copy(c, vs3d_slot(c->g, c->kept[k].tile[i]), VS3D_PREVIOUS, 0, 0,
				   i % 3 * POTOK_SIDE, i / 3 * POTOK_SIDE, i);
	return bad || give_steps(c) ? -1 : 0;
}

static int recall(struct card *c, const struct potok_link *l)
{
	const struct potok_point *p = &l->p[0];
	const struct kept *k = &c->kept[l->form];
	int i, j, bad = 0;

	if (l->form < 0 || l->form >= KEPT || !k->used)
		return -1;
	for (i = 0; i < TILES && !bad; i++) {
		double x = i % 3 * POTOK_SIDE, y = i / 3 * POTOK_SIDE, w = tile_width(i), h = tile_height(i);
		struct vs3d_vertex q[4] = { { x, y, 0, 0 }, { x + w, y, w, 0 }, { x + w, y + h, w, h }, { x, y + h, 0, h } };

		/* Copies come before all triangles, so only the first link can be one. */
		if (c->first && p->r >= 255 && p->g >= 255 && p->b >= 255) {
			bad = copy(c, VS3D_CURRENT, vs3d_slot(c->g, k->tile[i]), x, y, 0, 0, i);
			continue;
		}
		for (j = 0; j < 4; j++)
			q[j].r = p->r, q[j].g = p->g, q[j].b = p->b;
		for (j = 0; j < 2 && !bad; j++) {
			struct vs3d_vertex v[3] = { q[0], q[1 + j], q[2 + j] };

			bad = vs3d_triangle_lit(c->g, v, k->tile[i]);
		}
	}
	return bad;
}

static int links(void *of, const struct potok_link *l, int n)
{
	struct card *c = of;
	struct vs3d *x = c->g;
	int bad = 0;

	for (; n-- && !bad; l++) {
		const vertex *v = (const vertex *)l->p;

		switch (l->law) {
		case POTOK_COLOR:
			bad = vs3d_triangle(x, v, -1);
			break;
		case POTOK_FORM:
			bad = vs3d_triangle(x, v, l->form);
			break;
		case POTOK_LIGHT:
			bad = vs3d_triangle_lit(x, v, l->form);
			break;
		case POTOK_HOLES:
			bad = vs3d_triangle_key(x, v, l->form);
			break;
		case POTOK_MIX:
			bad = vs3d_triangle_mix(x, v, l->cover);
			break;
		case POTOK_RECALL:
			bad = recall(c, l);
			break;
		default:
			bad = -1;
		}
		c->first = 0;
	}
	return bad;
}

static int commit(void *x)
{
	struct card *c = x;
	int k;

	if (vs3d_end(c->g))
		return -1;
	for (k = 0; k < KEPT; k++)
		c->kept[k].copied = 1;
	c->steps = 0;
	return 0;
}

static int observe(void *x, unsigned short *pixels) { return vs3d_read(((struct card *)x)->g, pixels); }

static void stats(void *x, struct potok_stats *out)
{
	struct vs3d_counters c;

	vs3d_counters(((struct card *)x)->g, &c);
	out->loads = c.uploads;
	out->reused = c.cache_hits;
	out->held = c.slots;
	out->idle_ns = c.gap_ns;
	out->shown = c.shown;
	out->late = c.late;
	out->area = c.pixels;
	out->load_ns = c.upload_ns;
	out->give_ns = c.submit_ns;
	out->wait_ns = c.wait_ns;
}

const struct potok_executor potok_virge = {
	"virge", open_card, close_card, form, changed, derived, relate, keep, forget,
	ready, expect, view, fixed, begin, links, commit, observe, stats
};
