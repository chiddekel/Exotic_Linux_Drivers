/* SPDX-License-Identifier: GPL-2.0-only
 * The plans that the compilers of the prototypes made (one and two results, sequences of states,
 * minimal instruction set, evolution of the bank C) run through vs3d.ko, without the driver of the
 * prototypes. Every pixel is compared with rel_reference() of prototypes/potok-v0.27/relation.h. */
#include <stdio.h>
#include <string.h>
#include "rrs_plans.h"
#include "grpo_plans.h"
#include "dual_plans.h"
#include "rel_plans.h"
#include "redundant_plans.h"
#include "direct_plans.h"
#include "isa_plan.h"
#include "isa_demo.h"
#include "slot.h"
/* The prototypes use some of the same names; their functions are complete here. */
#undef REL_MAX_STEPS
#undef REL_D
#undef POTOK_RELATION_H
#define relation_plan our_plan
#include "../potok/relation.h"
#include "../lib/vs3d.h"

enum { SIDE = 128, WORDS = SIDE * SIDE, X = 4, Y, SURFACES };	/* A, B, D, C as RED_* first */
static struct vs3d *g;
static unsigned short in[3][WORDS], screen[VS3D_WIDTH * VS3D_HEIGHT];
static int tex[SURFACES], passed, failed, ops;

static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	ok ? passed++ : failed++;
}

static int put(int dst, int src, unsigned code)
{
	struct vs3d_op o = { 0 };

	o.dst = vs3d_slot(g, tex[dst]);
	o.src = vs3d_slot(g, tex[src]);
	o.rop = code;
	o.w = o.h = SIDE;
	o.pattern[0] = 0x0f33550f;
	o.pattern[1] = 0xc3a50ff0;
	o.fg = 0x5aa5;
	o.bg = 0x93c6;
	ops++;
	return vs3d_op(g, &o);
}

/* P that the operations above have at a pixel */
static unsigned pattern(int i)
{
	int x = i % SIDE & 7, y = i / SIDE & 7;

	return (y < 4 ? 0x0f33550fu : 0xc3a50ff0u) >> (y % 4 * 8 + 7 - x) & 1 ? 0x5aa5 : 0x93c6;
}

/* Shows X and Y side by side, ends the frame and compares both with their laws. */
static int right(unsigned law_x, int with_y, unsigned law_y)
{
	int i, bad = 0;
	struct vs3d_op o = { VS3D_CURRENT, 0, 0xcc, 0, 0, 0, 0, 0, SIDE, SIDE };

	for (i = 0; i <= with_y; i++) {
		o.src = vs3d_slot(g, tex[X + i]);
		o.dx = i * SIDE;
		if (vs3d_op(g, &o))
			return 0;
	}
	if (vs3d_end(g) || vs3d_read(g, screen))
		return 0;
	for (i = 0; i < WORDS; i++) {
		const unsigned short *at = &screen[i / SIDE * VS3D_WIDTH + i % SIDE];
		unsigned p = pattern(i), a = in[RED_A][i], b = in[RED_B][i], d = in[RED_D][i];

		bad += at[0] != (rel_reference(law_x, p, a, b, d) & 0xffff);
		bad += with_y && at[SIDE] != (rel_reference(law_y, p, a, b, d) & 0xffff);
	}
	return !bad;
}

static int start(void) { return vs3d_begin(g) || put(X, RED_D, 0xcc) || put(Y, Y, 0); }

static int one(const struct rel_plan *p)
{
	unsigned i;
	int bad = start();

	for (i = 0; i < p->count; i++)
		bad |= put(X, p->step[i].source ? RED_B : RED_A, p->step[i].code);
	return !bad && right(p->target, 0, 0);
}

static int steps_of_two(const struct dual_step *s, unsigned n)
{
	static const int source[4] = { RED_A, RED_B, X, Y };
	int bad = 0;

	for (; n--; s++)
		bad |= put(X + s->dst, source[s->src], s->code);
	return bad;
}

