/* SPDX-License-Identifier: MIT
 * Runs a game without a person and measures what reaches the screen (/dev/fb0).
 *	gameprobe NAME SECONDS "KEYS" COMMAND...
 * KEYS: "12:enter 14:down+enter ..." = at second 12 press Enter. Pictures: NAME-SS.ppm.
 *
 * While a program shows its own pictures through /dev/vs3d, the lines are read from the video memory
 * at the address that the card displays. Only then /dev/fb0 does not change.
 *
 * GAMEPROBE=keys only presses the keys: reading the lines takes a part of the CPU from the game.
 *
 * A picture is counted per line: each of 24 single lines counts how often it changes, and the
 * line that changes most often gives the pictures per second. So a picture that is drawn in
 * pieces is counted once. Two equal pictures in a row are not seen. */
#include <fcntl.h>
#include <glob.h>
#include <linux/fb.h>
#include <linux/uinput.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/io.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { LINES = 24, WINDOW = 5 };

static const struct { const char *name; int code; } keys[] = {
	{ "enter", KEY_ENTER }, { "esc", KEY_ESC }, { "space", KEY_SPACE }, { "up", KEY_UP },
	{ "down", KEY_DOWN }, { "left", KEY_LEFT }, { "right", KEY_RIGHT }, { "ctrl", KEY_LEFTCTRL },
	{ "alt", KEY_LEFTALT }, { "shift", KEY_LEFTSHIFT }, { "tab", KEY_TAB }, { "kpenter", KEY_KPENTER },
	{ "f1", KEY_F1 }, { "f2", KEY_F2 }, { "f3", KEY_F3 }, { "f4", KEY_F4 }, { "f5", KEY_F5 }, { "f10", KEY_F10 },
	{ "a", KEY_A }, { "b", KEY_B }, { "c", KEY_C }, { "d", KEY_D }, { "e", KEY_E }, { "f", KEY_F },
	{ "g", KEY_G }, { "h", KEY_H }, { "i", KEY_I }, { "j", KEY_J }, { "k", KEY_K }, { "l", KEY_L },
	{ "m", KEY_M }, { "n", KEY_N }, { "o", KEY_O }, { "p", KEY_P }, { "q", KEY_Q }, { "r", KEY_R },
	{ "s", KEY_S }, { "t", KEY_T }, { "u", KEY_U }, { "v", KEY_V }, { "w", KEY_W }, { "x", KEY_X },
	{ "y", KEY_Y }, { "z", KEY_Z }, { "0", KEY_0 }, { "1", KEY_1 }, { "2", KEY_2 }, { "3", KEY_3 },
	{ "4", KEY_4 }, { "5", KEY_5 }, { "6", KEY_6 }, { "7", KEY_7 }, { "8", KEY_8 }, { "9", KEY_9 },
};

static double now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec / 1e9;
}

static int keyboard(void)
{
	struct uinput_user_dev dev = { .name = "gameprobe" };
	int fd = open("/dev/uinput", O_WRONLY), i;

	if (fd < 0)
		return -1;
	dev.id.bustype = BUS_VIRTUAL;
	ioctl(fd, UI_SET_EVBIT, EV_KEY);
	for (i = 1; i < 128; i++)	/* a whole keyboard, or X does not take it for one */
		ioctl(fd, UI_SET_KEYBIT, i);
	if (write(fd, &dev, sizeof(dev)) != sizeof(dev) || ioctl(fd, UI_DEV_CREATE))
		return -1;
	return fd;
}

static void key(int fd, int code, int down)
{
	struct input_event e[2] = { { .type = EV_KEY, .code = code, .value = down },
				    { .type = EV_SYN, .code = SYN_REPORT } };

	/* Linux 3.2 takes one event for each write */
	if (write(fd, &e[0], sizeof(e[0])) != sizeof(e[0]) || write(fd, &e[1], sizeof(e[1])) != sizeof(e[1]))
		perror("uinput");
}

/* "SECOND:KEY+KEY"; each key is held for 0.1 s. "!KEY" goes down and stays, "~KEY" lets it go. */
static void press(int fd, const char *s)
{
	unsigned i;
	size_t n;

	for (; *s; s += n + (s[n] == '+')) {
		char how = *s == '!' || *s == '~' ? *s++ : 0;

		n = strcspn(s, "+");
		for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++)
			if (strlen(keys[i].name) == n && !strncmp(keys[i].name, s, n)) {
				if (how) {
					key(fd, keys[i].code, how == '!');
					continue;
				}
				key(fd, keys[i].code, 1);
				usleep(100000);
				key(fd, keys[i].code, 0);
				usleep(100000);
			}
	}
}

