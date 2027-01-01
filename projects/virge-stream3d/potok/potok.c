/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>
#include "potok.h"

enum { BATCH = 16 };	/* fits into the first cache of a Pentium */

struct made {		/* a derived form, and from which versions of the others it was computed */
	int derived, valid, initialized;
	struct potok_relation r;
	unsigned a, b, d;
};

struct potok {
	const struct potok_executor *how;
	void *x;
	int n, forms, failed, state;	/* state: there is one */
	unsigned steps, links, relations, kept_up;
	unsigned version[POTOK_FORMS];
	struct made made[POTOK_FORMS];
	struct potok_link batch[BATCH];
	/* For options.same: all links of the last state. While the new ones are equal, the executor
	 * hears nothing of them. */
	int same, dirty, holding;
	int last, now, room;	/* links in `old`: of the last state, given or equal so far */
	struct potok_link *old;
	unsigned skipped;
};

const struct potok_executor *potok_find(const char *name)
{
	return !name || !strcmp(name, "virge") ? &potok_virge : !strcmp(name, "cpu") ? &potok_cpu : NULL;
}

struct potok *potok_open(const struct potok_executor *how, const struct potok_options *o)
{
	static const struct potok_options normal;
	struct potok *p = how ? calloc(1, sizeof(*p)) : NULL;

	if (!p)
		return NULL;
	p->how = how;
	p->x = how->open(o ? o : &normal);
	if (p->x) {
		p->same = o && o->same;
		p->dirty = 1;
		return p;
	}
	free(p);
	return NULL;
}

void potok_close(struct potok *p)
{
	p->how->close(p->x);
	free(p->old);
	free(p);
}

int potok_form(struct potok *p, const unsigned short *pixels)
{
	int form = p->how->form(p->x, pixels);

	if (form >= p->forms)
		p->forms = form + 1;
	return form;
}

void potok_changed(struct potok *p, int form)
{
	p->dirty = 1;
	p->version[form]++;
	p->how->changed(p->x, form);
}

int potok_derived(struct potok *p)
{
	int form = p->how->derived(p->x);

	if (form >= p->forms)
		p->forms = form + 1;
	if (form >= 0) {
		p->made[form].derived = 1;
		p->made[form].valid = p->made[form].initialized = 0;
	}
	return form;
}

/* 1: the law depends on the input whose bit in the index is `bit`. */
static int depends(unsigned law, int bit)
{
	int i;

	for (i = 0; i < 16; i++)
		if ((law >> i ^ law >> (i ^ bit)) & 1)
			return 1;
	return 0;
}

int potok_relate(struct potok *p, int form, const struct potok_relation *r)
{
	const int input[3] = { r->a, r->b, r->d };
	unsigned version[3];
	struct made *m;
	int i;

	if (form < 0 || form >= p->forms || !p->made[form].derived || r->law > 0xffff)
		return -1;
	for (i = 0; i < 3; i++) {
		if (input[i] >= p->forms || input[i] == form || (input[i] < 0 && depends(r->law, 4 >> i)))
			return -1;
		version[i] = input[i] < 0 ? 0 : p->version[input[i]];
	}
	m = &p->made[form];
	if (m->valid && !memcmp(&m->r, r, sizeof(*r)) && m->a == version[0] && m->b == version[1] && m->d == version[2]) {
		p->kept_up++;
		return 0;
	}
	m->valid = 0;
	p->dirty = 1;
	if (p->how->relate(p->x, form, r))
		return -1;
	m->r = *r;
	m->a = version[0], m->b = version[1], m->d = version[2];
	m->valid = m->initialized = 1;
	p->version[form]++;
	p->relations++;
	return 0;
}

