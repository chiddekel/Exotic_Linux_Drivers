/* SPDX-License-Identifier: MIT
 * vs3d-test: driver tests on the machine with the card (or the emulator).
 *	vs3d-test [--quick | --soak | --clock] [image directory]
 * --clock: only the tests of the display clock */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <math.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <unistd.h>
#include "../demos/scene.h"
#include "../lib/vs3d.h"
#include "../driver/vs3d_regs.h"
#include "model.h"

#define PIXELS (VS3D_WIDTH * VS3D_HEIGHT)
#define IMAGE_BYTES (PIXELS * 2)

static int passed, failed;
static const char *image_dir = ".";

static void result(int ok, const char *name)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", name);
	fflush(stdout);
	if (ok)
		passed++;
	else
		failed++;
}

static void save_image(const char *name, const unsigned short *px)
{
	char path[256];
	FILE *f;
	int i;

	snprintf(path, sizeof(path), "%s/%s.ppm", image_dir, name);
	f = fopen(path, "wb");
	if (!f)
		return;
	fprintf(f, "P6 %d %d 255\n", VS3D_WIDTH, VS3D_HEIGHT);
	for (i = 0; i < PIXELS; i++) {
		fputc((px[i] >> 10 & 31) << 3, f);
		fputc((px[i] >> 5 & 31) << 3, f);
		fputc((px[i] & 31) << 3, f);
	}
	fclose(f);
}

static int same_image(const char *config, int frame, const unsigned short *want,
		      const unsigned short *got)
{
	int i, n = 0, first = -1;

	for (i = 0; i < PIXELS; i++)
		if (want[i] != got[i]) {
			if (first < 0)
				first = i;
			n++;
		}
	if (!n)
		return 1;
	printf("%s frame %d: %d pixels differ, first at %d,%d: expected %#06x, got %#06x\n", config,
	       frame, n, first % VS3D_WIDTH, first / VS3D_WIDTH, want[first], got[first]);
	save_image("expected", want);
	save_image("got", got);
	return 0;
}

static struct vs3d_submit submit_args(const unsigned *dw, unsigned n, unsigned flags)
{
	struct vs3d_submit s = { 0 };

	s.cmds = (unsigned long)dw;
	s.bytes = n * 4;
	s.flags = flags;
	s.timeout_ms = 2000;
	return s;
}

static int wait_fence(int fd, unsigned fence, unsigned flags, unsigned ms)
{
	struct vs3d_wait w = { 0 };

	w.fence = fence;
	w.flags = flags;
	w.timeout_ms = ms;
	return ioctl(fd, VS3D_WAIT, &w) ? errno : 0;
}

static int upload(int fd, unsigned slot, const unsigned short *px)
{
	struct vs3d_upload u = { 0 };

	u.data = (unsigned long)px;
	u.slot = slot;
	return ioctl(fd, VS3D_UPLOAD, &u) ? errno : 0;
}

static int readback(int fd, unsigned fence, unsigned short *px)
{
	struct vs3d_readback r = { 0 };

	r.data = (unsigned long)px;
	r.fence = fence;
	return ioctl(fd, VS3D_READBACK, &r) ? errno : 0;
}

static struct vs3d *open_or_die(const char *config)
{
	struct vs3d *g = vs3d_open(vs3d_config_find(config));

	if (!g) {
		result(0, "open the card");
		printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
		exit(1);
	}
	return g;
}

/* The card may dither: each channel is the texel or one step above it. */
static int shows(unsigned got, unsigned texel)
{
	int shift;

	for (shift = 0; shift < 15; shift += 5) {
		int step = (int)(got >> shift & 31) - (int)(texel >> shift & 31);

		if (step < 0 || step > 1)
			return 0;
	}
	return 1;
}

/* Full screen texture rectangles: slow to draw, from one slot. */
static unsigned heavy(unsigned *dw, int uv, int n, unsigned slot)
{
	struct vs3d_cmdbuf c;
	const struct vs3d_vertex v[3] = { { 0, 0, 0, 0, 0, 0, 0 }, { 640, 0, 640, 0, 0, 0, 0 },
					  { 0, 480, 0, 480, 0, 0, 0 } };

	vs3d_cmdbuf_init(&c, dw, VS3D_MAX_CMD_BYTES / 4, uv);
	while (n--)
		vs3d_emit(&c, v, VS3D_TEX_BASE + slot * VS3D_TEX_BYTES);
	return c.n;
}

static unsigned dw[VS3D_MAX_CMD_BYTES / 4 + 16];
static unsigned short image[PIXELS], image2[PIXELS], tex[128 * 128], tex2[128 * 128];

