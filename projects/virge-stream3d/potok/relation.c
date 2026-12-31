/* SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "relation.h"

/* P does not change during a plan. So a code is two independent functions of (source, destination),
 * its high half for P = 1 and its low half for P = 0, and only the order of the sources is common.
 * The search therefore runs over orders of sources. For each it keeps the set of all functions of
 * (A, B, D) that some choice of codes can reach, 8 bits each: 256 possible, not 65536. */
struct search {
	unsigned want[2];		/* for P = 0 and 1 */
	unsigned char source[4];	/* A, B, D, C as functions of (A, B, D) */
	int sources, best;		/* steps for X in the best plan so far */
	unsigned char order[REL_MAX_STEPS];
	unsigned char from[REL_MAX_STEPS][256], how[REL_MAX_STEPS][256], seen[REL_MAX_STEPS][256];
	unsigned char list[REL_MAX_STEPS][256];
	struct relation_plan *plan;
	int prepared;			/* steps for the bank */
};

/* Function `how` of a source and a destination, bit (source << 1 | destination). */
static unsigned apply(unsigned how, unsigned s, unsigned d)
{
	return ((how & 1 ? ~s & ~d : 0) | (how & 2 ? ~s & d : 0) | (how & 4 ? s & ~d : 0) | (how & 8 ? s & d : 0)) & 255;
}

static void found(struct search *q, int steps)
{
	int half, i;

	q->best = steps;
	for (i = 0; i < steps; i++) {
		struct relation_step x = { 0, 0, REL_X };

		x.src = q->order[i];
		q->plan->step[q->prepared + i] = x;
	}
	for (half = 0; half < 2; half++) {
		unsigned v = q->want[half];

		for (i = steps; i--; v = q->from[i][v])
			q->plan->step[q->prepared + i].code |= q->how[i][v] << (4 * half);
	}
	q->plan->steps = q->prepared + steps;
}

/* The function that makes `want` of a source and a destination, -1: none. */
static int solve(unsigned want, unsigned s, unsigned d)
{
	unsigned part[4], i, how = 0;

	part[0] = ~s & ~d & 255;
	part[1] = ~s & d & 255;
	part[2] = s & ~d & 255;
	part[3] = s & d & 255;
	for (i = 0; i < 4; i++)
		if (part[i] & want) {
			if (part[i] & ~want)
				return -1;
			how |= 1 << i;
		}
	return how;
}

/* Can one more step with source k end the plan? It is solved, not searched. */
static int last(struct search *q, int depth, int count, int k)
{
	int half, i, how = 0;

	q->order[depth] = k;
	for (half = 0; half < 2; half++) {
		unsigned want = q->want[half];

		if (!depth) {			/* X is unknown: must not depend on it */
			int a = solve(want, q->source[k], 0), b = solve(want, q->source[k], 255);

			if (a < 0 || b < 0)
				return 0;
			q->how[0][want] = a | b;
			continue;
		}
		for (i = 0; i < count; i++) {
			how = solve(want, q->source[k], q->list[depth - 1][i]);
			if (how >= 0)
				break;
		}
		if (i == count)
			return 0;
		q->from[depth][want] = q->list[depth - 1][i];
		q->how[depth][want] = how;
	}
	return 1;
}

static void walk(struct search *q, int depth, int count)
{
	int k, i, how;

	for (k = 0; k < q->sources && depth + 1 < q->best; k++)
		if ((!depth || q->order[depth - 1] != k) && last(q, depth, count, k))
			found(q, depth + 1);
	/* The same source twice in a row is one step. */
	for (k = 0; k < q->sources && depth + 2 < q->best; k++) {
		unsigned s = q->source[k];
		int n = 0;

		if (depth && q->order[depth - 1] == k)
			continue;
		memset(q->seen[depth], 0, 256);
		q->order[depth] = k;
		for (i = 0; i < count; i++)
			for (how = 0; how < 16; how++) {
				unsigned v = depth ? q->list[depth - 1][i] : 0, w;

				/* The first step finds an unknown X: only functions of the source alone. */
				if (!depth && ((how & 1) != (how >> 1 & 1) || (how >> 2 & 1) != how >> 3))
					continue;
				w = apply(how, s, v);
				if (q->seen[depth][w])
					continue;
				q->seen[depth][w] = 1;
				q->from[depth][w] = v;
				q->how[depth][w] = how;
				q->list[depth][n++] = w;
			}
		walk(q, depth + 1, n);
	}
}

