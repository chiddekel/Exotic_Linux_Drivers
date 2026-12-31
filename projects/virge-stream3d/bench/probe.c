/* SPDX-License-Identifier: MIT
 * vs3d-probe: basic speeds of a card and its bus. Run this first on real hardware. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <time.h>
#include "../demos/scene.h"
#include "../lib/vs3d.h"
#include "../driver/vs3d_regs.h"

static struct vs3d *g;
static int fd;

static double now_us(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e6 + t.tv_nsec / 1e3;
}

static void die(const char *what)
{
	perror(what);
	vs3d_close(g);
	exit(1);
}

/* Drawing time of the last frame of the library. */
static double last_us(void)
{
	struct vs3d_wait w = { 0 };

	w.fence = vs3d_fence(g);
	w.timeout_ms = 5000;
	if (ioctl(fd, VS3D_WAIT, &w))
		die("WAIT");
	return (w.t_done - w.t_start) / 1e3;
}

/* Submits one frame and waits for it. */
static struct vs3d_wait play(const unsigned *dw, unsigned dwords, unsigned flags)
{
	struct vs3d_submit s = { 0 };
	struct vs3d_wait w = { 0 };

	s.cmds = (unsigned long)dw;
	s.bytes = dwords * 4;
	s.flags = flags;
	s.timeout_ms = 5000;
	if (ioctl(fd, VS3D_SUBMIT, &s))
		die("SUBMIT");
	w.fence = s.fence;
	w.timeout_ms = 5000;
	if (ioctl(fd, VS3D_WAIT, &w))
		die("WAIT");
	return w;
}

static double drawing_us(const unsigned *dw, unsigned dwords, unsigned flags)
{
	struct vs3d_wait w = play(dw, dwords, flags);

	return (w.t_done - w.t_start) / 1e3;
}

static unsigned rectangles(struct vs3d_cmdbuf *c, unsigned *dw, int n, double size, unsigned tex)
{
	int i;

	vs3d_cmdbuf_init(c, dw, VS3D_MAX_CMD_BYTES / 4, vs3d_uv_shift(g));
	for (i = 0; i < n; i++) {
		struct vs3d_vertex v[3] = { { 0, 0, 0, 0, 80, 80, 80 },
					    { size, 0, size, 0, 80, 80, 80 },
					    { 0, size, 0, size, 80, 80, 80 } };

		vs3d_emit(c, v, tex);
	}
	return c->n;
}

/* Repeated register values left out: same 1000 triangles, with and without. */
static void delta(unsigned *dw, struct vs3d_cmdbuf *c)
{
	struct vs3d_stats st;
	double us[2];
	int k;

	rectangles(c, dw, 1000, 2, VS3D_TEX_BASE);
	for (k = 0; k < 2; k++) {
		ioctl(fd, VS3D_GET_STATS, &st);
		us[k] = drawing_us(dw, c->n, k ? VS3D_SUBMIT_DELTA : 0);
	}
	if (ioctl(fd, VS3D_GET_STATS, &st))
		die("GET_STATS");
	printf("register delta: %u of %u dwords left out, %.1f us instead of %.1f us for each of 1000 equal triangles\n",
	       st.reg_skipped, c->n, us[1] / 1000, us[0] / 1000);
}

/* What a screen full of pixels costs with margins, and while the Streams Processor reads the
 * screen: it takes memory bandwidth that the engine then lacks. */