static int sequence(const struct rrs_epoch *e)
{
	unsigned i;
	int ok = !start();

	for (i = 0; i < e->count; i++) {
		if (i)
			ok &= !vs3d_begin(g);
		ok &= !steps_of_two(e->phase[i].step, e->phase[i].count);
		ok &= right(e->phase[i].target & 0xffff, 1, e->phase[i].target >> 16);
	}
	return ok;
}

static int redundant(const struct red_plan *p, unsigned bank)
{
	unsigned i;
	int bad = start() || put(RED_C, RED_A, 0xcc) || put(RED_C, RED_B, bank);

	for (i = 0; i < p->count; i++)
		bad |= put(X, p->step[i].source, p->step[i].code);
	return !bad && right(p->target, 0, 0);
}

static int direct(const struct direct_plan *p)
{
	unsigned i;
	int bad = vs3d_begin(g) || put(RED_C, RED_A, 0xcc) || put(RED_C, RED_B, 0x66) || put(X, RED_D, p->init);

	for (i = 0; i < p->count; i++)
		bad |= put(X, p->step[i].source, p->step[i].code);
	return !bad && right(p->target, 0, 0);
}

/* The trace of evolve.h in v0.26: the bank is changed in place (26 blits there) or built again for
 * each other function (28). Here with the plans of this project. */
static int trace(int keep, int *blits)
{
	static const unsigned law[3] = { 0x9696, 0x6a6a, 0x5656 };
	static const unsigned char order[8] = { 0, 1, 2, 0, 2, 1, 0, 0 };
	static const int name[5] = { RED_A, RED_B, RED_D, RED_C, X };
	int i, k, holds = REL_UNKNOWN, ok = 1, last = -1;

	*blits = 0;
	for (i = 0; i < 8; i++) {
		struct our_plan p;

		ok &= !vs3d_begin(g);
		if (order[i] != last) {
			relation_compile(law[order[i]], keep ? holds : REL_UNKNOWN, 1, &p);
			for (k = 0; k < p.steps; k++)
				ok &= !put(name[p.step[k].dst], name[p.step[k].src], p.step[k].code);
			*blits += p.steps;
			holds = p.after;
		}
		last = order[i];
		ok &= right(law[last], 0, 0);
	}
	return ok;
}

int main(int argc, char **argv)
{
	unsigned seed = 9;
	int i, k, kept, built, ok;
	struct red_plan isa;
	char what[120];

	g = vs3d_open(vs3d_config_find(argc > 1 ? argv[1] : "ALL+clock"));
	if (!g)
		return 1;
	for (i = 0; i < 3; i++) {
		for (k = 0; k < WORDS; k++)
			in[i][k] = (seed = seed * 1103515245 + 12345) >> 12;
		tex[i] = vs3d_texture(g, in[i]);
	}
	for (; i < SURFACES; i++)
		tex[i] = vs3d_surface(g);
	result(one(&rel_fixed_plan) && one(&rel_library_plan) && one(&rel_composite_plan), "v0.9: one accumulator, three plans");
	result(!start() && !steps_of_two(dual_demo_plan.step, dual_demo_plan.count) &&
	       right(dual_demo_plan.target & 0xffff, 1, dual_demo_plan.target >> 16), "v0.10: two results in one plan");
	result(sequence(&rrs_demo), "v0.11: three states one after the other");
	result(sequence(&grpo_demo), "v0.12: the same with the order of the global optimizer");
	result(redundant(&red_demo, 0x66), "v0.13: bank A ^ B");
	result(direct(&direct_demo), "v0.17: first step fused with the copy");
	result(!isa_decode(ISA_TARGET, isa_bytes, &isa) && redundant(&isa, 0x66), "v0.23: codes 16, 61 and 66 only");
	result(redundant(&slot_and, 0x88) && redundant(&slot_or, 0xee), "v0.25: banks A & B and A | B");
	ok = trace(1, &kept) && trace(0, &built);
	sprintf(what, "v0.26: trace of the bank, %d blits kept and %d built again (there 26 and 28)", kept, built);
	result(ok && kept <= 26 && built <= 28 && kept <= built, what);
	vs3d_close(g);
	printf("     %d operations\nVS3D-RESULT pass=%d fail=%d\n", ops, passed, failed);
	return failed != 0;
}
