/* SPDX-License-Identifier: MIT
 * Host test: how close the scanout comes to a newly drawn picture.
 *	view level.v3d [N [steps]]
 * The game runs with 60 steps per second, one step for each retrace. Every Nth step is drawn; in
 * between, the driver's arithmetic moves the finished picture and the model of the card shows it.
 * The motion is only extrapolated from the last two drawn frames, as in demos/walk.c. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../demos/game.h"
#include "model.h"

typedef struct vs3d_vertex vertex;	/* the same members as struct potok_point */
static struct potok *potok;
static unsigned dw[VS3D_MAX_CMD_BYTES / 4];
static struct vs3d_cmdbuf cmd;
static unsigned char vram[VS3D_VRAM_BYTES];
static int textures, passed, failed, margin;

/* All textures look the same: a pattern that shows each displacement. */
static void *opened(const struct potok_options *o) { (void)o; return &cmd; }
static void closed(void *x) { (void)x; }
static int begin(void *x) { (void)x; return 0; }
static int form(void *x, const unsigned short *p) { (void)x, (void)p; return textures++; }
static void changed(void *x, int f) { (void)x, (void)f; }
static int ready(void *x, int f) { (void)x, (void)f; return 1; }
static int expect(void *x, const int *f, int n) { (void)x, (void)f, (void)n; return 0; }
static int links(void *x, const struct potok_link *l, int n)
{
	(void)x;
	for (; n--; l++)
		vs3d_emit(&cmd, (const vertex *)l->p, l->form < 0 ? 0 : VS3D_TEX_BASE);
	return cmd.overflow ? -1 : 0;
}
static const struct potok_executor model = { .name = "model", .open = opened, .close = closed, .form = form,
	.changed = changed, .ready = ready, .expect = expect, .begin = begin, .links = links, .commit = begin };
const struct potok_executor potok_virge = { .name = "none" }, potok_cpu = { .name = "none" };

static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	ok ? passed++ : failed++;
}

static double draw(struct world *w, const struct world_camera *cam, unsigned buffer)
{
	model_pitch = 640 + 4 * margin;
	vs3d_cmdbuf_init(&cmd, dw, sizeof(dw) / 4, 20);
	cmd.width += 2 * margin;
	cmd.left = margin;
	memset(vram + buffer, 0, 240 * model_pitch);
	if (world_tick(w, cam) || potok_begin(potok) || world_draw(w, NULL, 0) || potok_commit(potok))
		exit(1);
	model_run(vram, buffer, dw, cmd.n);
	return cmd.pixels;
}

/* Percent of the pixels on the monitor that are those of the wanted picture. */
static double same(const unsigned short *a, const unsigned short *b)
{
	int i, n = 0;

	for (i = 0; i < 320 * 480; i++)
		n += a[i] == b[i];
	return n / (320 * 4.8);
}

enum { HELD, PAN, ZOOM, KINDS };

int main(int argc, char **argv)
{
	static const char *names[KINDS] = { "not moved", "moved by the CRTC", "moved and enlarged by the Streams Processor" };
	static unsigned short shown[320 * 480], want[320 * 480];
	unsigned short *tex = (unsigned short *)(vram + VS3D_TEX_BASE);
	int every = argc > 2 ? atoi(argv[2]) : 2, steps = argc > 3 ? atoi(argv[3]) : 5400;
	struct world_config cfg = { .wait = 1, .margin = VS3D_MAX_MARGIN };
	struct world *w = argc > 1 && (potok = potok_open(&model, NULL)) ? world_open(potok, argv[1], &cfg) : NULL;
	double sum[KINDS] = { 0 }, pixels = 0, first = 0, pan_step = 0, zoom_step = 0;
	struct world_camera last;
	struct game game;
	int i, k, f, n = 0, drawn = 0;

	if (!w || every < 2)
		return 2;
	for (i = 0; i < 128 * 128; i++)
		tex[i] = 0x8000 | ((i % 128) / 8 << 5 | (i / 128) / 8) * 67 % 0x7fff;
	margin = VS3D_MAX_MARGIN;
	game_start(&game, w);
	last = game.cam;
	for (f = 0; f < steps && game.crystals; f++) {
		game_auto(&game, 1 / 60.);
		if (f % every == 0) {
			pixels += draw(w, &game.cam, VS3D_BUF0);
			drawn++;
			game_motion(w, &last, &game.cam, f ? every : 0, &pan_step, &zoom_step);
			last = game.cam;
			/* standing still changes nothing: the normal picture, twice each line */
			for (k = 0; k < KINDS; k++) {
				struct vs3d_wide mode = { margin, 0, k == ZOOM };
				struct vs3d_scan s;

				vs3d_scan(&mode, 0, 0, &s);
				model_scanout(vram, VS3D_BUF0, &mode, &s, shown);
				for (i = 0; i < 480; i++)
					memcpy(want + i * 320, vram + VS3D_BUF0 + i / 2 * model_pitch + 2 * margin, 640);
				first += same(shown, want);
			}
			continue;
		}
		draw(w, &game.cam, VS3D_BUF1);
		for (i = 0; i < 480; i++)
			memcpy(want + i * 320, vram + VS3D_BUF1 + i / 2 * model_pitch + 2 * margin, 640);
		for (k = 0; k < KINDS; k++) {
			struct vs3d_wide mode = { margin, 0, k == ZOOM };
			struct vs3d_scan s;
			int step = k == HELD ? 0 : f % every;

			vs3d_scan(&mode, step * (int)floor(256 * pan_step + .5), step * (int)floor(256 * zoom_step + .5), &s);
			model_scanout(vram, VS3D_BUF0, &mode, &s, shown);
			sum[k] += same(shown, want);
		}
		n++;
	}
	printf("one picture drawn for %d retraces, %d pictures shown in between\n", every, n);
	for (k = 0; k < KINDS; k++)
		printf("  %-44s %.1f%% of the pixels right\n", names[k], sum[k] / n);
	printf("  drawn pixels per frame with the margins: %.2f screens\n", pixels / drawn / (320 * 240));
	result(first / drawn / KINDS > 99.999, "a picture that does not move is shown exactly");
	result(sum[PAN] > sum[HELD] && sum[ZOOM] > sum[PAN], "each mechanism brings the picture closer");
	world_close(w);
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
