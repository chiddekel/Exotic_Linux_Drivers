/* SPDX-License-Identifier: MIT
 * Guest test of the 2D stream (/dev/fb0): what programs draw must reach video memory.
 *	insmod vs3d.ko fb=1; vs3d-fbtest */
#include <fcntl.h>
#include <glob.h>
#include <linux/fb.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../driver/vs3d_ioctl.h"
#include "../driver/vs3d_regs.h"
#include "../lib/vs3d.h"

#define MB2 0x200000
static int pass, bad;

static void ok(int good, const char *what)
{
	printf("%s %s\n", good ? "ok  " : "FAIL", what);
	good ? pass++ : bad++;
}

static const volatile unsigned *map_card(void)
{
	char path[300], id[16] = "";
	unsigned i;
	glob_t g;
	FILE *f;

	glob("/sys/bus/pci/devices/*", 0, NULL, &g);
	for (i = 0; i < g.gl_pathc; i++) {
		snprintf(path, sizeof(path), "%s/vendor", g.gl_pathv[i]);
		f = fopen(path, "r");
		if (f && fgets(id, sizeof(id), f) && !strncmp(id, "0x5333", 6)) {
			fclose(f);
			snprintf(path, sizeof(path), "%s/resource0", g.gl_pathv[i]);
			void *p = mmap(NULL, MB2, PROT_READ, MAP_SHARED, open(path, O_RDWR), 0);
			return p == MAP_FAILED ? NULL : p;
		}
		if (f)
			fclose(f);
	}
	return NULL;
}

static int same(const volatile unsigned *card, const unsigned *mem, size_t bytes)
{
	size_t i;

	for (i = 0; i < bytes / 4; i++)
		if (card[i] != mem[i]) {
			printf("     byte %#zx: card %08x, memory %08x\n", i * 4, card[i], mem[i]);
			return 0;
		}
	return 1;
}

static double ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

/* A game: draw, select the new buffer, go on at once with the next picture. Its commands must
 * wait for the monitor, the program must not. */
static void guest_flips(int fd, unsigned *fill, struct vs3d_submit s)
{
	enum { N = 120 };
	static double at[N];
	struct vs3d_info info;
	double begin = ms(), blocked = 0, spread = 0, period, worst = 0, off = 0;
	int i, k = 0, good = !ioctl(fd, VS3D_GET_INFO, &info);

	for (i = 0; i < N && good; i++) {
		unsigned start = i & 1 ? 0x96000 : 0;
		struct vs3d_wait w = { .flags = VS3D_WAIT_IRQ, .timeout_ms = 1000 };
		double t = ms();

		good = !ioctl(fd, VS3D_GUEST_FLIP, &start);
		fill[1] = i & 1 ? 0 : 0x96000;
		good = good && !ioctl(fd, VS3D_SUBMIT, &s);
		blocked += ms() - t;
		w.fence = s.fence;
		good = good && !ioctl(fd, VS3D_WAIT, &w);
		at[i] = w.t_start / 1e6;
		worst = at[i] - t > worst ? at[i] - t : worst;
	}
	begin = ms() - begin;
	/* All must begin at the same place of the screen: whole periods apart. */
	for (i = 2; i < N; i++)
		k += (at[i] - at[i - 1]) / 16.6 + 0.5;
	period = (at[N - 1] - at[1]) / (k ? k : 1);
	for (i = 2; i < N; i++) {
		off += at[i] - at[i - 1] - (int)((at[i] - at[i - 1]) / period + 0.5) * period;
		spread = off > spread ? off : -off > spread ? -off : spread;
	}
	printf("     %.1f flips/s, program blocked %.2f ms each, begin within %.2f ms, at the latest after %.1f ms\n",
	       N * 1e3 / begin, blocked / N, spread, worst);
	ok(good, "guest: flips and commands");
	ok(good && N * 1e3 / begin > 50, "guest: a new picture at every retrace");
	ok(good && blocked / N < 3, "guest: the program does not wait for the retrace");
	ok(good && spread < (info.irq ? 1 : 5), "guest: drawing begins at the retrace");
}