/* The card against the independent reference: coverage exact except on edges, colours +-1. */
static void test_reference(void)
{
	static unsigned char cover[PIXELS];
	static unsigned short want[PIXELS];
	const char *configs[] = { "BASE", "ALL" };
	int k, round, i, bad_cover = 0, bad_color = 0;

	srand(3);
	for (k = 0; k < 2; k++) {
		struct vs3d *g = open_or_die(configs[k]);
		int t = vs3d_texture(g, tex);

		for (round = 0; round < 12; round++) {
			struct vs3d_vertex v[3];
			const struct vs3d_vertex black[6] = { { 0, 0 }, { 320, 0 }, { 320, 240 },
							      { 0, 0 }, { 320, 240 }, { 0, 240 } };

			for (i = 0; i < 3; i++) {
				v[i].x = rand() % 480 - 80 + 0.3;
				v[i].y = rand() % 360 - 60 + 0.3;
				v[i].u = rand() % 128;
				v[i].v = rand() % 128;
				v[i].r = 64 + rand() % 190;
				v[i].g = 64 + rand() % 190;
				v[i].b = 64 + rand() % 190;
			}
			memset(cover, 0, sizeof(cover));
			memset(want, 0, sizeof(want));
			reference(v, round & 1 ? tex : NULL, cover, want);
			if (vs3d_begin(g) || vs3d_triangle(g, black, -1) ||
			    vs3d_triangle(g, black + 3, -1) || vs3d_triangle(g, v, round & 1 ? t : -1) ||
			    vs3d_end(g) || vs3d_read(g, image)) {
				bad_cover = PIXELS;
				break;
			}
			for (i = 0; i < PIXELS; i++) {
				int dr = abs((want[i] >> 10 & 31) - (image[i] >> 10 & 31));
				int dg = abs((want[i] >> 5 & 31) - (image[i] >> 5 & 31));
				int db = abs((want[i] & 31) - (image[i] & 31));

				if (!want[i] != !(image[i] & 0x7fff))
					bad_cover++;
				else if (dr > 1 || dg > 1 || db > 1)
					bad_color++;
			}
			if (round == 0 && k == 0)
				save_image("triangle", image);
		}
		vs3d_close(g);
	}
	printf("reference: %d coverage and %d colour differences in 24 images\n", bad_cover, bad_color);
	result(bad_cover < 100 && bad_color < 2000, "triangles match the software reference");
}

/* Lit textures on the card against the software model: the same commands, colours +-1. */
static void test_lit(void)
{
	static unsigned char vram[VS3D_VRAM_BYTES];
	static unsigned short fresh[128 * 128];
	unsigned short *want = (unsigned short *)(vram + VS3D_BUF0);
	const struct vs3d_vertex v[6] = {
		{ 0, 0, 0, 0, 255, 0, 40 }, { 320, 0, 128, 0, 0, 255, 90 }, { 320, 240, 128, 128, 255, 128, 250 },
		{ 0, 0, 0, 0, 255, 0, 40 }, { 320, 240, 128, 128, 255, 128, 250 }, { 0, 240, 0, 128, 60, 60, 0 },
	};
	struct vs3d *g = open_or_die("ALL");
	int t = vs3d_texture(g, tex), i, s, bad = 0;
	struct vs3d_cmdbuf c;

	memcpy(vram + VS3D_TEX_BASE, tex, sizeof(tex));
	vs3d_cmdbuf_init(&c, dw, VS3D_MAX_CMD_BYTES / 4, 20);
	c.lit = 1;
	vs3d_emit(&c, v, VS3D_TEX_BASE);
	vs3d_emit(&c, v + 3, VS3D_TEX_BASE);
	model_run(vram, VS3D_BUF0, dw, c.n);
	if (vs3d_begin(g) || vs3d_triangle_lit(g, v, t) || vs3d_triangle_lit(g, v + 3, t) ||
	    vs3d_end(g) || vs3d_read(g, image))
		bad = PIXELS;
	for (i = 0; i < PIXELS && bad < PIXELS; i++)
		for (s = 0; s < 15; s += 5)
			bad += abs((want[i] >> s & 31) - (image[i] >> s & 31)) > 1;
	printf("light: %d of %d values differ\n", bad, 3 * PIXELS);
	if (bad >= 100)
		save_image("light", image);
	result(bad < 100, "textures with light match the software model");

	/* new pixels for the same texture */
	for (i = 0; i < 128 * 128; i++)
		fresh[i] = 0x8000 | 31;
	t = vs3d_texture(g, fresh);
	bad = vs3d_begin(g) || vs3d_triangle(g, v, t) || vs3d_triangle(g, v + 3, t) || vs3d_end(g);
	for (i = 0; i < 128 * 128; i++)
		fresh[i] = 0x8000 | 31 << 10;
	vs3d_texture_changed(g, t);
	bad |= vs3d_is_resident(g, t) || vs3d_begin(g) || vs3d_triangle(g, v, t) ||
	       vs3d_triangle(g, v + 3, t) || vs3d_end(g) || vs3d_read(g, image);
	for (i = 0; i < PIXELS && !bad; i++)
		bad = (image[i] & 0x7fff) != 31 << 10;
	result(!bad, "a changed texture is sent again");
	vs3d_close(g);
}

/* The start of a vertical retrace, seen at the VGA status port, ns. */
static double retrace_ns(void)
{
	struct timespec t;

	while (inb(0x3da) & 8)
		;
	while (!(inb(0x3da) & 8))
		;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e9 + t.tv_nsec;
}

static int by_size(const void *a, const void *b)
{
	double d = *(const double *)a - *(const double *)b;

	return d < 0 ? -1 : d > 0;
}

struct clock_result {
	int visible;		/* frames that began in the buffer that was still on the screen */
	int uneven;		/* frames shown at another distance than `pace` retraces */
	int off;		/* times of the driver that are not at a retrace */
};

/* `n` finished command buffers, one after the other. The times of the retraces are measured at
 * the status port, not taken from the driver: a new buffer appears at the first retrace after
 * the previous frame was complete. */
