/* SPDX-License-Identifier: MIT
 * Potok on the host: the same transitions by both executors, the ViRGE through the model of the
 * card. The two share no drawing code, so an edge or a rounded colour may differ, not more. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/phd.h"

#ifdef __i386__		/* the guest, with the driver */
enum { ROUNDS = 6, DITHER = 1 };	/* the card adds up to one step; tests/plans.c compares exactly */
static const unsigned card_rejected;
#else
enum { ROUNDS = 60, DITHER = 0 };
#include "card.h"
#endif
enum { PIXELS = POTOK_WIDTH * POTOK_HEIGHT };
static unsigned short a[PIXELS], b[PIXELS];
static int passed, failed;
static unsigned seed = 1;

static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	ok ? passed++ : failed++;
}

static double any(double from, double to)
{
	seed = seed * 1103515245 + 12345;
	return from + (to - from) * (seed >> 16 & 0x7fff) / 32767;
}

/* Pixels where a colour differs by more than `steps` of 31. */
static int differ(int steps)
{
	int i, k, n = 0;

	for (i = 0; i < PIXELS; i++)
		for (k = 0; k < 15; k += 5)
			if (abs((a[i] >> k & 31) - (b[i] >> k & 31)) > steps) {
				n++;
				break;
			}
	return n;
}