/* What the card shows. The driver restores the index register, so this may run beside it. */
static unsigned card_start(void)
{
	unsigned hi, lo, top;

	outb(0x0c, 0x3d4); hi = inb(0x3d5);
	outb(0x0d, 0x3d4); lo = inb(0x3d5);
	outb(0x69, 0x3d4); top = inb(0x3d5) & 0x1f;
	return (top << 16 | hi << 8 | lo) << 2;
}

/* A game that draws for long and selects the new buffer at once, without asking whether the
 * engine is ready. The buffer must not be selected before the drawing is complete. */
static void guest_early_flips(int fd, const unsigned *fill, struct vs3d_submit s)
{
	enum { RECTS = 40, WORDS = 15 };
	static unsigned big[RECTS * WORDS];
	int i, early = 0, seen = 0, good = !iopl(3);
	double longest = 0;

	for (i = 0; i < RECTS; i++) {
		memcpy(&big[i * WORDS], fill, WORDS * 4);
		big[i * WORDS + 11] = 639u << 16 | 480;	/* the whole picture */
		big[i * WORDS + 14] = 0;
	}
	s.cmds = (unsigned long)big;
	s.bytes = sizeof(big);
	for (i = 0; i < 20 && good; i++) {
		/* guest_flips() ends with 0x96000 on the screen: begin with the other one */
		unsigned start = i & 1 ? 0x96000 : 0, k;
		double t = ms();

		for (k = 0; k < RECTS; k++)
			big[k * WORDS + 1] = start;
		good = !ioctl(fd, VS3D_SUBMIT, &s) && !ioctl(fd, VS3D_GUEST_FLIP, &start);
		while (good) {
			int shown = card_start() == start;
			struct vs3d_wait w = { .fence = s.fence };
			int done = !ioctl(fd, VS3D_WAIT, &w);

			if (shown && !done) {
				early++;
				printf("     picture %d was too early\n", i);
				w.fence = s.fence;
				w.flags = VS3D_WAIT_IRQ;
				w.timeout_ms = 5000;
				good = !ioctl(fd, VS3D_WAIT, &w);
				seen++;
				break;
			}
			if (shown) {
				seen++;
				break;
			}
			good = ms() - t < 6000;
		}
		longest = ms() - t > longest ? ms() - t : longest;
	}
	printf("     %d of 20 buffers selected before their drawing was complete, longest frame %.1f ms\n", early, longest);
	ok(good && seen == 20, "guest: every selected buffer is shown");
	ok(good && !early, "guest: no buffer is selected before its drawing is complete");
}

enum { PIC_W = 320, PIC_H = 240, PIC_DW = PIC_W * PIC_H / 2, LINE = 1280 };

/* Submits, waits, and returns the milliseconds that the program was blocked; -1 = failed. */
static double timed_submit(int fd, unsigned *cmd, unsigned n, unsigned flags, double *total)
{
	struct vs3d_submit s = { .cmds = (unsigned long)cmd, .bytes = 4 * n, .flags = flags, .timeout_ms = 1000 };
	struct vs3d_wait w = { .flags = VS3D_WAIT_IRQ, .timeout_ms = 1000 };
	double t = ms(), blocked;

	if (ioctl(fd, VS3D_SUBMIT, &s))
		return -1;
	blocked = ms() - t;
	w.fence = s.fence;
	if (ioctl(fd, VS3D_WAIT, &w))
		return -1;
	*total += ms() - t;
	return blocked;
}

/* Pictures go to the card without CPU writes to it: the card reads them from the ring (X1),
 * and it moves the last picture itself (X2). */
