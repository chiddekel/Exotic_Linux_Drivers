/* SPDX-License-Identifier: MIT
 * Guest test of potok/picture.c with fb=1: finished pictures, also after closing and opening again.
 * Two buffers and a retrace after each picture: 60 pictures per second at most. */
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../potok/picture.h"

enum { PICTURES = 120 };
static unsigned char pixels[480][640];
static int passed, failed;

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static void line(void *of, unsigned y, unsigned char *to) { (void)of; memcpy(to, pixels[y], 640); }

static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	ok ? passed++ : failed++;
}

/* Two different pictures; the video memory must hold them in its two buffers, black around them. */
static int width;
static void part(void *of, unsigned y, unsigned char *to)
{
	int x;

	for (x = 0; x < width; x++)
		to[x] = x * 7 + y * 3 + *(int *)of * 101 + 1;
}

/* The memory of the card itself; /dev/fb0 is a copy in RAM. */
static const unsigned char *card(void)
{
	char path[300], id[16];
	void *m = MAP_FAILED;
	unsigned i;
	glob_t g;

	if (glob("/sys/bus/pci/devices/*", 0, NULL, &g))
		return NULL;
	for (i = 0; i < g.gl_pathc && m == MAP_FAILED; i++) {
		FILE *f;

		snprintf(path, sizeof(path), "%s/vendor", g.gl_pathv[i]);
		f = fopen(path, "r");
		if (f && fgets(id, sizeof(id), f) && !strncmp(id, "0x5333", 6)) {
			snprintf(path, sizeof(path), "%s/resource0", g.gl_pathv[i]);
			m = mmap(NULL, 0x200000, PROT_READ, MAP_SHARED, open(path, O_RDWR), 0);
		}
		if (f)
			fclose(f);
	}
	globfree(&g);
	return m == MAP_FAILED ? NULL : m;
}

static void check(int w, int h, int mode_w, int mode_h)
{
	static const unsigned char *vram;
	int n, x, y, wrong = 0;
	struct potok_picture *p = potok_picture_open(w, h);
	unsigned char *copy = malloc(2 * mode_w * mode_h), want[640];
	char what[100];

	width = w;
	if (!vram)
		vram = card();
	if (!p || !vram || !copy) {
		result(0, "a picture, and the memory of the card");
		return;
	}
	for (n = 1; n >= 0; n--)	/* the second buffer comes first */
		wrong |= potok_picture_commit(p, part, &n) != 0;
	usleep(100000);
	memcpy(copy, vram, 2 * mode_w * mode_h);
	potok_picture_close(p);
	for (n = 0; n < 2; n++)
		for (y = 0; y < mode_h; y++) {
			int in = y - (mode_h - h) / 2, left = (mode_w - w) / 2;

			memset(want, 0, sizeof(want));
			if (in >= 0 && in < h)
				part(&n, in, want + left);
			for (x = 0; x < mode_w; x++)
				wrong += copy[(n * mode_h + y) * mode_w + x] != want[x];
		}
	free(copy);
	sprintf(what, "%dx%d on a screen of %dx%d: %d bytes wrong", w, h, mode_w, mode_h, wrong);
	result(!wrong, what);
}

int main(void)
{
	static unsigned char rgb[256][3];
	char what[100];
	int round, i, bad = 0;

	for (i = 0; i < 256; i++)
		rgb[i][0] = i >> 2, rgb[i][1] = 63 - (i >> 2), rgb[i][2] = i & 63;
	for (i = 0; i < 480 * 640; i++)
		pixels[0][i] = i % 640 + i / 640;
	result(!potok_picture_open(648, 480) && !potok_picture_open(642, 480), "impossible sizes are refused");
	check(640, 480, 640, 480);
	check(640, 400, 640, 480);
	check(320, 200, 320, 240);
	for (round = 0; round < 3; round++) {
		struct potok_picture *p = potok_picture_open(640, 480);
		double t = now(), rate, spent = 0;

		for (i = 0; p && i < PICTURES && !bad; i++) {
			double s = now();

			potok_picture_colours(p, (const unsigned char (*)[3])rgb);
			bad = potok_picture_commit(p, line, NULL);
			spent += now() - s;
		}
		rate = PICTURES / (now() - t);
		if (p)
			potok_picture_close(p);
		sprintf(what, "opened %d times: %.1f pictures/s, %.1f ms each", round + 1, rate, spent * 1e3 / PICTURES);
		result(p && !bad && rate > 25, what);
	}
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