static void busy(unsigned long long *work, unsigned long long *all)
{
	unsigned long long v[8] = { 0 };
	FILE *f = fopen("/proc/stat", "r");
	int i;

	if (!f || fscanf(f, "cpu %llu %llu %llu %llu %llu %llu %llu %llu", v, v + 1, v + 2, v + 3,
			 v + 4, v + 5, v + 6, v + 7) != 8)
		v[3] = 1;
	if (f)
		fclose(f);
	for (*all = i = 0; i < 8; i++)
		*all += v[i];
	*work = *all - v[3] - v[4];
}

static void picture(const char *name, int second, const unsigned char *fb,
		    const struct fb_var_screeninfo *v, const struct fb_fix_screeninfo *x, int fbfd)
{
	unsigned short r[256], g[256], b[256];
	struct fb_cmap map = { 0, 256, r, g, b, NULL };
	unsigned step = v->xres > 400 ? 2 : 1, px, py;
	char file[100];
	FILE *f;

	memset(r, 0, sizeof(r)); memset(g, 0, sizeof(g)); memset(b, 0, sizeof(b));
	if (fbfd < 0) {
		outb(0, 0x3c7);
		for (px = 0; px < 256; px++) {
			r[px] = inb(0x3c9) << 10;
			g[px] = inb(0x3c9) << 10;
			b[px] = inb(0x3c9) << 10;
		}
	} else if (v->bits_per_pixel == 8) {
		ioctl(fbfd, FBIOGETCMAP, &map);
	}
	snprintf(file, sizeof(file), "%s-%02d.ppm", name, second);
	f = fopen(file, "wb");
	if (!f)
		return;
	fprintf(f, "P6\n%u %u\n255\n", v->xres / step, v->yres / step);
	for (py = 0; py < v->yres / step; py++)
		for (px = 0; px < v->xres / step; px++) {
			const unsigned char *p = fb + py * step * x->line_length +
						 px * step * v->bits_per_pixel / 8;
			unsigned c = v->bits_per_pixel == 8 ? *p : v->bits_per_pixel == 16 ?
				     *(const unsigned short *)p : *(const unsigned *)p;

			if (v->bits_per_pixel == 8) {
				fputc(r[c] >> 8, f); fputc(g[c] >> 8, f); fputc(b[c] >> 8, f);
			} else {
				fputc((c >> v->red.offset << (8 - v->red.length)) & 255, f);
				fputc((c >> v->green.offset << (8 - v->green.length)) & 255, f);
				fputc((c >> v->blue.offset << (8 - v->blue.length)) & 255, f);
			}
		}
	fclose(f);
}

static const unsigned char *vram;

static unsigned crtc(unsigned i)
{
	outb(i, 0x3d4);		/* the driver restores this index when it interrupts us */
	return inb(0x3d5);
}

/* Is the card in an 8 bit mode that is not the one of /dev/fb0? Then *v and *x describe it. */
static const unsigned char *card_mode(struct fb_var_screeninfo *v, struct fb_fix_screeninfo *x)
{
	unsigned start = (crtc(0x69) & 0x1f) << 18 | crtc(0x0c) << 10 | crtc(0x0d) << 2;
	unsigned pitch = ((crtc(0x51) & 0x30) << 4 | crtc(0x13)) * 8, width = (crtc(1) + 1) * 8;

	if (!vram || crtc(0x67) >> 4 || v->bits_per_pixel == 8 || !pitch || start > x->smem_len / 2)
		return NULL;
	v->xres = width;
	v->yres = width * 3 / 4;
	v->bits_per_pixel = 8;
	x->line_length = pitch;
	return vram + start;
}

static void map_card(void)
{
	char path[300], id[16];
	unsigned i;
	glob_t g;
	FILE *f;

	glob("/sys/bus/pci/devices/*", 0, NULL, &g);
	for (i = 0; i < g.gl_pathc && !vram; i++) {
		snprintf(path, sizeof(path), "%s/vendor", g.gl_pathv[i]);
		f = fopen(path, "r");
		if (f && fgets(id, sizeof(id), f) && !strncmp(id, "0x5333", 6)) {
			snprintf(path, sizeof(path), "%s/resource0", g.gl_pathv[i]);
			vram = mmap(NULL, 0x200000, PROT_READ, MAP_SHARED, open(path, O_RDWR), 0);
			if (vram == MAP_FAILED)
				vram = NULL;
		}
		if (f)
			fclose(f);
	}
	if (iopl(3))
		vram = NULL;
}

