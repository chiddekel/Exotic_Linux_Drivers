/* SPDX-License-Identifier: GPL-2.0-only
 * Shows or checks plans of potok/relation.c.
 *	relcompile LAW [BANK]	the plan for a law, for example 0x6a6a
 *	relcompile --check	all 65536 laws, against the results of research/182 and v0.27 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../potok/relation.h"

struct hub_path { unsigned char count, source, code; };
#include "../prototypes/potok-v0.27/hub_table.h"

enum { WORKERS = 4 };
static int failed;
static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	failed += !ok;
}

/* The question of research/182 is another one: X begins as D, and C is A ^ B for nothing. Its
 * histogram, 256 codes, comes from an independent search over all 65536 states. */
static unsigned char depth[65536];
static void old_search(void)
{
	static const unsigned src[4] = { 0xf0f0, 0xcccc, 0x3c3c, 0xaaaa };
	static unsigned queue[65536];
	unsigned head = 0, tail = 1, c, k, v, w, lo[16], hi[16], i;

	memset(depth, 255, sizeof(depth));
	depth[queue[0] = 0xaaaa] = 0;
	while (head < tail) {
		v = queue[head++];
		for (k = 0; k < 4; k++) {
			for (c = 0; c < 16; c++) {
				unsigned s = src[k];

				w = (c & 1 ? ~s & ~v : 0) | (c & 2 ? ~s & v : 0) | (c & 4 ? s & ~v : 0) | (c & 8 ? s & v : 0);
				lo[c] = w & 0xff, hi[c] = w & 0xff00;
			}
			for (i = 0; i < 256; i++)
				if (depth[w = lo[i & 15] | hi[i >> 4]] == 255) {
					depth[w] = depth[v] + 1;
					queue[tail++] = w;
				}
		}
	}
}

struct sum {
	unsigned total[3], max[3];
	unsigned bad, none, longer, plain, shorter;
};

static void check_laws(unsigned from, struct sum *s)
{
	static const int bank[3] = { REL_UNKNOWN, REL_UNKNOWN, 6 };
	unsigned law, i;

	for (law = from; law < 65536; law += WORKERS) {
		struct relation_plan p[3];

		for (i = 0; i < 3; i++) {
			relation_compile(law, bank[i], i == 1 ? 2 : i > 0, &p[i]);
			s->bad += (i || p[i].steps) && relation_verify(&p[i]);
			s->total[i] += p[i].steps;
			s->max[i] = p[i].steps > (int)s->max[i] ? (unsigned)p[i].steps : s->max[i];
		}
		s->none += !p[0].steps;
		/* A copy of D and the old plan are one of our plans. */
		s->longer += p[2].steps > depth[law] + 1;
		s->shorter += p[2].steps < depth[law] + 1;
		s->plain += p[1].steps == p[0].steps;
	}
}

static void check(void)
{
	static const unsigned hist_182[5] = { 1, 735, 19872, 36096, 8832 };
	unsigned law, hist[5] = { 0 }, i, k;
	struct sum *part = mmap(NULL, WORKERS * sizeof(*part), PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0), s;
	int bad, f, t, status, died = 0;
	char what[160];

	memset(&s, 0, sizeof(s));
	old_search();
	for (law = 0; law < 65536; law++)
		hist[depth[law] < 5 ? depth[law] : 4]++;
	result(!memcmp(hist, hist_182, sizeof(hist)), "search over all states: histogram of research/182");
	fflush(stdout);
	for (i = 0; i < WORKERS; i++)
		if (!fork()) {
			check_laws(i, &part[i]);
			_exit(0);
		}
	while (wait(&status) > 0)
		died |= status;
	for (i = 0; i < WORKERS; i++) {
		for (k = 0; k < 3; k++) {
			s.total[k] += part[i].total[k];
			s.max[k] = part[i].max[k] > s.max[k] ? part[i].max[k] : s.max[k];
		}
		s.bad += part[i].bad, s.none += part[i].none, s.longer += part[i].longer;
		s.plain += part[i].plain, s.shorter += part[i].shorter;
	}
	sprintf(what, "%u of 3 x 65536 plans compute another law", s.bad);
	result(!s.bad && !died, what);
	sprintf(what, "with A ^ B in the bank: %u plans longer than those of research/182 and a copy, %u shorter", s.longer, s.shorter);
	result(!s.longer, what);
	result(s.none == 65536 - 57600, "without a bank 57600 laws are possible, as in research/182");
	printf("     steps on average (at most): no bank %.3f (%u), empty bank %.3f (%u), A ^ B in it %.3f (%u)\n",
	       s.total[0] / 57600., s.max[0], s.total[1] / 65536., s.max[1], s.total[2] / 65536., s.max[2]);
	printf("     an empty bank does not help %u laws\n", s.plain);
	for (bad = f = 0; f < 17; f++)
		for (t = 0; t < 16; t++) {
			struct relation_step s[2];
			const struct hub_path *h = &hub_paths[f][t];
			int n = relation_bank(f, t, s);

			bad += n != h->count || (n == 1 && (s[0].code != h->code || s[0].src != h->source)) ||
			       (n == 2 && (s[1].code != h->code || s[0].src != h->source || s[0].code != 0xcc));
		}
	result(!bad, "17 x 16 changes of the bank: the table of v0.27");
	printf("VS3D-RESULT pass=%d fail=%d\n", 5 - failed, failed);
}

int main(int argc, char **argv)
{
	static const char *const name = "ABDCX";
	struct relation_plan p;
	int i;

	if (argc == 2 && !strcmp(argv[1], "--check")) {
		check();
		return failed != 0;
	}
	if (argc < 2) {
		fprintf(stderr, "usage: relcompile LAW [BANK] | --check\n");
		return 2;
	}
	relation_compile(strtoul(argv[1], NULL, 0) & 0xffff, argc > 2 ? atoi(argv[2]) & 15 : REL_UNKNOWN, 1, &p);
	for (i = 0; i < p.steps; i++)
		printf("%c = %02x(P, %c, %c)\n", name[p.step[i].dst], p.step[i].code, name[p.step[i].src], name[p.step[i].dst]);
	return relation_verify(&p) != 0;
}
