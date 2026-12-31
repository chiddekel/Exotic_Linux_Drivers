/* SPDX-License-Identifier: MIT */
#include <stdlib.h>
#include <string.h>
#include "potok.h"

enum { BATCH = 16 };	/* fits into the first cache of a Pentium */

struct potok {
	const struct potok_executor *how;
	void *x;
	int n, forms, failed, state;	/* state: there is one */
	unsigned steps, links;
	struct potok_link batch[BATCH];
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
	if (p->x)
		return p;
	free(p);
	return NULL;
}

void potok_close(struct potok *p)
{
	p->how->close(p->x);
	free(p);
}

int potok_form(struct potok *p, const unsigned short *pixels)
{
	int form = p->how->form(p->x, pixels);

	if (form >= p->forms)
		p->forms = form + 1;
	return form;
}

void potok_changed(struct potok *p, int form) { p->how->changed(p->x, form); }

static void give(struct potok *p)
{
	if (p->n && !p->failed && p->how->links(p->x, p->batch, p->n))
		p->failed = 1;
	p->links += p->n;
	p->n = 0;
}

int potok_keep(struct potok *p) { return p->state ? p->how->keep(p->x) : -1; }
void potok_forget(struct potok *p, int kept) { p->how->forget(p->x, kept); }

int potok_begin(struct potok *p)
{
	p->n = 0;
	p->failed = !!p->how->begin(p->x);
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
	if (p->failed || p->how->commit(p->x))
		return -1;
	p->steps++;
	p->state = 1;
	return 0;
}

int potok_observe(struct potok *p, unsigned short *pixels) { return p->how->observe(p->x, pixels); }

void potok_stats(struct potok *p, struct potok_stats *out)
{
	memset(out, 0, sizeof(*out));
	p->how->stats(p->x, out);
	out->steps = p->steps;
	out->links = p->links;
	p->steps = p->links = 0;
}
