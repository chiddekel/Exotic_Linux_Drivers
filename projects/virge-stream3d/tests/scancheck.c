/* SPDX-License-Identifier: MIT
 * Compares what the monitor of the emulator showed during "vs3d-widetest DIRECTORY" with the
 * model of the scanout (tests/model.c).
 *	scancheck DIRECTORY_OF_THE_GUEST DIRECTORY_OF_THE_DUMPS */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "model.h"

static unsigned char vram[VS3D_VRAM_BYTES];
static unsigned short want[320 * 480], got[320 * 480];

/* A frame of the emulator: "width lines\n", then 32 bits for each pixel. */
static int rows;	/* the emulator leaves out the last line */
static int load(const char *dir, int tag, int number, int doubled, int moved)
{
	static unsigned row[2048];
	char path[512];
	int width, lines, x, y;
	FILE *f;

	snprintf(path, sizeof(path), "%s/%d-%d.raw", dir, tag, number);
	f = fopen(path, "rb");
	if (!f)
		return -1;
	if (fscanf(f, "%d %d", &width, &lines) != 2 || width < 320 || width > 2048 || lines < 479 || fgetc(f) != '\n') {
		fclose(f);
		return -1;
	}
	memset(got, 0, sizeof(got));
	for (y = 0; y < 480 && y < lines && fread(row, 4, width, f) == (size_t)width; y++)
		for (x = 0; x < 320; x++) {	/* the CRTC alone shows each pixel for two clocks */
			unsigned v = row[doubled || y >= moved ? x * (width / 320) : x];

			got[y * 320 + x] = (v >> 19 & 31) << 10 | (v >> 11 & 31) << 5 | (v >> 3 & 31);
		}
	rows = y;
	fclose(f);
	return 0;
}

/* 86Box 6.0 widens a 320x480 mode itself, but only the primary stream. So with the Streams
 * Processor the moved picture has one column for a pixel, and the fixed lines have two. */
static int differ(int top, int bottom, int left)
{
	int x, y, n = 0;

	for (y = top; y < bottom && y < rows; y++)
		for (x = left; x < 320; x++)
			n += (want[y * 320 + x] & 0x7fff) != got[y * 320 + x];
	return n;
}

int main(int argc, char **argv)
{
	int tag, margin, hud, zoom, loaded = -1, pass = 0, fail = 0;
	double pan, pan_step, less, less_step;
	char path[512];
	FILE *f;

	if (argc != 3)
		return 2;
	snprintf(path, sizeof(path), "%s/views.txt", argv[1]);
	f = fopen(path, "r");
	if (!f) {
		perror(path);
		return 2;
	}
	while (fscanf(f, "%d %d %d %d %lf %lf %lf %lf", &tag, &margin, &hud, &zoom, &pan, &pan_step, &less, &less_step) == 8) {
		struct vs3d_wide w = { margin, hud, zoom };
		int moving = pan_step || less_step, frames = moving ? 16 : 2, number, i, start, ok = 0;
		int off[16][VS3D_MAX_PACE + 2], wrong = 0, wrong_hud = 0;

		if (zoom != loaded) {
			FILE *v;

			snprintf(path, sizeof(path), "%s/vram%d.bin", argv[1], zoom);
			v = fopen(path, "rb");
			if (!v || fread(vram, 1, sizeof(vram), v) != sizeof(vram)) {
				perror(path);
				return 2;
			}
			fclose(v);
			loaded = zoom;
		}
		/* off[number][1 + step]: pixels that differ; step -1 is the frame before, not moved */
		for (number = 0; number < frames; number++) {
			int best = 1 << 30;

			if (load(argv[2], tag, number, !zoom, 480 - 2 * hud)) {
				printf("no picture %d-%d\n", tag, number);
				return 1;
			}
			for (i = -1; i <= VS3D_MAX_PACE; i++) {
				struct vs3d_scan s;

				vs3d_scan(&w, i < 0 ? 0 : floor(256 * pan + .5) + i * floor(256 * pan_step + .5),
					  i < 0 ? 0 : floor(256 * less + .5) + i * floor(256 * less_step + .5), &s);
				model_scanout(vram, VS3D_BUF0, &w, &s, want);
				off[number][1 + i] = differ(0, 480 - 2 * hud, s.x);
				if ((moving || i >= 0) && off[number][1 + i] < best)
					best = off[number][1 + i];
			}
			wrong += best;
			wrong_hud += differ(480 - 2 * hud, 480, 0);
		}
		/* One step for each retrace after some start, then the picture stands still. */
		for (start = 0; start < 8 && !ok; start++) {
			ok = 1;
			for (number = 0; number < frames && moving; number++) {
				i = number - start < -1 ? -1 : number - start > VS3D_MAX_PACE ? VS3D_MAX_PACE : number - start;
				ok &= !off[number][1 + i];
			}
		}
		ok = ok && !wrong && !wrong_hud;
		printf("%s %-7s pan %g%+gn, columns %g%+gn: %d frames, %d pixels differ, %d in the fixed lines\n",
		       ok ? "ok  " : "FAIL", zoom ? "streams" : "CRTC", pan, pan_step, 320 - less, -less_step, frames,
		       wrong, wrong_hud);
		ok ? pass++ : fail++;
	}
	fclose(f);
	printf("VS3D-RESULT pass=%d fail=%d\n", pass, fail);
	return fail != 0 || !pass;
}