static int run_clock(int fd, int uv, unsigned flags, unsigned pace, int load, int n, struct clock_result *r)
{
	static struct vs3d_wait w[128];
	unsigned len = heavy(dw, uv, load, 0);
	double first, period, last, early = 0, late = 0, gap[31], limit;
	struct vs3d_info info;
	int i, k, bad = ioctl(fd, VS3D_GET_INFO, &info);

	memset(r, 0, sizeof(*r));
	limit = info.irq ? 500e3 : 4600e3;	/* without interrupt: the next timer tick */
	/* An interrupt can hide a retrace: the usual distance is one period, the rest whole ones. */
	last = first = retrace_ns();
	for (i = 0; i < 31; i++) {
		double t = retrace_ns();

		gap[i] = t - last;
		last = t;
	}
	qsort(gap, 31, sizeof(gap[0]), by_size);
	period = (last - first) / floor((last - first) / gap[15] + 0.5);
	first = retrace_ns();
	for (i = 0; i < n + 4 && !bad; i++) {
		static unsigned fence[132];

		if (i < n) {
			struct vs3d_submit s = submit_args(dw, len, VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ | flags);

			s.pace = pace;
			bad = ioctl(fd, VS3D_SUBMIT, &s) != 0;
			fence[i] = s.fence;
		} else if (i == n) {
			usleep(300000);
		}
		if (i >= 4 && !bad) {	/* the driver remembers eight frames */
			memset(&w[i - 4], 0, sizeof(w[0]));
			w[i - 4].fence = fence[i - 4];
			w[i - 4].timeout_ms = 2000;
			bad = ioctl(fd, VS3D_WAIT, &w[i - 4]) != 0;
		}
	}
	last = retrace_ns();
	k = (last - first) / period + 0.5;
	if (bad || !k) {
		perror("run_clock");
		return -1;
	}
	period = (last - first) / k;
	for (i = 1; i < n; i++) {
		/* The display ends 0.33 ms before the retrace; 0.1 ms for the measurement here. */
		double next = first + ceil((w[i - 1].t_done - first) / period) * period;
		double phase = ((double)w[i].t_shown - first) / period;

		r->visible += w[i].t_start < next - 430e3;
		if (!flags)
			continue;
		phase = (phase - floor(phase + 0.1)) * period;
		r->uneven += w[i].vblank - w[i - 1].vblank != pace;
		early = phase < early ? phase : early;
		late = phase > late ? phase : late;
		r->off += !w[i].t_shown || w[i].t_shown <= w[i].t_done || phase < -600e3 || phase > limit;
	}
	printf("clock %d, pace %u, load %d: retrace %.3f ms; of %d frames %d visible, %d uneven, %d off (%.2f to %.2f ms)\n",
	       !!flags, pace, load, period / 1e6, n - 1, r->visible, r->uneven, r->off, early / 1e6, late / 1e6);
	return 0;
}

static void test_clock(int fd, int uv)
{
	struct vs3d_submit s = submit_args(dw, 0, VS3D_SUBMIT_CLOCK | VS3D_SUBMIT_DMA);
	struct clock_result r;
	struct vs3d_stats st;
	unsigned pace;
	int ok;

	iopl(3);
	upload(fd, 0, tex);
	result(ioctl(fd, VS3D_SUBMIT, &s) && errno == EINVAL, "the clock needs a pace");
	s.pace = 1;
	s.flags = VS3D_SUBMIT_CLOCK;
	result(ioctl(fd, VS3D_SUBMIT, &s) && errno == EINVAL, "the clock needs DMA");
	ok = !run_clock(fd, uv, 0, 0, 4, 100, &r);
	result(ok && r.visible > 0, "without the clock frames begin in the visible buffer");
	ioctl(fd, VS3D_GET_STATS, &st);
	for (pace = 1; pace <= 3; pace++) {
		char name[64];

		ok = !run_clock(fd, uv, VS3D_SUBMIT_CLOCK, pace, 1, 100, &r);
		snprintf(name, sizeof(name), "clock, pace %u: hidden buffer, right times", pace);
		result(ok && !r.visible && !r.off, name);
		snprintf(name, sizeof(name), "clock, pace %u: even", pace);
		result(ok && (pace == 1 ? r.uneven <= 3 : !r.uneven), name);
	}
	/* Frames that need longer than their pace: late, but never in the visible buffer. */
	ok = !run_clock(fd, uv, VS3D_SUBMIT_CLOCK, 1, 60, 40, &r);
	result(ok && !r.visible && !r.off, "clock, frames that are too slow");
	ioctl(fd, VS3D_GET_STATS, &st);
	printf("vblanks lost: %u\n", st.vblanks_lost);
	result(!st.vblanks_lost, "no retrace gets lost");
	/* A paced frame after a clocked one waits for the buffer, too. */
	s = submit_args(dw, heavy(dw, uv, 1, 0), VS3D_SUBMIT_DMA | VS3D_SUBMIT_CLOCK);
	s.pace = 1;
	ok = !ioctl(fd, VS3D_SUBMIT, &s);
	s = submit_args(dw, heavy(dw, uv, 1, 0), 0);
	result(ok && !ioctl(fd, VS3D_SUBMIT, &s) && !wait_fence(fd, s.fence, 0, 1000),
	       "a paced frame after the clock completes");
	ioctl(fd, VS3D_SET_MODE);
}