static void views(void)
{
	static const struct { const char *name; int margin, zoom; } mode[] = {
		{ "normal mode", 0, 0 }, { "CRTC, margins", VS3D_MAX_MARGIN, 0 },
		{ "Streams Processor, margins", VS3D_MAX_MARGIN, 1 },
	};
	int k, i, y;

	for (k = 0; k < 3; k++) {
		int left = -mode[k].margin, right = VS3D_WIDTH + mode[k].margin;
		double us;

		if (vs3d_wide(g, mode[k].margin, 0, mode[k].zoom) || vs3d_begin(g))
			die("WIDE_MODE");
		for (i = 0; i < 10; i++)
			for (y = 0; y < 2; y++) {
				struct vs3d_vertex v[3] = { { left, 0, 0, 0, 80, 80, 80 },
							    { right, VS3D_HEIGHT, 128, 128, 80, 80, 80 },
							    { y ? right : left, y ? 0 : VS3D_HEIGHT, y ? 128 : 0,
							      y ? 0 : 128, 80, 80, 80 } };

				if (vs3d_triangle(g, v, -1))
					die("triangle");
			}
		if (vs3d_end(g) || vs3d_finish(g))
			die("frame");
		us = last_us();
		printf("ten full pictures, %s: %.0f us, %.1f Mpixel/s\n", mode[k].name, us,
		       10.0 * (right - left) * VS3D_HEIGHT / us);
	}
}

int main(void)
{
	static unsigned dw[VS3D_MAX_CMD_BYTES / 4], state[VS3D_MAX_CMD_BYTES / 4];
	static unsigned short pixels[VS3D_TEX_BYTES / 2];
	struct vs3d_upload u = { 0 };
	struct vs3d_cmdbuf c;
	double t, us[2], area = 200 * 200 / 2.0;
	unsigned n = 0, i;
	int k;

	g = vs3d_open(vs3d_config_find("BASE"));
	if (!g)
		return 1;
	fd = vs3d_fd(g);
	u.data = (unsigned long)pixels;

	/* Register packets without triangles: transport only. */
	while (n + 33 <= VS3D_MAX_CMD_BYTES / 4) {
		state[n++] = PKT(TDVDX, 8);
		for (i = 0; i < 8; i++)
			state[n++] = 0;
	}
	for (k = 0; k < 2; k++) {
		us[k] = drawing_us(state, n, k ? VS3D_SUBMIT_DMA : 0);
		printf("%s: %.2f us per register, %.1f MB/s\n", k ? "DMA ring" : "paced MMIO",
		       us[k] / (n * 8 / 9), n * 4 / us[k]);
	}

	t = now_us();
	for (i = 0; i < 64; i++) {
		u.slot = i % VS3D_TEX_SLOTS;
		if (ioctl(fd, VS3D_UPLOAD, &u))
			die("UPLOAD");
	}
	printf("CPU to video memory: %.1f MB/s\n", 64.0 * VS3D_TEX_BYTES / (now_us() - t));

	for (k = 0; k < 2; k++) {
		unsigned tex = k ? VS3D_TEX_BASE : 0;
		double big, tiny;

		rectangles(&c, dw, 100, 200, tex);
		big = drawing_us(dw, c.n, VS3D_SUBMIT_DMA);
		rectangles(&c, dw, 1000, 2, tex);
		tiny = drawing_us(dw, c.n, VS3D_SUBMIT_DMA);
		printf("%s: %.1f Mpixel/s, %.1f us for a 2 pixel triangle\n",
		       k ? "textured" : "shaded", 100 * area / big, tiny / 1000);
	}

	delta(dw, &c);

	/* Engine-only time: one triangle alone, from its last register to idle. */
	{
		static const char *names[] = { "small", "medium", "large" };
		struct vs3d_vertex v[3] = { { 0, 0, 0, 0, 80, 80, 80 }, { 200, 0, 200, 0, 80, 80, 80 },
					    { 0, 200, 0, 200, 80, 80, 80 } };
		double engine = 0;
		static const double sizes[] = { 20, 50, 200 };

		for (k = 0; k < 3; k++) {
			for (engine = 0, i = 0; i < 100; i++) {
				struct vs3d_wait w;

				v[1].x = v[1].u = v[2].y = v[2].v = sizes[k];
				vs3d_cmdbuf_init(&c, dw, VS3D_MAX_CMD_BYTES / 4, vs3d_uv_shift(g));
				vs3d_emit(&c, v, VS3D_TEX_BASE);
				w = play(dw, c.n, 0);
				engine += (w.t_done - w.t_released) / 1e3;
			}
			printf("engine only, %s textured triangle (%g pixel sides): %.1f us\n", names[k],
			       sizes[k], engine / 100);
		}
	}
	views();
	vs3d_close(g);
	return 0;
}