int potok_update(struct potok *p, int form, int src, unsigned rop,
                 const unsigned char pattern[8], unsigned short one, unsigned short zero)
{
	struct potok_relation r = { 0 };
	unsigned lo = rop & 15, hi = rop >> 4;

	if (!p || !pattern || rop > 255 || form < 0 || form >= p->forms ||
	    !p->made[form].initialized || src < -1 || src >= p->forms || src == form)
		return -1;
	if (src >= 0 && p->made[src].derived && !p->made[src].initialized)
		return -1;
	/* Expand P,S,D into P,A,B,D by duplicating each pair across B. */
	r.law = ((lo & 3) | ((lo & 12) << 2) | ((hi & 3) << 8) | ((hi & 12) << 10));
	r.law |= r.law << 2;
	if (src < 0 && depends(r.law, 4))
		return -1;
	r.a = src;
	r.b = -1;
	r.d = form;
	memcpy(r.pattern, pattern, sizeof(r.pattern));
	r.one = one;
	r.zero = zero;
	if (p->how->relate(p->x, form, &r))
		return -1;
	p->made[form].valid = 0;
	p->version[form]++;
	p->dirty = 1;
	p->relations++;
	return 0;
}

int potok_ready(struct potok *p, int form) { return p->how->ready(p->x, form); }
int potok_expect(struct potok *p, const int *form, int n) { return p->how->expect(p->x, form, n); }

int potok_view(struct potok *p, double pan, double pan_step, double zoom, double zoom_step)
{
	p->dirty = 1;
	return p->how->view(p->x, pan, pan_step, zoom, zoom_step);
}

int potok_fixed(struct potok *p, const unsigned short *pixels)
{
	p->dirty = 1;
	return p->how->fixed(p->x, pixels);
}

/* The new state is another one after all: the executor gets what was held back. */
static void resume(struct potok *p)
{
	int i, n;

	p->holding = 0;
	p->failed |= !!p->how->begin(p->x);
	for (i = 0; i < p->now && !p->failed; i += n) {
		n = p->now - i < BATCH ? p->now - i : BATCH;
		p->failed |= !!p->how->links(p->x, p->old + i, n);
	}
}

static void give(struct potok *p)
{
	unsigned bytes = p->n * sizeof(p->batch[0]);

	p->links += p->n;
	if (p->holding && (p->failed || p->now + p->n > p->last || memcmp(p->old + p->now, p->batch, bytes)))
		resume(p);
	if (p->n && !p->failed && !p->holding && p->how->links(p->x, p->batch, p->n))
		p->failed = 1;
	if (p->same && p->n) {
		if (p->now + p->n > p->room) {
			struct potok_link *more = realloc(p->old, (2 * p->room + 256) * sizeof(*more));

			if (!more) {
				p->failed = 1;
				p->n = 0;
				return;
			}
			p->old = more;
			p->room = 2 * p->room + 256;
		}
		if (!p->holding)
			memcpy(p->old + p->now, p->batch, bytes);
		p->now += p->n;
	}
	p->n = 0;
}

int potok_keep(struct potok *p)
{
	p->dirty = 1;
	return p->state ? p->how->keep(p->x) : -1;
}

void potok_forget(struct potok *p, int kept)
{
	p->dirty = 1;
	p->how->forget(p->x, kept);
}

int potok_begin(struct potok *p)
{
	p->n = p->now = 0;
	p->holding = p->same && !p->dirty;
	p->failed = !p->holding && p->how->begin(p->x);
	return p->failed ? -1 : 0;
}

struct potok_link *potok_link(struct potok *p, int law, int form)
{
	struct potok_link *l;

	if (p->n == BATCH)
		give(p);
	if (law < 0 || law >= POTOK_LAWS ||
	    (law >= POTOK_FORM && law <= POTOK_HOLES && (form < 0 || form >= p->forms)))
		p->failed = 1;
	l = &p->batch[p->n++];
	l->law = law;
	l->form = form;
	l->cover = 255;
	return l;
}

int potok_commit(struct potok *p)
{
	give(p);
	if (p->holding && p->now < p->last)
		resume(p);
	p->dirty = 1;
	if (p->failed || (!p->holding && p->how->commit(p->x)))
		return -1;
	p->skipped += p->holding;
	p->steps++;
	p->state = 1;
	p->dirty = 0;
	p->last = p->now;
	return 0;
}

int potok_observe(struct potok *p, unsigned short *pixels) { return p->how->observe(p->x, pixels); }

void potok_stats(struct potok *p, struct potok_stats *out)
{
	memset(out, 0, sizeof(*out));
	p->how->stats(p->x, out);
	out->steps = p->steps;
	out->links = p->links;
	out->same = p->skipped;
	out->relations = p->relations;
	out->kept_up = p->kept_up;
	p->steps = p->links = p->relations = p->kept_up = p->skipped = 0;
}