/* Every configuration must draw the same bytes. reads: read back every n-th frame. */
static void test_images(const char *scene_name, int frames, int reads)
{
	unsigned short *want = malloc((frames / reads + 1) * IMAGE_BYTES);
	const struct vs3d_config *c;
	char name[96];
	int i, n;

	if (!want)
		return result(0, "memory for images");
	for (c = vs3d_configs; c->name; c++) {
		struct vs3d *g = open_or_die(c->name);
		struct scene s;
		int ok = !scene_open(&s, g, scene_name);

		for (i = n = 0; i < frames && ok; i++) {
			ok = !vs3d_begin(g) && !scene_draw(&s, g, i) && !vs3d_end(g);
			if (ok && c->tex == VS3D_PREFETCH) {
				int next[2] = { s.tex[(2 * (i / 5 + 10)) % s.textures],
						s.tex[(2 * (i / 5 + 10) + 1) % s.textures] };

				ok = !vs3d_hint(g, next, 2);
			}
			/* Reading waits, so frames in between keep the overlap alive. */
			if (!ok || (i + 1) % reads)
				continue;
			ok = !vs3d_read(g, image);
			if (ok && c == vs3d_configs) {
				memcpy(want + n * PIXELS, image, IMAGE_BYTES);
				if (!n)
					save_image(scene_name, image);
			} else if (ok) {
				ok = same_image(c->name, i, want + n * PIXELS, image);
			}
			n++;
		}
		ok = ok && !vs3d_finish(g);
		vs3d_close(g);
		scene_close(&s);
		snprintf(name, sizeof(name), "%s, scene %s, %d frames, every %d compared", c->name,
			 scene_name, frames, reads);
		result(ok, name);
	}
	free(want);
}

static void test_soak(const char *config, int frames)
{
	struct vs3d *g = open_or_die(config);
	struct scene s;
	char name[64];
	int i, ok = !scene_open(&s, g, "medium");

	for (i = 0; i < frames && ok; i++)
		ok = !vs3d_begin(g) && !scene_draw(&s, g, i) && !vs3d_end(g);
	ok = ok && !vs3d_finish(g);
	vs3d_close(g);
	scene_close(&s);
	snprintf(name, sizeof(name), "%s runs %d frames", config, frames);
	result(ok, name);
}

static void test_submit_errors(int fd)
{
	struct vs3d_submit s;
	struct vs3d_stats st;
	unsigned n;

	ioctl(fd, VS3D_GET_STATS, &st);
	dw[0] = PKT(DEST_BASE, 2);
	dw[1] = dw[2] = 0;
	s = submit_args(dw, 3, VS3D_SUBMIT_DMA);
	result(ioctl(fd, VS3D_SUBMIT, &s) && errno == EINVAL && s.err_code == VS3D_E_REGISTER &&
	       s.err_dword == 1 && s.err_reg == DEST_BASE, "a forbidden register is rejected with its place");
	s = submit_args(dw, VS3D_MAX_CMD_BYTES / 4 + 1, VS3D_SUBMIT_DMA);
	result(ioctl(fd, VS3D_SUBMIT, &s) && errno == E2BIG, "a frame above 256 KiB is rejected");
	s = submit_args(dw, 3, VS3D_SUBMIT_HOLD);
	result(ioctl(fd, VS3D_SUBMIT, &s) && errno == EINVAL && !s.err_code, "hold needs DMA");
	s = submit_args((unsigned *)16, 3, VS3D_SUBMIT_DMA);
	result(ioctl(fd, VS3D_SUBMIT, &s) && errno == EFAULT, "a bad pointer is rejected");
	ioctl(fd, VS3D_GET_STATS, &st);
	result(!st.frames && !st.cmd_bytes, "rejected buffers never reach the card");

	s = submit_args(dw, 0, VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ);
	result(!ioctl(fd, VS3D_SUBMIT, &s) && !wait_fence(fd, s.fence, VS3D_WAIT_IRQ, 2000),
	       "an empty frame completes");
	result(wait_fence(fd, s.fence + 1, 0, 10) == EINVAL, "an unknown fence is rejected");

	/* The largest frame: state packets up to the limit, then compare a triangle. */
	for (n = 0; n + 3 <= VS3D_MAX_CMD_BYTES / 4; n += 3) {
		dw[n] = PKT(TEX_BASE, 2);
		dw[n + 1] = VS3D_TEX_BASE;
		dw[n + 2] = 0;
	}
	s = submit_args(dw, n, VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ);
	result(!ioctl(fd, VS3D_SUBMIT, &s) && !wait_fence(fd, s.fence, VS3D_WAIT_IRQ, 5000),
	       "a frame of 256 KiB completes");
}