static void cover(struct potok *p, int r, int g, int c)
{
	static const int corner[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	int i, k;

	for (i = 0; i < 2; i++) {
		struct potok_link *l = potok_link(p, POTOK_COLOR, -1);

		for (k = 0; k < 3; k++) {
			int q = corner[i][k];
			struct potok_point v = { q == 1 || q == 2 ? 320 : 0, q >= 2 ? 240 : 0, 0, 0, r, g, c };

			l->p[k] = v;
		}
	}
}

/* --- Every law */

static unsigned short texels[POTOK_SIDE * POTOK_SIDE];

static int laws(const struct potok_executor *how, int law, unsigned short *out)
{
	struct potok *p = potok_open(how, NULL);
	int form, i, k, bad;

	if (!p)
		return -1;
	form = potok_form(p, texels);
	seed = 7 + law;
	potok_begin(p);
	cover(p, 90, 120, 60);
	for (i = 0; i < 40; i++) {
		double x = any(0, 300), y = any(0, 220);
		struct potok_link *l = potok_link(p, law, form);

		l->cover = law == POTOK_MIX ? 96 : 255;
		for (k = 0; k < 3; k++) {
			l->p[k].x = x + any(-60, 60);
			l->p[k].y = y + any(-60, 60);
			/* big spots of colour in the form, so that half a texel does not matter */
			l->p[k].u = any(0, 127);
			l->p[k].v = any(0, 127);
			l->p[k].r = any(0, 255);
			l->p[k].g = any(0, 255);
			l->p[k].b = any(0, 255);
		}
	}
	bad = potok_commit(p) || potok_observe(p, out);
	potok_close(p);
	return bad;
}

static void test_laws(void)
{
	static const char *const name[] = { "colour", "form", "light", "holes", "mix" };
	char what[80];
	int law, i, n;

	for (i = 0; i < POTOK_SIDE * POTOK_SIDE; i++) {
		int spot = (i % POTOK_SIDE / 32 + i / POTOK_SIDE / 32 * 4) * 2731 + 99;

		texels[i] = (spot & 0x7fff) | (spot % 3 ? 0x8000 : 0);
	}
	for (law = 0; law <= POTOK_MIX; law++) {
		n = laws(&potok_virge, law, a) || laws(&potok_cpu, law, b) ? -1 : differ(2);
		sprintf(what, "law \"%s\": %d of %d pixels differ", name[law], n, PIXELS);
		result(n >= 0 && n < PIXELS / 100, what);
	}
}

/* --- The list of a game, written here, not taken from one */

static unsigned char page[2][256 * 256], light[32 * 256], palette[768], sprites[32], screen[320 * 200];
static const unsigned char *pages[PHD_PAGES];
static short record[400][90];
static unsigned item[400][2];
static int items;

static short *put(void)
{
	item[items][0] = (unsigned long)record[items];	/* the test is linked below 4 GiB */
	return record[items++];
}

static void points(short *r, int kind, int about, double x, double y, double size)
{
	static const double corner[4][2] = { { -1, -1 }, { 1, -0.8 }, { 0.9, 1 }, { -0.8, 0.9 } };
	int i, words = kind < 2 ? 5 : kind < 4 ? 9 : kind == 6 ? 3 : 2;

	r[0] = kind;
	r[1] = about;
	r[2] = 4;
	for (i = 0; i < 4; i++) {
		short *q = r + 3 + words * i;
		double u = 70 + 50 * corner[i][0], v = 130 + 50 * corner[i][1];

		q[0] = x + size * corner[i][0];
		q[1] = y + size * corner[i][1];
		if (words > 2)
			q[2] = 0x800 + 0x500 * i;
		if (kind < 2) {
			q[3] = u * 256;
			q[4] = v * 256;
		} else if (kind < 4) {
			float w = 0.001 * (1 + i), f[3] = { w, u * 256 * w, v * 256 * w };

			memcpy(q + 3, f, sizeof(f));
		}
	}
}

static void make_list(void)
{
	int i, k;

	items = 0;
	for (i = 0; i < 256 * 256; i++) {
		page[0][i] = (i >> 5 & 7) + (i >> 13) * 8 + 1;
		page[1][i] = i >> 12 & 1 ? 0 : (i >> 4 & 15) + 20;
	}
	for (i = 0; i < 768; i++)
		palette[i] = (i * 37 + i / 3) & 63;
	for (k = 0; k < 32; k++)
		for (i = 0; i < 256; i++)
			light[k * 256 + i] = i;
	pages[0] = page[0];
	pages[1] = page[1];
	*(unsigned short *)(sprites + 16) = 1;
	*(unsigned short *)(sprites + 18) = 16 << 8 | 32;
	*(unsigned short *)(sprites + 20) = 64 << 8;
	*(unsigned short *)(sprites + 22) = 48 << 8;
	for (i = 0; i < 9; i++)
		for (k = 0; k < 12; k++) {
			double x = any(20, 300), y = any(20, 180);
			short *r = put();

			if (i == 4) {
				short l[6] = { 4, x, y, x + 30 - 6 * k, y + 20, 9 + k };
				memcpy(r, l, sizeof(l));
			} else if (i == 8) {
				short s[7] = { 8, x, y, x + 40, y + 30, 1, 0x1000 };
				memcpy(r, s, sizeof(s));
			} else {
				points(r, i, i == 7 ? 24 : i > 4 ? 30 + k : k & 1, x, y, 12 + 3 * k);
			}
		}
}

static int list(const struct potok_executor *how, unsigned short *out, struct phd_stats *n)
{
	struct phd_scene s = { (const unsigned (*)[2])item, items, pages, sprites, light, palette, palette,
			       screen, 320, 200, 0, 0, -1, 0 };
	struct potok *p = potok_open(how, NULL);
	struct phd *d = phd_open();
	int bad;

	if (!p || !d)
		return -1;
	bad = potok_begin(p) || phd_draw(d, p, &s) || potok_commit(p) || potok_observe(p, out);
	phd_stats(d, n);
	phd_close(d);
	potok_close(p);
	return bad;
}

static void ppm(const char *name, const unsigned short *p)
{
	FILE *f = fopen(name, "wb");
	int i;

	if (!f)
		return;
	fprintf(f, "P6 320 240 255\n");
	for (i = 0; i < PIXELS; i++) {
		fputc((p[i] >> 10 & 31) << 3, f);
		fputc((p[i] >> 5 & 31) << 3, f);
		fputc((p[i] & 31) << 3, f);
	}
	fclose(f);
}

static void test_list(const char *save)
{
	struct phd_stats n, m;
	char what[120];
	int bad;

	make_list();
	bad = list(&potok_virge, a, &n) || list(&potok_cpu, b, &m) ? -1 : differ(2);
	sprintf(what, "list of a game: %u polygons, %u links, %d of %d pixels differ", n.polygons, n.triangles, bad, PIXELS);
	result(bad >= 0 && bad < PIXELS / 40 && n.polygons == 108 && !n.unknown, what);
	if (save) {
		char name[300];

		snprintf(name, sizeof(name), "%s-virge.ppm", save);
		ppm(name, a);
		snprintf(name, sizeof(name), "%s-cpu.ppm", save);
		ppm(name, b);
	}
	put()[0] = 77;
	bad = list(&potok_virge, a, &n);
	result(!bad && n.unknown == 1, "an unknown record is counted, not drawn");
}

/* --- Derived forms: every bit must be right, so the pictures of both executors are equal */

static unsigned short input[3][POTOK_SIDE * POTOK_SIDE];

static void quad(struct potok *p, int law, int form, int left, int top)
{
	static const int corner[2][3] = { { 0, 1, 2 }, { 0, 2, 3 } };
	int i, k;

	for (i = 0; i < 2; i++) {
		struct potok_link *l = potok_link(p, law, form);

		for (k = 0; k < 3; k++) {
			int q = corner[i][k], u = q == 1 || q == 2 ? POTOK_SIDE : 0, v = q >= 2 ? POTOK_SIDE : 0;
			struct potok_point at = { left + u, top + v, u, v, 255, 255, 255 };

			l->p[k] = at;
		}
	}
}

static int relations(const struct potok_executor *how, int round, unsigned short *out, struct potok_stats *n)
{
	struct potok *p = potok_open(how, NULL);
	int form[3], made[4], i, k, bad = 0;

	if (!p)
		return -1;
	seed = 100 + round;
	for (i = 0; i < 3; i++) {
		for (k = 0; k < POTOK_SIDE * POTOK_SIDE; k++)
			input[i][k] = (int)any(0, 65535.9);
		form[i] = potok_form(p, input[i]);
	}
	for (i = 0; i < 4; i++)
		made[i] = potok_derived(p);
	for (k = 0; k < 3 && !bad; k++) {
		if (k) {
			input[k][(int)any(0, 16383)] ^= 0x7fff;
			potok_changed(p, form[k]);
		}
		for (i = 0; i < 4; i++) {
			struct potok_relation r = { 0 };

			r.law = (int)any(0, 65535.9);
			r.a = form[0], r.b = form[1], r.d = form[2];
			if (i == 3)		/* a form derived from derived ones */
				r.a = made[0], r.d = made[1];
			if (i == 2 && k == 2)
				r.law = 0x3c3c, r.d = -1;
			r.pattern[0] = round, r.pattern[3] = 0x5a, r.pattern[6] = 0xf1;
			r.one = 0x7c1f + round * 99, r.zero = 0x83e0;
			bad |= potok_relate(p, made[i], &r) || potok_relate(p, made[i], &r);
		}
		bad |= potok_begin(p);
		cover(p, 80, 160, 240);
		quad(p, POTOK_FORM, made[0], 0, 0);
		quad(p, POTOK_FORM, made[1], 128, 0);
		quad(p, POTOK_FORM, made[2], 0, 112);
		quad(p, POTOK_FORM, made[3], 150, 100);	/* no light: that would round */
		bad |= potok_commit(p);
	}
	bad |= potok_observe(p, out);
	potok_stats(p, n);
	potok_close(p);
	return bad;
}

static void test_relations(void)
{
	struct potok_stats n, m;
	struct potok *p = potok_open(&potok_virge, NULL);
	struct potok_relation r = { 0x6a6a, -1, 0, 0 };
	char what[100];
	int i, worst = 0, d, form = potok_form(p, input[0]), made = potok_derived(p);

	result(potok_relate(p, form, &r) < 0 && potok_relate(p, made, &r) < 0, "a relation without a form that it needs");
	r.a = made;
	result(potok_relate(p, made, &r) < 0, "a form cannot follow from itself");
	potok_close(p);
	for (i = 0; i < ROUNDS && worst >= 0; i++) {
		d = relations(&potok_virge, i, a, &n) || relations(&potok_cpu, i, b, &m) ? -1 : differ(DITHER);
		worst = d < 0 ? -1 : d > worst ? d : worst;
	}
	sprintf(what, "%d x 12 random relations: %d pixels differ", i, worst);
	result(!worst, what);
	result(n.relations == 12 && n.kept_up == 12, "a relation without changes is not computed again");
}

/* --- options.same: what did not change is not done again */

static void test_same(void)
{
	struct potok_options o = { .same = 1 };
	struct potok *p = potok_open(&potok_virge, &o);
	struct potok_stats n;
	int form = potok_form(p, input[0]), i, bad = 0, right = 1;
	static unsigned short before[PIXELS];
#ifndef __i386__
	unsigned given = card_frames;
#endif

	/* step 0 and 1: the same; 2: the last link; 3: one less; 4, 5: the form; 6: again the same */
	for (i = 0; i < 7; i++) {
		if (i == 4 || i == 5) {
			input[0][5] ^= 0x7fff;
			potok_changed(p, form);
		}
		bad |= potok_begin(p);
		cover(p, 80, 160, 240);
		quad(p, POTOK_FORM, form, 0, 0);
		quad(p, POTOK_FORM, form, 128, 0);
		if (i < 3)
			quad(p, POTOK_FORM, form, i == 2 ? 64 : 0, 112);
		bad |= potok_commit(p) || potok_observe(p, i % 6 ? b : a);
		if (i == 5)
			memcpy(before, b, sizeof(b));
		if (i == 1 || i == 6)
			right &= !memcmp(a, i == 1 ? b : before, sizeof(a));
		if (i == 3)
			right &= b[230 * 320 + 100] != a[230 * 320 + 100];
	}
	potok_stats(p, &n);
	potok_close(p);
	result(!bad && right && n.steps == 7 && n.same == 2, "a transition without changes is not carried out");
#ifndef __i386__
	result(card_frames - given == 5, "the card got the other five");
#endif
}

/* --- A state that is kept, and is below later ones */

static int kept(const struct potok_executor *how, int light, int first, unsigned short *out)
{
	static unsigned short was[PIXELS];
	struct potok *p = potok_open(how, NULL);
	int k, i, bad, early = potok_keep(p), form = potok_form(p, texels);

	for (i = bad = 0; i < 4 && !bad; i++) {		/* 2 of them so that both buffers are used */
		k = i == 2 ? potok_keep(p) : -1;
		bad = potok_begin(p) || (i == 2 && k < 0);
		cover(p, 40 * i, 200 - 50 * i, 90);
		if (i == 1) {
			struct potok_link *l = potok_link(p, POTOK_FORM, form);
			struct potok_point v[3] = { { 20, 10, 0, 0 }, { 300, 40, 127, 0 }, { 100, 230, 0, 127 } };

			memcpy(l->p, v, sizeof(v));
		}
		bad |= potok_commit(p);
		if (i == 1)
			bad |= potok_observe(p, was);
	}
	bad |= potok_begin(p);
	if (!first)
		cover(p, 255, 255, 255);
	{
		struct potok_link *l = potok_link(p, POTOK_RECALL, 0);

		l->p[0].r = l->p[0].g = l->p[0].b = light;
	}
	bad |= potok_commit(p) || potok_observe(p, out);
	if (light == 255 && memcmp(was, out, sizeof(was)) && first)
		bad = 1;
	potok_forget(p, 0);
	bad |= potok_begin(p);
	potok_link(p, POTOK_RECALL, 0);
	bad |= !potok_commit(p) || potok_keep(p) != 0;
	potok_close(p);
	return bad || early >= 0;
}

static void test_kept(void)
{
	static const int light[4] = { 255, 255, 128, 40 };
	char what[100];
	int i, n;

	for (i = 0; i < 4; i++) {
		n = kept(&potok_virge, light[i], i != 1, a) || kept(&potok_cpu, light[i], i != 1, b) ? -1 : differ(1 + DITHER);
		sprintf(what, "a kept state with light %d%s: %d pixels differ", light[i], i == 1 ? ", not first" : "", n);
		result(n >= 0 && n < PIXELS / 200, what);
	}
}

/* --- Mistakes are told, not shown */

static void test_mistakes(void)
{
	const struct potok_executor *how[2] = { &potok_virge, &potok_cpu };
	int i;

	for (i = 0; i < 2; i++) {
		struct potok *p = potok_open(how[i], NULL);

		potok_begin(p);
		cover(p, 255, 0, 0);
		result(!potok_commit(p) && !potok_observe(p, a), how[i]->name);
		potok_begin(p);
		cover(p, 0, 255, 0);
		potok_link(p, POTOK_FORM, 3);
		result(potok_commit(p) && !potok_observe(p, b) && !memcmp(a, b, sizeof(a)),
		       "a link with an unknown form: the state stays");
		potok_begin(p);
		cover(p, 0, 0, 255);
		result(!potok_commit(p) && !potok_observe(p, b) && b[5000] == 31, "the next transition works");
		potok_close(p);
	}
	result(!card_rejected, "the driver accepts all commands");
	result(!potok_find("other") && potok_find("cpu") == &potok_cpu, "executors by name");
}

/* Compare a persistent derived form with independently rebuilt pixels. */
static int updates(const struct potok_executor *how)
{
	static const unsigned char rows[8] = { 0x81, 0x55, 0x01, 0x78, 0xaa, 0xf0, 0, 255 };
	struct potok *p = potok_open(how, NULL);
	struct potok_relation init = { 0xf0f0, -1, -1, -1 };
	int i, k, f, src, ref, bad = 1;
#ifdef __i386__
	static const int codes[] = { 0x6a, 0x6a, 0x5a, 0x66, 0xaa, 0xcc };
#else
	int codes[256];
	for (i = 0; i < 256; i++)
		codes[i] = i;
#endif
	if (!p)
		return -1;
	for (i = 0; i < POTOK_SIDE * POTOK_SIDE; i++) {
		input[0][i] = input[2][i] = i * 173 + 59;
		input[1][i] = i * 311 + 37;
	}
	init.a = potok_form(p, input[0]);
	src = potok_form(p, input[1]);
	ref = potok_form(p, input[2]);
	f = potok_derived(p);
	if (init.a < 0 || src < 0 || ref < 0 || f < 0 ||
	    !potok_update(p, f, src, 0x6a, rows, 0xffff, 0) || potok_relate(p, f, &init) ||
	    !potok_update(p, f, -1, 0xcc, rows, 0, 0) ||
	    !potok_update(p, f, f, 0xaa, rows, 0, 0) ||
	    !potok_update(p, src, f, 0xaa, rows, 0, 0) ||
	    !potok_update(p, f, src, 256, rows, 0, 0))
		goto done;
	for (k = 0; k < (int)(sizeof(codes) / sizeof(*codes)) + 4; k++) {
		int code = k < 3 ? 0x6a : k == 3 ? -1 : codes[k - 4];

		if (code < 0) {
			if (potok_relate(p, f, &init))
				goto done;
			memcpy(input[2], input[0], sizeof(input[0]));
		} else {
			if (potok_update(p, f, code == 0x5a ? -1 : src, code, rows, 0xf5c1, 0x1e75))
				goto done;
			for (i = 0; i < POTOK_SIDE * POTOK_SIDE; i++) {
				unsigned pat = rows[i / POTOK_SIDE % 8] & (128 >> (i % 8)) ? 0xf5c1 : 0x1e75;
				unsigned s = input[1][i], d = input[2][i], out = 0, bit;
				for (bit = 1; bit <= 32768; bit *= 2) {
					int index = (pat & bit ? 4 : 0) + (s & bit ? 2 : 0) + !!(d & bit);
					if (code & (1 << index))
						out |= bit;
				}
				input[2][i] = out;
			}
		}
		potok_changed(p, ref);
		if (potok_begin(p))
			goto done;
		cover(p, 0, 0, 0);
		quad(p, POTOK_FORM, f, 0, 0);
		quad(p, POTOK_FORM, ref, 128, 0);
		if (potok_commit(p) || potok_observe(p, a))
			goto done;
		for (i = 0; i < POTOK_SIDE; i++)
			if (memcmp(a + i * POTOK_WIDTH, a + i * POTOK_WIDTH + 128, 128 * sizeof(*a))) {
				fprintf(stderr, "update %x row %d differs\n", code, i);
				goto done;
			}
	}
	bad = 0;
done:
	potok_close(p);
	return bad;
}

int main(int argc, char **argv)
{
	test_laws();
	test_list(argc > 1 ? argv[1] : NULL);
	test_kept();
	test_relations();
	result(!updates(&potok_cpu), "CPU in-place updates");
	result(!updates(&potok_virge), "ViRGE in-place updates");
	test_same();
	test_mistakes();
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
