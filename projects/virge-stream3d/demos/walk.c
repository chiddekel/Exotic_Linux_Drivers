/* SPDX-License-Identifier: MIT
 * Walk through a streamed world and collect the crystals.
 *	vs3d-walk [options] level.v3d
 *	  --config NAME   data flow, see vs3d-bench --list (default ALL)
 *	  --pace N        with ALL+clock: a frame every N retraces (default 2, 30 per second)
 *	  --move crtc|zoom  30 frames per second and less: between two of them the card moves, or
 *	                  moves and enlarges, the finished picture at each retrace (needs ALL+clock)
 *	  --auto          play without a player, 1/20 s per frame, and check the result
 *	  --frames N      stop after N frames
 *	  --pages N       RAM cache, pages of 32 KiB (default 96)
 *	  --disk-ms N     pretend that the disk needs N ms more for each read
 *	  --trace FILE    one CSV line for each frame
 *	  --shot FILE     save the last picture (PPM)
 * Arrows or WASD: walk and turn; Q, E: step aside; Esc: end. */
#include <errno.h>
#include <fcntl.h>
#include <linux/input.h>
#include <math.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>
#include "game.h"

#define MAX_FRAMES 100000

static volatile sig_atomic_t quit;
static void on_signal(int sig) { (void)sig; quit = 1; }

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

/* --- Keyboard: the event devices know which keys are down; the terminal does not. */

static int kbd[32], kbds, tty_saved;
static struct termios tty;

static int kbd_open(void)
{
	int i;

	for (i = 0; i < 32; i++) {
		char path[32];
		unsigned char keys[KEY_MAX / 8 + 1] = { 0 };
		int fd;

		snprintf(path, sizeof(path), "/dev/input/event%d", i);
		fd = open(path, O_RDONLY | O_NONBLOCK);
		if (fd < 0)
			continue;
		if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof(keys)), keys) >= 0 &&
		    keys[KEY_UP / 8] >> KEY_UP % 8 & 1)
			kbd[kbds++] = fd;
		else
			close(fd);
	}
	if (!kbds) {
		fprintf(stderr, "vs3d-walk: no keyboard in /dev/input; try \"modprobe evdev\", or use --auto\n");
		return -1;
	}
	if (!tcgetattr(0, &tty)) {	/* do not show the keys on the console */
		struct termios t = tty;

		tty_saved = 1;
		t.c_lflag &= ~(ICANON | ECHO);
		tcsetattr(0, TCSANOW, &t);
	}
	return 0;
}

static void kbd_close(void)
{
	if (tty_saved)
		tcsetattr(0, TCSAFLUSH, &tty);	/* the shell must not read the keys */
	while (kbds)
		close(kbd[--kbds]);
}

static int down(int key)
{
	int i, ret = 0;

	for (i = 0; i < kbds; i++) {
		unsigned char keys[KEY_MAX / 8 + 1] = { 0 };

		if (ioctl(kbd[i], EVIOCGKEY(sizeof(keys)), keys) >= 0)
			ret |= keys[key / 8] >> key % 8 & 1;
	}
	return ret;
}

/* --- */

/* The crystals that are left, along the top of the screen. */
static int draw_hud(struct vs3d *g, int crystals)
{
	int i, k;

	for (i = 0; i < crystals && i < 38; i++) {
		double x = 8 + 8 * i;
		struct vs3d_vertex v[2][3] = {
			{ { x, 4, 0, 0, 160, 255, 240 }, { x + 3, 9, 0, 0, 40, 160, 150 }, { x - 3, 9, 0, 0, 90, 255, 230 } },
			{ { x, 14, 0, 0, 20, 90, 80 }, { x - 3, 9, 0, 0, 90, 255, 230 }, { x + 3, 9, 0, 0, 40, 160, 150 } },
		};

		for (k = 0; k < 2; k++)
			if (vs3d_triangle(g, v[k], -1))
				return -1;
	}
	return 0;
}

/* The same on lines that do not move with the picture. Drawn only when the number changes. */
#define HUD_LINES 16
static int draw_bar(struct vs3d *g, int crystals)
{
	static unsigned short px[HUD_LINES][VS3D_WIDTH];
	int i, x, y;

	for (y = 0; y < HUD_LINES; y++)
		for (x = 0; x < VS3D_WIDTH; x++)
			px[y][x] = 2 << 10 | 2 << 5 | 4;
	for (i = 0; i < crystals && i < 38; i++)
		for (y = 3; y <= 13; y++)
			for (x = -3; x <= 3; x++)
				if (5 * abs(x) + 3 * abs(y - 8) <= 15)
					px[y][8 + 8 * i + x] = x + y < 8 ? 24 << 10 | 31 << 5 | 30 : 8 << 10 | 20 << 5 | 19;
	return vs3d_hud(g, px[0]);
}