static void test_queue(int fd, int uv, int slow)
{
	unsigned n = heavy(dw, uv, slow ? 200 : 60, 0), d = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ;
	static unsigned other[4096];
	struct vs3d_submit a, b, c;
	int e0, e1, e2, e3;

	upload(fd, 0, tex);
	upload(fd, 1, tex);
	upload(fd, 2, tex);
	a = submit_args(dw, n, d);
	b = submit_args(other, heavy(other, uv, 1, 1), d);
	if (ioctl(fd, VS3D_SUBMIT, &a) || ioctl(fd, VS3D_SUBMIT, &b)) {
		result(0, "two frames can be queued");
		return;
	}
	e0 = upload(fd, 0, tex2);
	e1 = upload(fd, 1, tex2);
	e2 = upload(fd, 2, tex2);
	c = submit_args(other, 0, d);
	c.timeout_ms = 1;
	e3 = ioctl(fd, VS3D_SUBMIT, &c) ? errno : 0;
	if (slow) {
		result(e0 == EBUSY, "upload into a texture of the running frame: EBUSY");
		result(e1 == EBUSY, "upload into a texture of the queued frame: EBUSY");
		result(!e2, "upload beside a running frame");
		result(e3 == ETIMEDOUT, "a third frame waits and times out");
		result(wait_fence(fd, a.fence, VS3D_WAIT_IRQ, 1) == ETIMEDOUT &&
		       wait_fence(fd, a.fence, 0, 1) == ETIMEDOUT, "a short wait times out, the fence stays valid");
	}
	result(!wait_fence(fd, b.fence, VS3D_WAIT_IRQ, 20000), "both frames complete");
	result(!readback(fd, b.fence, image) && shows(image[0], tex[0]) &&
	       shows(image[100 * 320 + 77], tex[100 * 128 + 77]),
	       "the second frame shows its texture from before the uploads");

	/* A held frame reads the texture that is uploaded after SUBMIT. */
	b = submit_args(other, heavy(other, uv, 1, 1), d | VS3D_SUBMIT_HOLD);
	e0 = ioctl(fd, VS3D_SUBMIT, &b);
	memset(other, 0xff, sizeof(other));	/* the kernel must use its own, checked copy */
	e1 = upload(fd, 1, tex2);
	e2 = wait_fence(fd, b.fence, VS3D_WAIT_IRQ, 50);
	e3 = ioctl(fd, VS3D_RELEASE, &b.fence);
	result(!e0 && !e1 && e2 == ETIMEDOUT && !e3 && !wait_fence(fd, b.fence, VS3D_WAIT_IRQ, 5000) &&
	       !readback(fd, b.fence, image) && shows(image[100 * 320 + 77], tex2[100 * 128 + 77]),
	       "a held frame waits for RELEASE and sees the new texture");
	result(ioctl(fd, VS3D_RELEASE, &b.fence) && errno == EINVAL, "a second RELEASE is rejected");
	result(upload(fd, VS3D_TEX_SLOTS, tex) == EINVAL, "an unknown slot is rejected");

	a = submit_args(other, heavy(other, uv, 1, 1), d);
	ioctl(fd, VS3D_SUBMIT, &a);
	b = a;
	ioctl(fd, VS3D_SUBMIT, &b);
	c = a;
	ioctl(fd, VS3D_SUBMIT, &c);
	wait_fence(fd, c.fence, VS3D_WAIT_IRQ, 5000);
	result(readback(fd, a.fence, image) == ESTALE && !readback(fd, c.fence, image),
	       "reading an overwritten frame: ESTALE");
}

static int console_mode(void)
{
	int tty = open("/dev/tty0", O_RDWR | O_NOCTTY), mode = -1;

	ioctl(tty, KDGETMODE, &mode);
	close(tty);
	return mode;
}

/* The console guard of one session must not switch the console during the next one. */
static void test_sessions(void)
{
	struct vs3d *g = open_or_die("BASE");
	int during, after;

	vs3d_close(g);
	after = console_mode();
	g = open_or_die("BASE");
	sleep(12);
	during = console_mode();
	vs3d_close(g);
	result(after == KD_TEXT && during == KD_GRAPHICS && console_mode() == KD_TEXT,
	       "the console is in graphics mode exactly while a program draws");
}

static void test_open(int fd)
{
	int second = open("/dev/vs3d", O_RDWR);
	struct vs3d_info info;
	struct stat st;
	pid_t pid;
	int status = 1;

	result(second < 0 && errno == EBUSY, "a second client gets EBUSY");
	result(!stat("/dev/vs3d", &st) && !(st.st_mode & 077) && !st.st_uid, "/dev/vs3d is for root only");
	pid = fork();
	if (!pid) {
		struct vs3d_submit s = submit_args(dw, 0, VS3D_SUBMIT_DMA);

		_exit(ioctl(fd, VS3D_SUBMIT, &s) || wait_fence(fd, s.fence, 0, 2000));
	}
	waitpid(pid, &status, 0);
	result(!status && !ioctl(fd, VS3D_GET_INFO, &info), "a forked process shares the device");
}

static struct { int fd, uv, bad; } shared;

static void *submitter(void *arg)
{
	unsigned *buf = malloc(8192);
	unsigned n = heavy(buf, shared.uv, 3, (unsigned)(unsigned long)arg);
	int i;

	for (i = 0; i < 100; i++) {
		struct vs3d_submit s = submit_args(buf, n, VS3D_SUBMIT_DMA | (i & 1 ? VS3D_SUBMIT_IRQ : 0));

		s.timeout_ms = 20000;
		if (ioctl(shared.fd, VS3D_SUBMIT, &s) ||
		    wait_fence(shared.fd, s.fence, i & 1 ? VS3D_WAIT_IRQ : 0, 20000))
			shared.bad++;
	}
	free(buf);
	return NULL;
}

static void test_threads(int fd, int uv)
{
	pthread_t a, b;

	shared.fd = fd;
	shared.uv = uv;
	pthread_create(&a, NULL, submitter, (void *)3);
	pthread_create(&b, NULL, submitter, (void *)4);
	pthread_join(a, NULL);
	pthread_join(b, NULL);
	result(!shared.bad, "two threads submit and wait at the same time");
}

