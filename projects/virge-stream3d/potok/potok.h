/* SPDX-License-Identifier: MIT
 * Potok: the only thing a game sees. A program describes how the next state follows from the
 * present one; an executor finds out how its machine does that. Nothing here names a card.
 *
 *	next state = transition(state, links)
 *
 *	struct potok *p = potok_open(&potok_virge, NULL);
 *	int form = potok_form(p, pixels);
 *	potok_begin(p);
 *	l = potok_link(p, POTOK_LIGHT, form);	// fill l->p[0..2]
 *	if (potok_commit(p)) ...		// the first problem of the whole transition
 *	potok_close(p);
 *
 * State:  320x240 colours, ZRGB1555. The new one starts undefined: links must cover it.
 * Form:   information that links refer to, 128x128 colours ARGB1555, or a whole earlier state.
 *         potok_keep() makes such a form of the last state, at any time without reading it.
 * Link:   a region of the state, a form and a law. The order of the links has a meaning.
 * View:   the finished state shown at another place or size, without a transition. */
#ifndef POTOK_H
#define POTOK_H

#define POTOK_WIDTH 320
#define POTOK_HEIGHT 240
#define POTOK_SIDE 128		/* of a form */

#define POTOK_FORMS 512

/* What a derived form is: every bit of it depends on the same bit of the pattern P and of up to three
 * other forms. bit (P << 3 | A << 2 | B << 1 | D) of `law` is the result. */
struct potok_relation {
	unsigned law;		/* 16 bits; 0xff00 is P, 0xf0f0 is A, 0xcccc is B, 0xaaaa is D */
	int a, b, d;		/* forms, none of them the derived one; -1: the law does not use it */
	unsigned char pattern[8];	/* rows of 8 texels, the highest bit left; repeats */
	unsigned short one, zero;	/* P where the bit is 1, and where it is 0 */
};

enum {	/* laws of a triangle */
	POTOK_COLOR,		/* colours of the corners */
	POTOK_FORM,		/* the form as it is */
	POTOK_LIGHT,		/* the form times the colours of the corners, 255 changes nothing */
	POTOK_HOLES,		/* the same; where the top bit of the form is 0, the state stays */
	POTOK_MIX,		/* colours of the corners over the state, l->cover from 0 to 255 */
	POTOK_RECALL,		/* the whole state is the one of potok_keep(), times the colour of p[0] */
	POTOK_LAWS
};

struct potok_point {
	double x, y;		/* of the state, origin at the top left */
	double u, v;		/* of the form; it repeats */
	double r, g, b;		/* 0 to 255 */
};

struct potok_link {
	int law, form;
	double cover;
	struct potok_point p[3];
};

struct potok_options {		/* 0: the default */
	int retraces;		/* a new state every so many retraces, 1 */
	int forms;		/* in one transition at most, 24 */
	const char *screen;	/* for an executor without its own screen: a frame buffer */
};

struct potok_stats {		/* since the last call */
	unsigned steps, links, loads;	/* loads: forms that had to be carried to the executor */
	unsigned relations, kept_up;	/* computed; and those that had not changed */
	unsigned shown, late;
	double area;		/* pixels of all links */
	double load_ns, give_ns, wait_ns;
};

struct potok_executor {
	const char *name;
	void *(*open)(const struct potok_options *o);
	void (*close)(void *x);
	int (*form)(void *x, const unsigned short *pixels);
	void (*changed)(void *x, int form);
	int (*derived)(void *x);
	int (*relate)(void *x, int form, const struct potok_relation *r);
	int (*keep)(void *x);
	void (*forget)(void *x, int kept);
	int (*begin)(void *x);
	int (*links)(void *x, const struct potok_link *l, int n);
	int (*commit)(void *x);
	int (*observe)(void *x, unsigned short *pixels);
	void (*stats)(void *x, struct potok_stats *out);
};
extern const struct potok_executor potok_virge;	/* S3 ViRGE through vs3d.ko */
extern const struct potok_executor potok_cpu;	/* no card; the reference */
const struct potok_executor *potok_find(const char *name);

struct potok;
struct potok *potok_open(const struct potok_executor *how, const struct potok_options *o);
void potok_close(struct potok *p);

/* The pixels stay with the caller. potok_changed() after writing to them, between transitions
 * or before the first link of this transition that uses them. */
int potok_form(struct potok *p, const unsigned short *pixels);
void potok_changed(struct potok *p, int form);

/* A form that follows from others, without pixels of the caller. potok_relate() says how, before
 * potok_begin(); it is computed there, only if the relation or one of its forms has changed. In
 * one transition the relations follow each other in the order of the calls. */
int potok_derived(struct potok *p);
int potok_relate(struct potok *p, int form, const struct potok_relation *r);

/* The last state, for POTOK_RECALL in later transitions; before potok_begin(). -1: no state yet, or
 * no room. The executor may have little room for such states: forget them early. */
int potok_keep(struct potok *p);
void potok_forget(struct potok *p, int kept);

int potok_begin(struct potok *p);
/* Never NULL. The link is complete when the next one is asked for, or at potok_commit(). */
struct potok_link *potok_link(struct potok *p, int law, int form);
int potok_commit(struct potok *p);	/* -1: this transition did not happen */
int potok_observe(struct potok *p, unsigned short *pixels);	/* waits for the last state */
void potok_stats(struct potok *p, struct potok_stats *out);
#endif
