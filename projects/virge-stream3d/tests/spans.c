/* SPDX-License-Identifier: MIT
 * Polygons of potok/spans.c: never outside of the picture or of the form (both end at pages that can't be
 * touched), every pixel well inside is drawn and shows the right place of the form. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include "../potok/spans.h"

enum { W = 320, H = 200, PAGE = 4096, SIDE = 64, FORM = SIDE * 256, PICTURE = 16 * PAGE };

/* `size` bytes, a multiple of a page, between pages without access */
static unsigned char *guarded(int size)
{
	unsigned char *p = mmap(NULL, size + 2 * PAGE, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);

	if (p == MAP_FAILED || mprotect(p + PAGE, size, PROT_READ | PROT_WRITE)) {
		perror("memory");
		exit(1);
	}
	return p + PAGE;
}

static int any(int from, int to) { return from + rand() % (to - from + 1); }

int main(int argc, char **argv)
{
	unsigned char *form = guarded(FORM), *picture = guarded(PICTURE);
	int runs = argc > 1 ? atoi(argv[1]) : 3000, t, i, k, x, y, wrong = 0, moved = 0, missing = 0, strange = 0;
	long pixels = 0;

	/* 255 behind the used columns: no polygon may show it */
	for (i = 0; i < FORM; i++)
		form[i] = (i & 255) >= SIDE ? 255 : 1 + ((i & 255) >> 3) + ((i >> 11) << 3);
	for (t = 0; t < runs; t++) {
		int holes = t & 1, size = SIDE * 65536 - 1, at[4][2], u[4] = { 0, size, size, 0 }, v[4] = { 0, 0, size, size };
		int w = any(1, t % 8 < 2 ? 300 : 40), h = any(1, t % 8 < 2 ? 200 : 40), cx = any(-60, W + 60), cy = any(-60, H + 60);
		int sx = any(-w, w), sy = any(-h, h);
		struct spans_state s = { picture + (t & 2 ? PICTURE - W * H : 0), W, H };
		int around[4][2] = { { 0, 0 }, { w, sy }, { w + sx, sy + h }, { sx, h } };	/* a parallelogram */
		double det;

		if (w * h - sx * sy <= 0)
			continue;
		if (t % 7 == 0)		/* a line, or a point */
			around[1][0] = around[1][1] = 0;
		for (k = 0; k < 4; k++) {	/* the inside is on the right, seen along the corners with y upwards */
			at[k][0] = cx + around[3 - k][0];
			at[k][1] = cy + around[3 - k][1];
		}
		memset(picture, 0, PICTURE);
		spans_polygon(&s, (const int (*)[2])at, 4, u, v, form, holes);
		det = w * h - sx * sy;
		for (y = 0; y < H; y++)
			for (x = 0; x < W; x++) {
				double px = x + 0.5 - cx, py = y + 0.5 - cy, a = (px * h - py * sx) / det, b = (py * w - px * sy) / det;
				double out = 2.5 * hypot(w, sy) / det, side = 2.5 * hypot(sx, h) / det;	/* 2.5 pixels */
				int c = s.to[y * W + x], cu = (c - 1) & 7, cv = (c - 1) >> 3;

				pixels += c != 0;
				if (c == 255) {
					strange++;
				} else if (c && (a < -side || a > 1 + side || b < -out || b > 1 + out) && t % 7) {
					wrong++;
				} else if (!c && a > side && a < 1 - side && b > out && b < 1 - out && t % 7) {
					missing++;
				} else if (c && t % 7) {	/* corner 0 is the last one of around[] */
					double fu = (1 - b) * 0 + a * SIDE, fv = (1 - b) * SIDE;

					if (fabs(fu - (cu * 8 + 4)) > 5 + side * SIDE || fabs(fv - (cv * 8 + 4)) > 5 + out * SIDE)
						moved++;
				}
			}
	}
	printf("%d polygons, %ld pixels: %d outside, %d missing, %d of another place, %d behind the form\n",
	       runs, pixels, wrong, missing, moved, strange);
	return wrong || missing || moved || strange || !pixels;
}