/* Kernel messages must not reach video memory while a program draws. */
static void test_printk(int fd)
{
	static unsigned char before[VS3D_VRAM_BYTES], after[VS3D_VRAM_BYTES];
	int k = open("/dev/kmsg", O_WRONLY), i, bad;

	bad = readback(fd, 0, (unsigned short *)before);
	for (i = 0; i < 40; i++)
		if (write(k, "<1>vs3d-test: console message\n", 30) != 30)
			bad = 1;
	usleep(200000);
	bad |= readback(fd, 0, (unsigned short *)after);
	close(k);
	result(!bad && !memcmp(before, after, sizeof(before)), "kernel messages change no video memory");
	for (bad = i = 0; i < VS3D_TEX_BASE; i++) {
		int in0 = i >= VS3D_BUF0 && i < VS3D_BUF0 + IMAGE_BYTES;
		int in1 = i >= VS3D_BUF1 && i < VS3D_BUF1 + IMAGE_BYTES;

		if (!in0 && !in1)
			bad += after[i] != 0;
	}
	result(!bad, "memory around the display buffers is untouched");
}

/* Text screen contents, taken through the console device. */
static int text_screen(char *buf, int size)
{
	int fd = open("/dev/vcsa1", O_RDONLY), n = fd < 0 ? -1 : read(fd, buf, size);

	close(fd);
	return n;
}

static void test_kill(int uv, int rounds)
{
	static char before[16384], after[16384];
	int i, fd, n, ok = 1;

	n = text_screen(before, sizeof(before));
	for (i = 0; i < rounds && ok; i++) {
		pid_t pid = fork();
		int status;

		if (!pid) {
			struct vs3d_submit s;

			fd = open("/dev/vs3d", O_RDWR);
			if (fd < 0 || ioctl(fd, VS3D_SET_MODE))
				_exit(1);
			s = submit_args(dw, heavy(dw, uv, 60, 0), VS3D_SUBMIT_DMA | (i & 1 ? VS3D_SUBMIT_IRQ : 0));
			if (ioctl(fd, VS3D_SUBMIT, &s))
				_exit(1);
			kill(getpid(), SIGKILL);
		}
		waitpid(pid, &status, 0);
		ok = WIFSIGNALED(status);
	}
	result(ok, "a client killed in the middle of a frame leaves the card usable");
	result(n > 0 && text_screen(after, sizeof(after)) == n, "the text console still answers");
}

/* What makes text readable: the standard VGA registers and the font in plane 2. */
struct text_state { unsigned char reg[64], font[8192]; };

static unsigned char vga(int port, int index, int value)
{
	outb(index, port);
	if (value >= 0)
		outb(value, port + 1);
	return inb(port + 1);
}

static int text_state(struct text_state *t)
{
	static const struct { int port, index, value; } map[] = {	/* plane 2 at 0xa0000 */
		{ 0x3c4, 2, 4 }, { 0x3c4, 4, 7 }, { 0x3ce, 4, 2 }, { 0x3ce, 5, 0 }, { 0x3ce, 6, 0 },
	};
	int mem = open("/dev/mem", O_RDWR | O_SYNC), i, n = 0;
	unsigned char old[5], *p;

	memset(t, 0, sizeof(*t));
	if (mem < 0 || iopl(3))
		return -1;
	p = mmap(NULL, 65536, PROT_READ, MAP_SHARED, mem, 0xa0000);
	close(mem);
	if (p == MAP_FAILED)
		return -1;
	t->reg[n++] = inb(0x3cc);
	for (i = 0; i < 0x19; i++)
		t->reg[n++] = i >= 0xa && i <= 0xf ? 0 : vga(0x3d4, i, -1);	/* not the cursor */
	for (i = 1; i < 5; i++)
		t->reg[n++] = vga(0x3c4, i, -1);
	for (i = 0; i < 9; i++)
		t->reg[n++] = vga(0x3ce, i, -1);
	for (i = 0; i < 5; i++) {
		old[i] = vga(map[i].port, map[i].index, -1);
		vga(map[i].port, map[i].index, map[i].value);
	}
	memcpy(t->font, p, sizeof(t->font));
	for (i = 4; i >= 0; i--)
		vga(map[i].port, map[i].index, old[i]);
	munmap(p, 65536);
	return 0;
}

static void test_text(const struct text_state *before, const char *name)
{
	static struct text_state after;
	int i, blank = 1;

	if (text_state(&after))
		return result(0, "read the VGA state");
	for (i = 0; i < (int)sizeof(after.reg); i++)
		if (after.reg[i] != before->reg[i])
			printf("VGA value %d: %#x before, %#x after\n", i, before->reg[i], after.reg[i]);
	for (i = 0; i < (int)sizeof(after.font); i++)
		blank &= !after.font[i];
	result(!blank && !memcmp(before, &after, sizeof(after)), name);
}