int main(int argc, char **argv)
{
	unsigned long long work0, all0, work1, all1;
	unsigned last[LINES] = { 0 }, count[LINES] = { 0 }, samples = 0, i;
	struct fb_var_screeninfo v;
	struct fb_fix_screeninfo x;
	int fb = open("/dev/fb0", O_RDWR), kb = keyboard(), window = 0, status = 0, keys_only;
	const unsigned char *mem, *shown;
	unsigned lines;
	double begin, t, since, limit;
	char *plan, *next;
	pid_t child;

	keys_only = getenv("GAMEPROBE") && !strcmp(getenv("GAMEPROBE"), "keys");
	if (argc < 5 || fb < 0 || ioctl(fb, FBIOGET_FSCREENINFO, &x))
		return 2;
	mem = mmap(NULL, x.smem_len, PROT_READ, MAP_SHARED, fb, 0);
	if (mem == MAP_FAILED)
		return 2;
	map_card();
	if (kb < 0)
		puts("no keyboard: modprobe uinput");
	limit = atof(argv[2]);
	plan = strdup(argv[3]);
	next = strtok(plan, " ");
	child = fork();
	if (!child) {
		iopl(0);	/* map_card() raised it; DOSEMU needs cli, sti, in and out to fault */
		setsid();
		execvp(argv[4], argv + 4);
		_exit(127);
	}
	setpriority(PRIO_PROCESS, 0, -15);
	begin = since = now();
	busy(&work0, &all0);
	while ((t = now()) - begin < limit && !waitpid(child, &status, WNOHANG)) {
		struct timespec nap = { 0, 5000000 };

		if (keys_only) {
			if (next && t - begin >= atof(next)) {
				if (strchr(next, ':') && kb >= 0)
					press(kb, strchr(next, ':') + 1);
				next = strtok(NULL, " ");
			}
			nap.tv_nsec = 100000000;
			nanosleep(&nap, NULL);
			continue;
		}
		if (ioctl(fb, FBIOGET_VSCREENINFO, &v) || ioctl(fb, FBIOGET_FSCREENINFO, &x))
			break;
		shown = card_mode(&v, &x);
		lines = shown ? LINES / 3 : LINES;	/* reading the card is slow */
		if (!shown)
			shown = mem;
		for (i = 0; i < lines; i++) {
			const unsigned *p = (const void *)(shown + (v.yres * (2 * i + 1) / (2 * lines)) * x.line_length);
			unsigned h = 0, k;

			for (k = 0; k < x.line_length / 4; k++)
				h = (h << 5 | h >> 27) ^ p[k];
			count[i] += h != last[i];
			last[i] = h;
		}
		samples++;
		if (t - since >= WINDOW) {
			unsigned most = 0;

			for (i = 0; i < LINES; i++)
				most = count[i] > most ? count[i] : most;
			busy(&work1, &all1);
			printf("PROBE %s %3d-%3d s  %4ux%-4ux%-2u  %5.1f pictures/s  CPU %3.0f%%  (%.0f samples/s)\n",
			       argv[1], window * WINDOW, (window + 1) * WINDOW, v.xres, v.yres, v.bits_per_pixel,
			       most / (t - since), 100.0 * (work1 - work0) / (all1 - all0 ? all1 - all0 : 1),
			       samples / (t - since));
			fflush(stdout);
			if (++window % 2 == 0)
				picture(argv[1], window * WINDOW, shown, &v, &x, shown == mem ? fb : -1);
			memset(count, 0, sizeof(count));
			samples = 0;
			since = now();
			busy(&work0, &all0);
		}
		if (next && t - begin >= atof(next)) {
			if (strchr(next, ':') && kb >= 0)
				press(kb, strchr(next, ':') + 1);
			next = strtok(NULL, " ");
		}
		nanosleep(&nap, NULL);
	}
	if (now() - begin < limit) {
		printf("PROBE %s ended by itself after %.0f s, status %#x\n", argv[1], now() - begin, status);
	} else {
		/* the whole group: the command is often only a script around the game */
		kill(-child, SIGTERM);
		for (i = 0; i < 80 && !kill(-child, 0); i++) {
			waitpid(child, &status, WNOHANG);
			usleep(100000);
		}
		if (i == 80) {
			printf("PROBE %s had to be killed\n", argv[1]);
			kill(-child, SIGKILL);
			sleep(1);
		}
	}
	return 0;
}