static int save_picture(struct vs3d *g, const char *path)
{
	static unsigned short px[VS3D_WIDTH * VS3D_HEIGHT];
	FILE *f;
	int i;

	if (vs3d_read(g, px))
		return -1;
	f = fopen(path, "wb");
	if (!f) {
		perror(path);
		return -1;
	}
	fprintf(f, "P6 %d %d 255\n", VS3D_WIDTH, VS3D_HEIGHT);
	for (i = 0; i < VS3D_WIDTH * VS3D_HEIGHT; i++) {
		fputc((px[i] >> 10 & 31) << 3, f);
		fputc((px[i] >> 5 & 31) << 3, f);
		fputc((px[i] & 31) << 3, f);
	}
	return fclose(f);
}

static int by_value(const void *a, const void *b)
{
	double d = *(const float *)a - *(const float *)b;

	return d < 0 ? -1 : d > 0;
}

int main(int argc, char **argv)
{
	static float ms[MAX_FRAMES];
	const char *config = NULL, *move = NULL, *level = NULL, *trace = NULL, *shot = NULL;
	struct vs3d_world_config cfg = { 0 };
	struct vs3d_world_stats st;
	struct vs3d_counters c;
	struct vs3d_world *w;
	struct vs3d *g;
	struct game game;
	struct sigaction sa = { .sa_handler = on_signal };
	int pace = 2, autoplay = 0, bar = -1, frames = MAX_FRAMES, i, bad = 0, n = 0, total;
	unsigned loads = 0, errors = 0, late = 0, plain = 0, slots = 0, pages = 0, uploads = 0, hits = 0, shown = 0, missed = 0;
	double t, last, start, pixels = 0, triangles = 0, wait_ms = 0;
	double tick_ms = 0, upload_ms = 0, submit_ms = 0, block_ms = 0;
	FILE *csv = NULL;

	for (i = 1; i < argc; i++) {
		const char *value = i + 1 < argc ? argv[i + 1] : NULL;

		if (!strcmp(argv[i], "--auto")) {
			autoplay = 1;
		} else if (argv[i][0] != '-' && !level) {
			level = argv[i];
		} else if (!value) {
			level = NULL;
			break;
		} else {
			if (!strcmp(argv[i], "--config"))
				config = value;
			else if (!strcmp(argv[i], "--move"))
				move = value;
			else if (!strcmp(argv[i], "--pace"))
				pace = atoi(value);
			else if (!strcmp(argv[i], "--frames"))
				frames = atoi(value);
			else if (!strcmp(argv[i], "--pages"))
				cfg.pages = atoi(value);
			else if (!strcmp(argv[i], "--disk-ms"))
				cfg.disk_ms = atoi(value);
			else if (!strcmp(argv[i], "--trace"))
				trace = value;
			else if (!strcmp(argv[i], "--shot"))
				shot = value;
			else {
				level = NULL;
				break;
			}
			i++;
		}
	}
	if (!config)
		config = move ? "ALL+clock" : "ALL";
	if (!level || !vs3d_config_find(config) || (move && !vs3d_config_find(config)->clock) ||
	    (move && strcmp(move, "crtc") && strcmp(move, "zoom")) || frames < 1 || frames > MAX_FRAMES || cfg.disk_ms < 0 ||
	    pace < 1 || pace > VS3D_MAX_PACE) {
		fprintf(stderr, "usage: vs3d-walk [--config NAME] [--pace N] [--move crtc|zoom] [--auto] [--frames N] [--pages N] "
			"[--disk-ms N] [--trace FILE] [--shot FILE] level.v3d\n");
		return 2;
	}
	sigaction(SIGINT, &sa, NULL);
	sigaction(SIGTERM, &sa, NULL);
	if (!autoplay && kbd_open())
		return 1;
	g = vs3d_open(vs3d_config_find(config));
	if (!g) {
		kbd_close();
		return 1;
	}
	if (move) {
		cfg.margin = VS3D_MAX_MARGIN;
		if (vs3d_wide(g, cfg.margin, HUD_LINES, !strcmp(move, "zoom"))) {
			vs3d_close(g);
			kbd_close();
			return 1;
		}
	}
	w = vs3d_world_open(g, level, &cfg);
	if (w && trace && !(csv = fopen(trace, "w")))
		perror(trace);
	bad = !w || (trace && !csv);
	if (!bad)
		game_start(&game, w);
	total = bad ? 0 : game.crystals;
	if (csv)
		fprintf(csv, "frame,ms,sectors,quads,triangles,overdraw,uploads,cache_hits,plain,"
			"texture_slots,ram_pages,loads,shown,missed\n");
	vs3d_vsync(g, vs3d_config_find(config)->frames == 1);
	vs3d_pace(g, pace);
	vs3d_counters(g, &c);
	start = last = now();
	while (!bad && !quit && n < frames && game.crystals) {
		struct vs3d_camera before = game.cam;
		double dt = autoplay ? pace / 60. : n ? ms[n - 1] / 1000 : 0;

		if (autoplay) {
			game_auto(&game, move ? dt : 0.05);
		} else {
			if (down(KEY_ESC))
				break;
			game_step(&game, n ? ms[n - 1] / 1000 : 0,
				  (down(KEY_UP) | down(KEY_W)) - (down(KEY_DOWN) | down(KEY_S)),
				  down(KEY_E) - down(KEY_Q),
				  (down(KEY_RIGHT) | down(KEY_D)) - (down(KEY_LEFT) | down(KEY_A)));
		}
		t = now();
		bad = vs3d_stream_tick(w, &game.cam);
		tick_ms += 1000 * (now() - t);
		if (move && !bad) {
			double pan, zoom;

			game_motion(w, &before, &game.cam, dt * 60, &pan, &zoom);
			bad = vs3d_motion(g, 0, pan, 0, zoom) || (bar != game.crystals && draw_bar(g, game.crystals));
			bar = game.crystals;
		}
		bad = bad || vs3d_begin(g) ||
		      vs3d_draw_visible(w, game.left, game.crystals) || (!move && draw_hud(g, game.crystals)) ||
		      vs3d_end(g);
		t = now();
		ms[n] = 1000 * (t - last);
		last = t;
		vs3d_world_stats(w, &st);
		vs3d_counters(g, &c);
		if (csv)
			fprintf(csv, "%d,%.2f,%u,%u,%u,%.2f,%u,%u,%u,%u,%u,%u,%u,%u\n", n, ms[n], st.sectors, st.quads,
				c.triangles, c.pixels / (VS3D_WIDTH * VS3D_HEIGHT), c.uploads, c.cache_hits,
				st.plain, c.slots, st.pages, st.loads, c.shown, c.late);
		n++;
		loads += st.loads;
		errors += st.errors;
		plain += st.plain;
		late += st.plain > 0;
		slots = c.slots > slots ? c.slots : slots;
		pages = st.pages > pages ? st.pages : pages;
		uploads += c.uploads;
		hits += c.cache_hits;
		pixels += c.pixels;
		triangles += c.triangles;
		wait_ms += c.gap_ns / 1e6;
		upload_ms += c.upload_ns / 1e6;
		submit_ms += c.submit_ns / 1e6;
		block_ms += c.wait_ns / 1e6;
		shown += c.shown;
		missed += c.late;
	}
	if (!bad)
		bad = vs3d_finish(g);
	if (!bad && shot && n)
		bad = save_picture(g, shot) != 0;
	if (csv && fclose(csv)) {
		perror(trace);
		bad = 1;
	}
	if (w)
		vs3d_world_close(w);
	vs3d_close(g);
	kbd_close();
	if (n) {
		qsort(ms, n, sizeof(ms[0]), by_value);
		printf("%d of %d crystals in %.1f s\n", total - game.crystals, total, game.time);
		printf("%d frames in %.1f s: %.1f per second, median %.1f ms, 95%% below %.1f ms\n", n,
		       last - start, n / (last - start), ms[n / 2], ms[n * 95 / 100]);
		printf("per frame: %.0f triangles, overdraw %.2f, %.1f KiB of textures sent; %.0f%% found on the card\n",
		       triangles / n, pixels / n / (VS3D_WIDTH * VS3D_HEIGHT), 32. * uploads / n,
		       uploads + hits ? 100. * hits / (uploads + hits) : 0);
		printf("CPU per frame: %.1f ms streaming, %.1f geometry, %.1f uploads, %.1f submit, %.1f waiting\n",
		       tick_ms / n, (1000 * (last - start) - tick_ms - upload_ms - submit_ms - block_ms) / n,
		       upload_ms / n, submit_ms / n, block_ms / n);
		if (shown)
			printf("on the screen: %.2f%% of %u frames at the planned retrace (every %d), %u late\n",
			       100. * (shown - missed) / shown, shown, pace, missed);
		printf("most memory: %u KiB of video memory for textures, %u KiB for the RAM cache\n",
		       slots * 32, pages * 32);
		printf("%u assets read, %u unreadable; %u frames with %u sides in plain colour; card idle %.0f ms\n",
		       loads, errors, late, plain, wait_ms);
	}
	if (autoplay)
		printf("VS3D-RESULT pass=%d fail=%d\n", !bad && n, bad || !n || errors ||
		       (frames == MAX_FRAMES && game.crystals));
	return bad ? 1 : 0;
}