static void test_stall(int fd, int uv)
{
	unsigned after = 5, n = heavy(dw, uv, 40, 0);
	struct vs3d_submit a = submit_args(dw, n, VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ), b = a;

	if (ioctl(fd, VS3D_TEST_STALL, &after)) {
		printf("skip engine stall: %s\n", strerror(errno));
		return;
	}
	upload(fd, 0, tex);
	result(!ioctl(fd, VS3D_SUBMIT, &a) && !ioctl(fd, VS3D_SUBMIT, &b), "two frames before the stall");
	result(wait_fence(fd, a.fence, VS3D_WAIT_IRQ, 8000) == EIO, "a hung engine ends the wait with EIO");
	result(wait_fence(fd, b.fence, 0, 100) == EIO, "the queued frame fails too");
	result(ioctl(fd, VS3D_SUBMIT, &a) && errno == EIO && upload(fd, 0, tex) == EIO,
	       "nothing works before SET_MODE");
	result(!ioctl(fd, VS3D_SET_MODE) && !upload(fd, 0, tex), "SET_MODE brings the card back");
	a = submit_args(dw, heavy(dw, uv, 1, 0), VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ);
	result(!ioctl(fd, VS3D_SUBMIT, &a) && !wait_fence(fd, a.fence, VS3D_WAIT_IRQ, 5000) &&
	       !readback(fd, a.fence, image2) && shows(image2[100 * 320 + 77], tex[100 * 128 + 77]),
	       "the next frame is correct");
	ioctl(fd, VS3D_TEST_STALL, &after);
	a = submit_args(dw, heavy(dw, uv, 40, 0), 0);
	result(ioctl(fd, VS3D_SUBMIT, &a) && errno == EIO, "a paced frame reports a hung engine");
	ioctl(fd, VS3D_SET_MODE);
}

/* What a program does with libvs3d after errors. */
static void test_recovery(int slow)
{
	struct vs3d *g = open_or_die("ALL");
	const struct vs3d_vertex v[3] = { { 0, 0, 0, 0, 0, 0, 0 }, { 640, 0, 640, 0, 0, 0, 0 },
					  { 0, 480, 0, 480, 0, 0, 0 } };
	unsigned after = 0;
	int t[30], i, k, ok = 1;

	for (i = 0; i < 30; i++)
		t[i] = vs3d_texture(g, i ? tex2 : tex);
	for (k = 0; k < 4; k++) {	/* give up frames with too many textures */
		vs3d_begin(g);
		for (i = 0; i < 24; i++)
			ok &= !vs3d_triangle(g, v, t[(i + 7 * k) % 30]);
		ok &= vs3d_triangle(g, v, t[(24 + 7 * k) % 30]) != 0;
	}
	ok &= !vs3d_begin(g) && !vs3d_triangle(g, v, t[0]) && !vs3d_end(g) && !vs3d_read(g, image);
	result(ok && shows(image[100 * 320 + 77], tex[100 * 128 + 77]),
	       "frames that were given up leave no trace");
	for (k = 0; slow && k < 3; k++) {
		static const char *configs[] = { "ALL", "BASE", "ALL-5" };
		char name[64];

		ok = !vs3d_configure(g, vs3d_config_find(configs[k]));
		ioctl(vs3d_fd(g), VS3D_TEST_STALL, &after);
		vs3d_begin(g);
		for (i = 0; i < 5; i++)
			vs3d_triangle(g, v, t[1]);
		ok = ok && (vs3d_end(g) || vs3d_finish(g)) && errno == EIO && !vs3d_reset(g);
		for (i = 0; i < 3; i++)
			ok = ok && !vs3d_begin(g) && !vs3d_triangle(g, v, t[0]) && !vs3d_end(g);
		ok = ok && !vs3d_read(g, image2) &&
		     shows(image2[100 * 320 + 77], tex[100 * 128 + 77]);
		snprintf(name, sizeof(name), "%s: vs3d_reset() continues after a hung engine", configs[k]);
		result(ok, name);
	}
	vs3d_close(g);
}

static volatile int alarms;

static void on_alarm(int sig)
{
	(void)sig;
	alarms++;
}

/* Handlers without SA_RESTART interrupt every blocking call. */
static void test_signals(void)
{
	static const char *configs[] = { "BASE", "ALL", "ALL-5" };
	struct itimerval every = { { 0, 3000 }, { 0, 3000 } }, off = { { 0, 0 }, { 0, 0 } };
	struct sigaction sa;
	int k, i, ok = 1;

	memset(&sa, 0, sizeof(sa));
	sa.sa_handler = on_alarm;
	sigaction(SIGALRM, &sa, NULL);
	for (k = 0; k < 3; k++) {
		struct vs3d *g = open_or_die(configs[k]);
		struct scene s;

		ok &= !scene_open(&s, g, "medium");
		setitimer(ITIMER_REAL, &every, NULL);
		for (i = 0; i < 60 && ok; i++)
			ok = !vs3d_begin(g) && !scene_draw(&s, g, i) && !vs3d_end(g);
		ok = ok && !vs3d_finish(g);
		setitimer(ITIMER_REAL, &off, NULL);
		vs3d_close(g);
		scene_close(&s);
	}
	result(ok && alarms > 100, "signals do not break frames");
}

/* The console guard is the only child at this point. */
static pid_t only_child(void)
{
	DIR *dir = opendir("/proc");
	struct dirent *e;
	pid_t found = 0;

	while (dir && (e = readdir(dir))) {
		char path[64], state;
		int pid = atoi(e->d_name), parent;
		FILE *f;

		snprintf(path, sizeof(path), "/proc/%d/stat", pid);
		if (pid <= 0 || !(f = fopen(path, "r")))
			continue;
		if (fscanf(f, "%*d (%*[^)]) %c %d", &state, &parent) == 2 && parent == getpid())
			found = pid;
		fclose(f);
	}
	if (dir)
		closedir(dir);
	return found;
}