/* Functions of (A, B, D), 8 bits, from those of (A, B). */
static unsigned widen(int bank)
{
	return (bank & 1 ? 0x03 : 0) | (bank & 2 ? 0x0c : 0) | (bank & 4 ? 0x30 : 0) | (bank & 8 ? 0xc0 : 0);
}

int relation_bank(int from, int to, struct relation_step step[2])
{
	static const unsigned char input[2] = { 0xf0, 0xcc };
	unsigned want = widen(to), was = from == REL_UNKNOWN ? 0 : widen(from);
	int k, i;

	if (from == to)
		return 0;
	for (k = 0; k < 2; k++) {
		unsigned need = 0, never = 0;	/* functions that must be 1 or 0 at (source, old bank) */

		for (i = 0; i < 8; i++) {
			int s = input[k] >> i & 1, old;

			for (old = 0; old < 2; old++)
				if (from == REL_UNKNOWN || old == (int)(was >> i & 1))
					*(want >> i & 1 ? &need : &never) |= 1u << (s << 1 | old);
		}
		if (need & never)
			continue;
		step[0].code = need * 17;
		step[0].src = k;
		step[0].dst = REL_C;
		return 1;
	}
	step[0].code = 0xcc;		/* B, and then A as the other input */
	step[0].src = REL_B;
	step[1].code = to * 17;
	step[1].src = REL_A;
	step[0].dst = step[1].dst = REL_C;
	return 2;
}

void relation_compile(unsigned law, int before, int bank, struct relation_plan *p)
{
	struct search q;
	int most, cost, h;

	memset(p, 0, sizeof(*p));
	memset(&q, 0, sizeof(q));
	p->law = law;
	p->before = p->after = before;
	q.plan = p;
	q.want[0] = law & 255;
	q.want[1] = law >> 8 & 255;
	q.source[REL_A] = 0xf0;
	q.source[REL_B] = 0xcc;
	q.source[REL_D] = 0xaa;
	q.sources = 3;
	q.best = 5 + 1;			/* what is not possible in 5 is not possible at all */
	walk(&q, 0, 1);
	if (!bank)
		return;
	/* A bank that holds nothing never makes a possible law shorter: relcompile --check proves it
	 * with bank 2, which searches nevertheless. */
	if (before == REL_UNKNOWN && p->steps && bank != 2)
		return;
	/* Short plans first: the work grows fast with the length. */
	q.sources = 4;
	for (most = 1; most < (p->steps ? p->steps : REL_MAX_STEPS + 1); most++)
		for (cost = 0; cost <= 2 && cost < most; cost++)
			for (h = 1; h < 15; h++) {
				struct relation_step step[2];
				struct relation_plan save = *p;

				if (relation_bank(before, h, step) != cost)
					continue;
				memset(p->step, 0, sizeof(p->step));
				memcpy(p->step, step, cost * sizeof(step[0]));
				q.prepared = cost;
				q.source[REL_C] = widen(h);
				q.best = most - cost + 1;
				p->steps = 0;
				walk(&q, 0, 1);
				if (p->steps) {
					p->after = h;
					return;
				}
				*p = save;
			}
}

int relation_verify(const struct relation_plan *p)
{
	int i, j, junk;

	if (p->steps < 1 || p->steps > REL_MAX_STEPS || p->law > 0xffff)
		return -1;
	for (junk = 0; junk < 4; junk++)
		for (i = 0; i < 16; i++) {
			int v[5], a = i >> 2 & 1, b = i >> 1 & 1;

			v[REL_A] = a;
			v[REL_B] = b;
			v[REL_D] = i & 1;
			v[REL_X] = junk & 1;
			v[REL_C] = p->before == REL_UNKNOWN ? junk >> 1 : p->before >> (2 * a + b) & 1;
			for (j = 0; j < p->steps; j++) {
				const struct relation_step *s = &p->step[j];

				if (s->src > REL_C || (s->dst != REL_C && s->dst != REL_X) || s->src == s->dst)
					return -1;
				v[s->dst] = s->code >> (4 * (i >> 3) + 2 * v[s->src] + v[s->dst]) & 1;
			}
			if (v[REL_X] != (int)(p->law >> i & 1))
				return -1;
			if (p->after != REL_UNKNOWN && v[REL_C] != (p->after >> (2 * a + b) & 1))
				return -1;
		}
	return 0;
}
