/* SPDX-License-Identifier: GPL-2.0-only
 * The same relations by three ways: C on the processor and an upload, blits on the ViRGE, and a
 * processor that changes one input while the card does the relation. Each way includes everything:
 * preparation, transfer, waiting. The pictures of all ways must be equal.
 *	vs3d-relatebench [pictures]
 * In an emulator the numbers compare the ways of the program, not the hardware. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#include "../potok/potok.h"
#include "../potok/relation.h"

enum { N = POTOK_SIDE * POTOK_SIDE, WORDS = N / 2, MADE = 4 };
enum { P_ = 0xff00, A_ = 0xf0f0, B_ = 0xcccc, D_ = 0xaaaa };

/* The laws as C and as truth tables, from the same text. */
#define ACCUMULATE(p, a, b, d) ((d) ^ ((p) & (a)))
#define SELECT(p, a, b, d) (((p) & (a)) | (~(p) & (b)))
#define MAJORITY(p, a, b, d) ((((a) & (b)) | ((d) & ((a) | (b)))) ^ (p))
#define HARD(p, a, b, d) ((((a) & ~(p)) ^ ((b) & (d))) | ((p) & (a) & ~(b) & (d)))

/* Two pixels at a time; the pattern repeats after four words, so a row needs it once. */
#define MAKE(name, LAW) \
static void name(unsigned *x, const unsigned *a, const unsigned *b, const unsigned *d, const struct potok_relation *r) \
{ \
	int y, i, k; \
	for (y = 0; y < POTOK_SIDE; y++) { \
		unsigned row = r->pattern[y & 7], p[4]; \
		for (k = 0; k < 4; k++) \
			p[k] = (row >> (7 - 2 * k) & 1 ? r->one : r->zero) | \
			       (unsigned)(row >> (6 - 2 * k) & 1 ? r->one : r->zero) << 16; \
		for (i = 0; i < POTOK_SIDE / 2; i += 4, x += 4, a += 4, b += 4, d += 4) { \
			x[0] = LAW(p[0], a[0], b[0], d[0]); \
			x[1] = LAW(p[1], a[1], b[1], d[1]); \
			x[2] = LAW(p[2], a[2], b[2], d[2]); \
			x[3] = LAW(p[3], a[3], b[3], d[3]); \
		} \
	} \
}
MAKE(accumulate, ACCUMULATE)
MAKE(choose, SELECT)
MAKE(majority, MAJORITY)
MAKE(hard, HARD)

static const struct {
	const char *name;
	unsigned law;
	void (*c)(unsigned *, const unsigned *, const unsigned *, const unsigned *, const struct potok_relation *);
} laws[] = {
	{ "D ^ (P & A)", ACCUMULATE(P_, A_, B_, D_) & 0xffff, accumulate },
	{ "P ? A : B", SELECT(P_, A_, B_, D_) & 0xffff, choose },
	{ "majority(A,B,D) ^ P", MAJORITY(P_, A_, B_, D_) & 0xffff, majority },
	{ "((A&~P)^(B&D))|(P&A&~B&D)", HARD(P_, A_, B_, D_) & 0xffff, hard },
};

static unsigned input[3][WORDS], made[MADE][WORDS];
static unsigned short seen[2][POTOK_WIDTH * POTOK_HEIGHT];

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec * 1e-6;
}

static double processor(void)
{
	struct rusage r;

	getrusage(RUSAGE_SELF, &r);
	return (r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) * 1e-3;
}