static void guest_pictures(int fd, const volatile unsigned *card)
{
	static unsigned cmd[PIC_DW + PIC_DW / 512 + 64], pic[PIC_DW], back[PIC_DW];
	const unsigned dma = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ, paced = 0;
	unsigned set[] = { PKT(0xa4d4, 3), 0x96000, 0, 639,
			   PKT(0xa4e0, 2), 479, LINE << 16 | LINE,
			   PKT(BLT_CMD_SET, 4), 0xcc << 17 | 3u << 25 | 2u << 10 | BLT_FROM_CPU | 1u << 5 | 1u << 2 |
						1u << 1 | BLT_AUTOEXEC,
			   (PIC_W - 1) << 16 | PIC_H, 0, 16 << 16 | 8 };
	unsigned off[] = { PKT(BLT_CMD_SET, 2), CMD_NOP, 0 };
	unsigned way, n = 0, left = PIC_DW, i, y, x, wrong;
	double t, total, blocked, copy;
	void *vram;

	for (i = 0; i < PIC_DW; i++)
		pic[i] = (i * 2654435761u >> 7) & 0x7fff7fff;
	memcpy(cmd, set, sizeof(set));
	n = sizeof(set) / 4;
	while (left) {
		unsigned l = left < VS3D_MAX_IMAGE_PACKET ? left : VS3D_MAX_IMAGE_PACKET;

		cmd[n++] = PKT_IMAGE(l);
		memcpy(cmd + n, pic + PIC_DW - left, 4 * l);
		n += l;
		left -= l;
	}
	memcpy(cmd + n, off, sizeof(off));
	n += sizeof(off) / 4;

	for (way = 0; way < 2; way++) {
		total = blocked = 0;
		wrong = 0;
		for (i = 0; i < 10 && blocked >= 0; i++) {
			double b;

			cmd[2] = i & 1 ? 0x96000 : 0;
			b = timed_submit(fd, cmd, n, way ? paced : dma, &total);
			blocked = b < 0 ? -1 : blocked + b;
		}
		for (y = 0; y < PIC_H; y++)
			for (x = 0; x < PIC_W / 2; x++)
				wrong += card[(0x96000 + (y + 8) * LINE + 32) / 4 + x] != pic[y * PIC_W / 2 + x];
		printf("     picture 320x240x16 %s: program blocked %.2f ms, complete after %.2f ms, %u wrong\n",
		       way ? "written by the CPU" : "read by the card", blocked / 10, total / 10, wrong);
		ok(blocked >= 0 && !wrong, way ? "guest: picture through the FIFO" : "guest: picture through command DMA");
	}

	vram = mmap(NULL, VS3D_VRAM_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	t = ms();
	for (i = 0; vram != MAP_FAILED && i < 10; i++)
		for (y = 0; y < PIC_H; y++)
			memcpy((char *)vram + 0x96000 + (y + 8) * LINE + 32, pic + y * PIC_W / 2, PIC_W * 2);
	copy = (ms() - t) / 10;
	if (vram != MAP_FAILED)
		munmap(vram, VS3D_VRAM_BYTES);
	printf("     the same picture copied by the CPU: %.2f ms\n", copy);

	/* X2: buffer 1 to buffer 0, moved by 5 pixels and 3 lines */
	set[2] = 0;
	set[8] &= ~BLT_FROM_CPU;
	set[10] = 16 << 16 | 8;
	set[11] = 21 << 16 | 11;
	total = blocked = 0;
	for (i = 0; i < 50 && blocked >= 0; i++) {
		double b = timed_submit(fd, set, sizeof(set) / 4, dma, &total);

		blocked = b < 0 ? -1 : blocked + b;
	}
	for (y = wrong = 0; y < PIC_H; y++) {
		for (x = 0; x < PIC_W / 2 + 1; x++)
			back[x] = card[((y + 11) * LINE + 40) / 4 + x];
		wrong += !!memcmp((char *)back + 2, pic + y * PIC_W / 2, PIC_W * 2);
	}
	printf("     last picture moved by the card: %u bytes of commands, program blocked %.2f ms, complete after %.2f ms\n",
	       (unsigned)sizeof(set), blocked / 50, total / 50);
	ok(blocked >= 0 && !wrong, "guest: the card moves the last picture itself");
}

/* The way of DOSEMU: 8 bit pictures from system memory, each with its own colours. */
static void guest_8bit(int fd, const volatile unsigned *card)
{
	enum { W = 320, H = 200, DW = W * H / 4 };
	struct vs3d_guest g = { 320, 240, 8, 320, 0 };
	static unsigned cmd[DW + 64];
	static struct vs3d_palette pal;
	unsigned set[] = { PKT(0xa4d4, 3), 0, 0, 319, PKT(0xa4e0, 2), 239, W << 16 | W,
			   PKT(BLT_CMD_SET, 4), 0xcc << 17 | 3u << 25 | 2u << 10 | BLT_FROM_CPU | 1u << 5 | 1u << 1 |
						BLT_AUTOEXEC,
			   (W - 1) << 16 | H, 0, 20 };
	unsigned off[] = { PKT(BLT_CMD_SET, 2), CMD_NOP, 0 };
	int i, k, good = 1, mixed = 0, wrong = 0, seen = 0;
	double blocked = 0, begin;

	ok(!ioctl(fd, VS3D_GUEST_MODE, &g), "guest: 320x240, 8 bits");
	ok(!iopl(3), "guest: colour registers");
	begin = ms();
	for (i = 0; i < 60 && good; i++) {
		struct vs3d_submit s = { .cmds = (unsigned long)cmd, .flags = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ,
					 .timeout_ms = 1000 };
		unsigned start = i & 1 ? 0x14000 : 0, n = sizeof(set) / 4, left = DW, l;
		double t;

		set[2] = start;
		memcpy(cmd, set, sizeof(set));
		for (; left; left -= l) {
			l = left < VS3D_MAX_IMAGE_PACKET ? left : VS3D_MAX_IMAGE_PACKET;
			cmd[n++] = PKT_IMAGE(l);
			for (k = 0; k < (int)l; k++)
				cmd[n++] = (i & 63) * 0x01010101u;
		}
		memcpy(cmd + n, off, sizeof(off));
		s.bytes = 4 * n + sizeof(off);
		memset(&pal, i & 63, sizeof(pal));
		t = ms();
		good = !ioctl(fd, VS3D_SUBMIT, &s) && !ioctl(fd, VS3D_GUEST_PALETTE, &pal) &&
		       !ioctl(fd, VS3D_GUEST_FLIP, &start);
		blocked += ms() - t;
	}
	begin = ms() - begin;
	for (k = 0; k < 2000 && good; k++) {	/* the last picture and its colours */
		outb(200, 0x3c7);
		seen = inb(0x3c9);
		if (seen == 59 && card_start() == 0x14000)
			break;
		usleep(1000);
	}
	for (k = 0; k < DW; k++)
		wrong += card[(0x14000 + 20 * W) / 4 + k] != 59 * 0x01010101u;
	mixed = seen != 59;
	printf("     60 pictures 320x200x8 in %.0f ms (%.1f/s), program busy or blocked %.2f ms each, %d dwords wrong, colour %d\n",
	       begin, 60e3 / begin, blocked / 60, wrong, seen);
	ok(good && !wrong && !mixed, "guest: 8 bit pictures and their colours");
}

/* The way of DOSBox: own mode, mapped video memory, register writes as they come. */
static void guest(const volatile unsigned *card, const unsigned *mem, size_t bytes)
{
	struct vs3d_guest g = { 640, 480, 15, 1280, 0 };
	/* rectangle fill 100x50 at 20,10 in the buffer at 0x96000; the last register starts it */
	unsigned fill[] = { PKT(0xa4d8, 2), 0x96000, 639,
			    PKT(0xa4e0, 2), 479, 1280 << 16 | 1280,
			    PKT(0xa4f0, 2), 0, 0x12345678 & 0x7fff,
			    PKT(0xa500, 2), 2u << 27 | 0xf0 << 17 | 3u << 25 | 1u << 8 | 1u << 5 | 1u << 2 | 1,
			    99u << 16 | 50,
			    PKT(0xa508, 2), 0, 20u << 16 | 10 };
	struct vs3d_submit s = { .cmds = (unsigned long)fill, .bytes = sizeof(fill),
				 .flags = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ, .timeout_ms = 1000 };
	struct vs3d_wait w = { .flags = VS3D_WAIT_IRQ, .timeout_ms = 1000 };
	struct vs3d_stats stats;
	int fd = open("/dev/vs3d", O_RDWR), x, y, wrong = 0;
	unsigned start = 0x96000, far = VS3D_VRAM_BYTES;
	unsigned short *vram;

	fill[8] = 0x1234;
	ok(fd >= 0 && mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0) == MAP_FAILED,
	   "guest: no video memory before the guest mode");
	g.pitch = 1000;
	ok(ioctl(fd, VS3D_GUEST_MODE, &g) < 0, "guest: a pitch smaller than the line is refused");
	g.pitch = 1280;
	g.start = 0x180000;
	ok(ioctl(fd, VS3D_GUEST_MODE, &g) < 0, "guest: a screen after the end is refused");
	g.start = 0;
	g.bits = 16;
	ok(!ioctl(fd, VS3D_GUEST_MODE, &g), "guest: 640x480, 16 bits, lines without a gap");
	g.pitch = 1272;
	ok(ioctl(fd, VS3D_GUEST_MODE, &g) < 0, "guest: 16 bits, a pitch smaller than the line is refused");
	g.bits = 32;
	g.pitch = 2560;
	ok(!ioctl(fd, VS3D_GUEST_MODE, &g), "guest: 640x480, 32 bits, lines without a gap");
	g.bits = 15;
	g.pitch = 1280;
	ok(!ioctl(fd, VS3D_GUEST_MODE, &g), "guest: 640x480, 15 bits");
	vram = mmap(NULL, VS3D_VRAM_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	ok(vram != MAP_FAILED, "guest: video memory");
	ok(mmap(NULL, VS3D_VRAM_BYTES * 2, PROT_READ, MAP_SHARED, fd, 0) == MAP_FAILED,
	   "guest: not more than the video memory");
	if (vram == MAP_FAILED)
		return;
	memset(vram + 0x96000 / 2, 0, 1280 * 480);
	ioctl(fd, VS3D_GET_STATS, &stats);
	ok(!ioctl(fd, VS3D_SUBMIT, &s) && (w.fence = s.fence) && !ioctl(fd, VS3D_WAIT, &w),
	   "guest: a rectangle is filled");
	for (y = 0; y < 480; y++)
		for (x = 0; x < 640; x++)
			wrong += vram[0x96000 / 2 + y * 640 + x] !=
				 (x >= 20 && x < 120 && y >= 10 && y < 60 ? 0x1234 : 0);
	if (wrong)
		printf("     %d wrong pixels, first word %04x\n", wrong, vram[0x96000 / 2 + 10 * 640 + 20]);
	ok(!wrong, "guest: exactly that rectangle");
	ioctl(fd, VS3D_GET_STATS, &stats);
	printf("     done by interrupt %u, timer %u, poll %u\n", stats.done_irq, stats.done_timer, stats.done_poll);
	ok(!ioctl(fd, VS3D_GUEST_FLIP, &start) && ioctl(fd, VS3D_GUEST_FLIP, &far) < 0, "guest: flip");
	guest_flips(fd, fill, s);
	guest_early_flips(fd, fill, s);
	guest_pictures(fd, card);
	guest_8bit(fd, card);
	ok(!ioctl(fd, VS3D_GUEST_MODE, &g), "guest: back to 640x480, 15 bits");
	fill[1] = 0;
	s.cmds = (unsigned long)&fill[0];
	fill[10] |= 1u << 7;
	ok(ioctl(fd, VS3D_SUBMIT, &s) < 0 && s.err_reg == BLT_DEST_XY, "guest: a blit from the CPU without its picture is refused");
	s.bytes = 0;
	ok(ioctl(fd, VS3D_SUBMIT, &s) < 0, "guest: an empty buffer is refused");
	munmap(vram, VS3D_VRAM_BYTES);
	close(fd);
	usleep(200000);
	ok(same(card, mem, bytes), "guest: 2D is back");

	/* Killed at any moment: with commands in the queue and a buffer ordered. */
	fill[1] = 0;
	fill[10] &= ~(1u << 7);
	s.bytes = sizeof(fill);
	for (x = 0, y = 1; x < 10 && y; x++) {
		pid_t child = fork();

		if (!child) {
			fd = open("/dev/vs3d", O_RDWR);
			if (fd < 0 || ioctl(fd, VS3D_GUEST_MODE, &g))
				_exit(1);
			for (;;) {
				start ^= 0x96000;
				ioctl(fd, VS3D_GUEST_FLIP, &start);
				ioctl(fd, VS3D_SUBMIT, &s);
			}
		}
		usleep(100000 + x * 1700);
		y = child > 0 && !waitpid(child, NULL, WNOHANG);
		kill(child, SIGKILL);
		waitpid(child, NULL, 0);
		usleep(200000);
		y = y && same(card, mem, bytes);
	}
	ok(y, "guest: a killed program gives the 2D picture back, 10 times");
}

static void draw(unsigned *mem, size_t bytes, unsigned seed)
{
	size_t i;

	for (i = 0; i < bytes / 4; i++)
		mem[i] = (seed + i) * 2654435761u;
}

/* VESA timings; pixclock in ps */
static const struct { int x, y, bpp, clock, l, r, t, b, h, v; } modes[] = {
	{  640,  480,  8, 39721,  40,  24, 32, 11,  96, 2 },
	{  640,  480, 16, 39721,  40,  24, 32, 11,  96, 2 },
	{  640,  480, 32, 39721,  40,  24, 32, 11,  96, 2 },
	{  800,  600,  8, 25000,  88,  40, 23,  1, 128, 4 },
	{ 1024,  768,  8, 15385, 160,  24, 29,  3, 136, 6 },
	{ 1024,  768, 16, 15385, 160,  24, 29,  3, 136, 6 },
	{  800,  600, 16, 25000,  88,  40, 23,  1, 128, 4 },
};

int main(void)
{
	const volatile unsigned *card = map_card();
	int fd = open("/dev/fb0", O_RDWR), tty = open("/dev/tty0", O_RDWR);
	struct fb_var_screeninfo v, first;
	struct fb_fix_screeninfo fix;
	unsigned *mem, i, word = 0x12345678;
	size_t bytes = 0;
	char name[80];

	if (fd < 0 || !card || ioctl(fd, FBIOGET_VSCREENINFO, &first)) {
		perror("vs3d-fbtest: /dev/fb0 or the card");
		return 1;
	}
	mem = mmap(NULL, MB2, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mem == MAP_FAILED) {
		perror("mmap");
		return 1;
	}
	usleep(200000);
	ioctl(fd, FBIOGET_FSCREENINFO, &fix);
	ok(same(card, mem, fix.line_length * first.yres), "console text is on the card");
	for (i = 0; i < fix.line_length * first.yres / 4 && !mem[i]; i++)
		;
	ok(i < fix.line_length * first.yres / 4, "the console drew something");
	ioctl(tty, KDSETMODE, KD_GRAPHICS);

	for (i = 0; i < sizeof(modes) / sizeof(*modes); i++) {
		memset(&v, 0, sizeof(v));
		v.xres = v.xres_virtual = modes[i].x;
		v.yres = v.yres_virtual = modes[i].y;
		v.bits_per_pixel = modes[i].bpp;
		if (v.bits_per_pixel == 16) {
			v.red.offset = 11; v.green.offset = 5;
			v.red.length = v.blue.length = 5; v.green.length = 6;
		} else {
			if (v.bits_per_pixel == 32) { v.red.offset = 16; v.green.offset = 8; }
			v.red.length = v.green.length = v.blue.length = 8;
		}
		v.pixclock = modes[i].clock;
		v.left_margin = modes[i].l; v.right_margin = modes[i].r;
		v.upper_margin = modes[i].t; v.lower_margin = modes[i].b;
		v.hsync_len = modes[i].h; v.vsync_len = modes[i].v;
		snprintf(name, sizeof(name), "mode %dx%d, %d bits", modes[i].x, modes[i].y, modes[i].bpp);
		if (ioctl(fd, FBIOPUT_VSCREENINFO, &v) || ioctl(fd, FBIOGET_FSCREENINFO, &fix)) {
			ok(0, name);
			continue;
		}
		bytes = fix.line_length * v.yres;
		draw(mem, bytes, i);
		usleep(300000);
		ok(bytes >= (size_t)modes[i].x * modes[i].y * modes[i].bpp / 8 && same(card, mem, bytes), name);
	}

	mem[1000] ^= ~0u;
	usleep(200000);
	ok(card[1000] == mem[1000], "one changed pixel arrives");
	ok(pwrite(fd, &word, 4, 8000) == 4 && !usleep(200000) && card[2000] == word, "write() arrives");
	ok(pwrite(fd, &word, 4, MB2) < 0, "write() after the end is refused");
	v.xres = v.xres_virtual = 1600; v.yres = v.yres_virtual = 1200;
	ok(ioctl(fd, FBIOPUT_VSCREENINFO, &v) < 0, "a mode larger than 2 MB is refused");
	v = first;
	v.bits_per_pixel = 15;
	ok(!ioctl(fd, FBIOPUT_VSCREENINFO, &v) && v.bits_per_pixel == 16 && v.green.length == 5,
	   "15 bits mean 16 bits with 1:5:5:5");
	v = first;
	v.xres = 320; v.yres = 240; v.pixclock = 79444;
	v.left_margin = 24; v.right_margin = 8; v.upper_margin = 16; v.lower_margin = 5;
	v.hsync_len = 48; v.vsync_len = 1; v.vmode = 0;
	ok(!ioctl(fd, FBIOPUT_VSCREENINFO, &v) && v.vmode & FB_VMODE_DOUBLE, "320x240 is shown with double lines");
	ioctl(fd, FBIOPUT_VSCREENINFO, &first);

	/* 2D -> 3D -> 2D: drawing goes on in memory, stays off the 3D picture, and appears after. */
	for (i = 0; i < 3; i++) {
		struct vs3d *g = vs3d_open(vs3d_config_find("ALL"));
		static unsigned short a[VS3D_WIDTH * VS3D_HEIGHT], b[VS3D_WIDTH * VS3D_HEIGHT];
		int good = g && !vs3d_begin(g) && !vs3d_end(g) && !vs3d_read(g, a);

		draw(mem, bytes, 100 + i);
		usleep(200000);
		good = good && !vs3d_read(g, b) && !memcmp(a, b, sizeof(a));
		ok(good, "3D runs, 2D does not draw over it");
		if (g)
			vs3d_close(g);
		usleep(200000);
		ok(same(card, mem, bytes), "back in 2D with everything drawn meanwhile");
	}
	guest(card, mem, bytes);
	memset(mem, 0, bytes);
	ioctl(fd, FBIOPUT_VSCREENINFO, &first);
	ioctl(tty, KDSETMODE, KD_TEXT);
	printf("VS3D-RESULT pass=%d fail=%d\n", pass, bad);
	return bad != 0;
}
