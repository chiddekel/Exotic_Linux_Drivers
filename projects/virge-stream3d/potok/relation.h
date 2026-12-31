/* SPDX-License-Identifier: GPL-2.0-only
 * Finds the shortest way to compute any bitwise law of four inputs with operations of three, such as
 * the raster codes of a 2D engine. From the plan compilers of the Potok prototypes v0.9 to v0.27
 * and research/182; one kind of plan replaces theirs.
 *
 * Law: bit (P << 3 | A << 2 | B << 1 | D) of `law` is the result for these four input bits.
 * Code: bit (P << 2 | source << 1 | destination) of `code`, as the hardware has it.
 *
 * A plan writes the result X and may use a bank C, which holds some function of A and B: bit
 * (A << 1 | B) of its number 0 to 15, or REL_UNKNOWN. A, B and D are never written. */
#ifndef POTOK_RELATION_H
#define POTOK_RELATION_H

enum { REL_A, REL_B, REL_D, REL_C, REL_X };
#define REL_UNKNOWN 16
#define REL_MAX_STEPS 7

struct relation_step {
	unsigned char code, src, dst;	/* dst: REL_C or REL_X */
};

struct relation_plan {
	unsigned law;
	int before, after;		/* function in the bank */
	int steps;
	struct relation_step step[REL_MAX_STEPS];
};

/* 0 to 2 steps that change the bank. Returns their number. */
int relation_bank(int from, int to, struct relation_step step[2]);
/* May need 0.2 s on a Pentium for the worst laws: keep the plan. The fewest steps, with a bank that holds `before`. bank 0: only without it; 7936 laws are not
 * possible then and get 0 steps. */
void relation_compile(unsigned law, int before, int bank, struct relation_plan *p);
/* 0 if the plan computes its law whatever X and an unknown bank held. Shares nothing with the search. */
int relation_verify(const struct relation_plan *p);
#endif