static void quad(struct potok *p, int form, int left, int top)
{
	static const int corner[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	int i, k;

	for (i = 0; i < 2; i++) {
		struct potok_link *l = potok_link(p, POTOK_FORM, form);

		for (k = 0; k < 3; k++) {
			int q = corner[i][k], u = q == 1 || q == 2 ? POTOK_SIDE : 0, v = q >= 2 ? POTOK_SIDE : 0;
			struct potok_point at = { left + u, top + v, u, v, 0, 0, 0 };

			l->p[k] = at;
		}
	}
}

enum { NOTHING, IN_C, ON_CARD };

/* `moving`: an input changes for each picture, not only the pattern. */
static int run(int law, int way, int moving, int pictures, double ms[2], unsigned short *out)
{
	struct potok_options o = { .way = "ALL" };	/* as fast as possible, no clock */
	struct potok *p = potok_open(&potok_virge, &o);
	int in[3], form[MADE], i, k, bad = 0;
	unsigned seed = 5;
	double t = 0, c = 0;

	if (!p)
		return -1;
	for (i = 0; i < 3; i++) {
		for (k = 0; k < WORDS; k++)
			input[i][k] = (seed = seed * 1664525 + 1013904223) >> 3;
		in[i] = potok_form(p, (unsigned short *)input[i]);
	}
	for (i = 0; i < MADE; i++)
		form[i] = way == ON_CARD ? potok_derived(p) : potok_form(p, (unsigned short *)made[i]);
	for (k = -4; k < pictures && !bad; k++) {
		if (!k) {	/* the first uploads are not part of it */
			bad = potok_observe(p, out);
			t = now();
			c = processor();
		}
		if (moving) {
			for (i = 0; i < WORDS; i++)
				input[0][i] += 0x00210021;
			potok_changed(p, in[0]);
		}
		for (i = 0; i < MADE && way != NOTHING; i++) {
			struct potok_relation r = { laws[law].law, in[0], in[1], in[2],
						    { 0x0f, 0x33, 0x55, k, 0xc3, 0xa5, i, 0xf0 }, 0x7fff, 0 };

			if (way == ON_CARD) {
				bad |= potok_relate(p, form[i], &r);
			} else {
				laws[law].c(made[i], input[0], input[1], input[2], &r);
				potok_changed(p, form[i]);
			}
		}
		bad |= potok_begin(p);
		for (i = 0; i < MADE; i++)
			quad(p, form[i], i % 2 * POTOK_SIDE, i / 2 * 112);
		bad |= potok_commit(p);
	}
	bad |= potok_observe(p, out);
	ms[0] = (now() - t) / pictures;
	ms[1] = (processor() - c) / pictures;
	potok_close(p);
	return bad;
}

int main(int argc, char **argv)
{
	int pictures = argc > 1 ? atoi(argv[1]) : 100, law, moving, failed = 0, passed = 0, x, y;
	double none[2], c[2], card[2];

	if (pictures < 1)
		return 2;
	failed += run(0, NOTHING, 0, pictures, none, seen[0]) != 0;
	printf("%d derived forms of 128x128 per picture; ms per picture, with waiting (processor time)\n", MADE);
	printf("only drawing: %.2f (%.2f)\n", none[0], none[1]);
	for (moving = 0; moving < 2; moving++)
		for (law = 0; law < (int)(sizeof(laws) / sizeof(laws[0])); law++) {
			struct relation_plan p;
			int wrong = 0;

			relation_compile(laws[law].law, REL_UNKNOWN, 1, &p);
			if (run(law, IN_C, moving, pictures, c, seen[0]) || run(law, ON_CARD, moving, pictures, card, seen[1])) {
				printf("FAIL %s: a transition did not happen\n", laws[law].name);
				failed++;
				continue;
			}
			for (y = 0; y < 240; y++)	/* what the forms cover */
				for (x = 0; x < 2 * POTOK_SIDE; x++)
					wrong += seen[0][y * 320 + x] != seen[1][y * 320 + x];
			printf("%s %-26s %-14s %d steps: C %6.2f (%5.2f), %s %6.2f (%5.2f), %d pixels differ\n",
			       wrong ? "FAIL" : "ok  ", laws[law].name, moving ? "input changes" : "pattern changes", p.steps, c[0], c[1],
			       moving ? "mixed" : "ViRGE", card[0], card[1], wrong);
			wrong ? failed++ : passed++;
		}
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