static void test_guard(void)
{
	struct vs3d *g = open_or_die("BASE");
	pid_t guard = only_child(), other;
	int fd, status, before, ok;

	before = console_mode();
	ok = guard > 0 && !kill(guard, SIGKILL);
	usleep(100000);
	vs3d_close(g);
	result(ok && before == KD_GRAPHICS && console_mode() == KD_TEXT,
	       "the console comes back after its guard was killed");

	/* Another process keeps the device: closing must not wait for it. */
	g = open_or_die("BASE");
	fd = dup(vs3d_fd(g));
	other = fork();
	if (!other) {
		sleep(6);
		_exit(0);
	}
	close(fd);
	alarm(4);	/* on_alarm() is installed; only the count matters */
	alarms = 0;
	vs3d_close(g);
	ok = !alarms;
	alarm(0);
	waitpid(other, &status, 0);
	usleep(500000);
	result(ok && console_mode() == KD_TEXT, "vs3d_close() does not wait for other programs");
	while (waitpid(-1, &status, WNOHANG) > 0)
		;
}

static void *late_release(void *arg)
{
	usleep(100000);
	return (void *)(long)ioctl(shared.fd, VS3D_RELEASE, arg);
}

static void test_release(int fd)
{
	struct vs3d_submit a = submit_args(dw, 0, VS3D_SUBMIT_DMA | VS3D_SUBMIT_HOLD);
	struct vs3d_submit b = submit_args(dw, 0, 0);
	pthread_t t;
	void *ret;
	int ok;

	shared.fd = fd;
	ok = !ioctl(fd, VS3D_SUBMIT, &a);
	pthread_create(&t, NULL, late_release, &a.fence);
	ok &= !ioctl(fd, VS3D_SUBMIT, &b);
	pthread_join(t, &ret);
	result(ok && !ret && !wait_fence(fd, b.fence, 0, 1000),
	       "RELEASE works while a paced SUBMIT waits for that frame");
}

static void *late_wait(void *arg)
{
	return (void *)(long)wait_fence(shared.fd, *(unsigned *)arg, VS3D_WAIT_IRQ, 5000);
}

/* A held frame that SET_MODE throws away is lost, also after an earlier loss. */
static void test_lost(int fd)
{
	int round, ok = 1;

	shared.fd = fd;
	for (round = 0; round < 2; round++) {
		struct vs3d_submit s = submit_args(dw, 0, VS3D_SUBMIT_DMA | VS3D_SUBMIT_HOLD);
		pthread_t t;
		void *ret;

		ok &= !ioctl(fd, VS3D_SUBMIT, &s);
		pthread_create(&t, NULL, late_wait, &s.fence);
		usleep(50000);
		ok &= !ioctl(fd, round ? VS3D_SET_MODE : VS3D_RESTORE_MODE);
		pthread_join(t, &ret);
		ok &= (long)ret == EIO && wait_fence(fd, s.fence, 0, 10) == EIO;
		ok &= !ioctl(fd, VS3D_SET_MODE);
	}
	result(ok, "WAIT reports EIO for frames thrown away by a mode change");
}

int main(int argc, char **argv)
{
	int quick = 0, soak = 0, clock_only = 0, slow = 0, i, fd, uv;
	unsigned probe_stall = 1000000;
	static struct text_state text;
	struct vs3d *g;

	setvbuf(stdout, NULL, _IOLBF, 0);
	for (i = 1; i < argc; i++)
		if (!strcmp(argv[i], "--quick"))
			quick = 1;
		else if (!strcmp(argv[i], "--soak"))
			soak = 1;
		else if (!strcmp(argv[i], "--clock"))
			clock_only = 1;
		else
			image_dir = argv[i];
	for (i = 0; i < 128 * 128; i++) {
		tex[i] = 0x8000 | (1 + (i >> 9)) << 10 >> 1 | (1 + (i & 127) / 5);
		tex2[i] = 0x8000 | 31 << 5 | (i >> 8 & 31);
	}

	if (clock_only) {
		g = open_or_die("BASE");
		test_clock(vs3d_fd(g), vs3d_uv_shift(g));
		vs3d_close(g);
		printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
		return failed != 0;
	}
	if (text_state(&text))
		result(0, "read the VGA state");
	test_reference();
	test_lit();
	test_sessions();
	test_text(&text, "registers and font of the text mode are back after exit");
	g = open_or_die("BASE");
	fd = vs3d_fd(g);
	uv = vs3d_uv_shift(g);
	printf("texture coordinate shift: %d\n", uv);
	/* TEST_STALL is allowed only when the module was loaded for the slow device. */
	slow = !ioctl(fd, VS3D_TEST_STALL, &probe_stall);
	test_submit_errors(fd);
	test_clock(fd, uv);
	test_queue(fd, uv, slow);
	test_open(fd);
	test_threads(fd, uv);
	test_printk(fd);
	if (slow)
		test_stall(fd, uv);
	test_release(fd);
	test_lost(fd);
	vs3d_close(g);
	test_recovery(slow);
	test_signals();
	test_guard();
	test_kill(uv, quick ? 5 : 100);
	test_text(&text, "registers and font of the text mode are back after kills");
	result(!system("./vs3d-restore"), "vs3d-restore works");

	test_images("medium", quick ? 6 : 40, 1);
	test_images("medium", quick ? 21 : 140, 7);
	if (!quick) {
		test_images("small", 21, 7);
		test_images("large", 40, 1);
	}
	if (soak) {
		const struct vs3d_config *c;

		for (c = vs3d_configs; c->name; c++)
			test_soak(c->name, !strcmp(c->name, "BASE") || !strcmp(c->name, "ALL") ? 10000 : 1000);
	}
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
