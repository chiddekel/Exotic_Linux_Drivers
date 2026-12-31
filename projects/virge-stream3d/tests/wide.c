/* SPDX-License-Identifier: MIT
 * Guest test of the wide mode: moved and enlarged pictures, the fixed lines, register delta.
 *	vs3d-widetest [DIRECTORY]
 * With DIRECTORY and the 86Box of research/148/emulator, it also makes the emulator write what
 * its monitor shows; build/scancheck compares that with the model on the development machine. */
#include <errno.h>
#include <fcntl.h>
#include <glob.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#include "../demos/scene.h"
#include "../lib/vs3d.h"
#include "../driver/vs3d_regs.h"

#define PIXELS (VS3D_WIDTH * VS3D_HEIGHT)
#define HUD 16
#define MARGIN 32

static int passed, failed;
static volatile unsigned *dump_reg;
static FILE *list;
static unsigned short normal[PIXELS], image[PIXELS], hud[VS3D_WIDTH * HUD];
static unsigned char vram[VS3D_VRAM_BYTES];

static void result(int ok, const char *name)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", name);
	fflush(stdout);
	ok ? passed++ : failed++;
}

static void map_dump(void)
{
	glob_t g;
	unsigned i;

	if (glob("/sys/bus/pci/devices/*", 0, NULL, &g))
		return;
	for (i = 0; i < g.gl_pathc; i++) {
		char path[256], id[16] = "";
		FILE *f;
		int fd;
		void *p;

		snprintf(path, sizeof(path), "%s/device", g.gl_pathv[i]);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (!fgets(id, sizeof(id), f))
			id[0] = 0;
		fclose(f);
		if (strncmp(id, "0x5631", 6))
			continue;
		snprintf(path, sizeof(path), "%s/resource0", g.gl_pathv[i]);
		fd = open(path, O_RDWR | O_SYNC);
		p = fd < 0 ? MAP_FAILED : mmap(NULL, 0x1000, PROT_READ | PROT_WRITE, MAP_SHARED, fd, MM_OFFSET + 0x8000);
		if (p != MAP_FAILED)
			dump_reg = (volatile unsigned *)p + 0x5f4 / 4;
	}
}

/* The same picture in each frame, so that both buffers have it. */
static int draw(struct vs3d *g, struct scene *s)
{
	return vs3d_begin(g) || scene_draw(s, g, 40) || vs3d_end(g);
}

static int read_vram(struct vs3d *g)
{
	struct vs3d_readback r = { (unsigned long)vram };

	return ioctl(vs3d_fd(g), VS3D_READBACK, &r);
}

static int hud_there(int zoom)
{
	int y, ok = 1, b;

	for (b = 0; b <= zoom; b++)
		for (y = 0; y < HUD; y++) {
			unsigned at = zoom ? (b ? VS3D_BUF1 : VS3D_BUF0) + (240 - HUD + y) * (640 + 4 * MARGIN) + 2 * MARGIN :
				      y * (640 + 4 * MARGIN);

			ok &= !memcmp(vram + at, hud + y * VS3D_WIDTH, VS3D_PITCH);
		}
	return ok;
}

static void compare(unsigned *differ, unsigned *far)
{
	int i, shift;

	for (i = 0; i < PIXELS - VS3D_WIDTH * HUD; i++) {
		int most = 0;

		for (shift = 0; shift < 15; shift += 5) {
			int d = abs((image[i] >> shift & 31) - (normal[i] >> shift & 31));

			most = d > most ? d : most;
		}
		*differ += most > 0;
		*far += most > 1;
	}
}

static void test_mode(struct vs3d *g, struct scene *s, int zoom, const char *dir)
{
	/* pan, change of it, columns less, change of it */
	static const double view[][4] = {
		{ 0 }, { 2 }, { -6 }, { 31 }, { 1 }, { 3, 0, 5 }, { -9.5, 0, 24 }, { 0, 0, 80 },
		{ -8, 2.5 }, { 0, -1, 0, 3 },
	};
	static int tag;
	struct vs3d_stats st;
	struct vs3d_counters n;
	char path[256];
	unsigned i, bad = 0, moves = 0, differ = 0, far = 0;
	FILE *f;

	printf("-- %s\n", zoom ? "Streams Processor" : "CRTC");
	if (vs3d_wide(g, MARGIN, HUD, zoom) || vs3d_hud(g, hud)) {
		result(0, "wide mode");
		return;
	}
	vs3d_pace(g, 2);
	ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
	for (i = 0; i < sizeof(view) / sizeof(view[0]); i++) {
		int moving = view[i][1] || view[i][3];

		if (draw(g, s) || vs3d_finish(g)) {
			bad++;
			break;
		}
		if (moving && dir && dump_reg) {
			usleep(100000);
			*dump_reg = tag << 8 | 16;
		}
		bad += vs3d_motion(g, view[i][0], view[i][1], view[i][2], view[i][3]) || draw(g, s) || vs3d_finish(g);
		bad += vs3d_read(g, image);
		compare(&differ, &far);
		usleep(100000);
		if (dir && dump_reg && !moving)
			*dump_reg = tag << 8 | 2;
		if (list)
			fprintf(list, "%d %d %d %d %g %g %g %g\n", tag, MARGIN, HUD, zoom, view[i][0], view[i][1],
				view[i][2], view[i][3]);
		tag++;
		usleep(500000);
		moves += moving;
	}
	/* Triangles are cut at other edges, so start values are rounded differently. */
	printf("     compared with the normal mode: %u pixels differ, %u of them by more than one step\n", differ, far);
	result(!bad && differ <= PIXELS * i / 200 && far <= PIXELS * i / 300,
	       "the screen part of the wide picture is the normal picture");
	ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
	printf("     %u views written for %u moving pictures\n", st.views, moves);
	result(st.views == moves * VS3D_MAX_PACE, "a moving picture gets one new view for each of 8 retraces");
	result(!vs3d_read(g, image) && !memcmp(image + PIXELS - VS3D_WIDTH * HUD, hud, sizeof(hud)) &&
	       !read_vram(g) && hud_there(zoom), "drawing leaves the fixed lines alone");
	if (dir) {
		snprintf(path, sizeof(path), "%s/vram%d.bin", dir, zoom);
		f = fopen(path, "wb");
		if (!f || fwrite(vram, 1, VS3D_VRAM_BYTES, f) != VS3D_VRAM_BYTES || fclose(f))
			result(0, "save the video memory");
	}

	/* The clock must hold its pace while pictures move. */
	vs3d_counters(g, &n);
	for (i = bad = 0; i < 60 && !bad; i++)
		bad = vs3d_motion(g, 0, i & 8 ? 3 : -3, 0, 1.5) || draw(g, s);
	bad += vs3d_finish(g);
	vs3d_counters(g, &n);
	ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
	printf("     60 frames, %u seen on the screen, %u late, %u views, %u resets\n", n.shown, n.late, st.views, st.resets);
	result(!bad && n.frames == 60 && !st.resets && st.views >= 40, "frames and moving pictures together");
}

static void test_errors(struct vs3d *g)
{
	static const struct vs3d_wide wrong[] = { { 36 }, { 6 }, { 0, 81 }, { 0, 0, 2 }, { 0, 0, 0, 1 } };
	struct vs3d_motion m = { 0 };
	unsigned i, ok = 1;

	for (i = 0; i < sizeof(wrong) / sizeof(wrong[0]); i++)
		ok &= ioctl(vs3d_fd(g), VS3D_WIDE_MODE, &wrong[i]) == -1 && errno == EINVAL;
	result(ok, "wrong wide modes are refused");
	m.fence = 123456;
	ok = ioctl(vs3d_fd(g), VS3D_MOTION, &m) == -1 && errno == EINVAL;
	m.fence = 0;
	m.pan_step = 1 << 30;
	ok &= ioctl(vs3d_fd(g), VS3D_MOTION, &m) == -1 && errno == EINVAL;
	m.pan_step = (int)0x80000000;
	ok &= ioctl(vs3d_fd(g), VS3D_MOTION, &m) == -1 && errno == EINVAL;
	result(ok, "wrong motions are refused");
}

/* All frames of a scene, complete and with VS3D_SUBMIT_DELTA. */
static void test_delta(struct vs3d *g, struct scene *s, const char *config)
{
	struct vs3d_stats st;
	int f, same = 0;
	unsigned long long bytes = 0, skipped = 0;

	if (vs3d_configure(g, vs3d_config_find(config))) {
		result(0, config);
		return;
	}
	ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
	for (f = 0; f < 12; f++) {
		vs3d_delta(g, 0);
		if (vs3d_begin(g) || scene_draw(s, g, 13 * f) || vs3d_end(g) || vs3d_read(g, normal))
			break;
		ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
		if (st.reg_skipped)
			break;
		vs3d_delta(g, 1);
		if (vs3d_begin(g) || scene_draw(s, g, 13 * f) || vs3d_end(g) || vs3d_read(g, image))
			break;
		ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
		bytes += st.cmd_bytes;
		skipped += st.reg_skipped;
		same += !memcmp(normal, image, sizeof(image));
	}
	vs3d_delta(g, 0);
	printf("     %s: %d of 12 frames equal, %.1f%% of the dwords not written\n", config, same,
	       bytes ? 400. * skipped / bytes : 0);
	result(same == 12 && skipped, "register delta draws the same bytes");
}

int main(int argc, char **argv)
{
	const char *dir = argc > 1 ? argv[1] : NULL;
	struct vs3d *g = vs3d_open(vs3d_config_find("ALL+clock"));
	struct scene s;
	char path[256];
	int i;

	if (!g || scene_open(&s, g, "medium")) {
		result(0, "open the card");
		printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
		return 1;
	}
	for (i = 0; i < VS3D_WIDTH * HUD; i++)
		hud[i] = i / VS3D_WIDTH << 10 | (i % 32) << 5 | (i % VS3D_WIDTH / 10);
	if (dir) {
		map_dump();
		snprintf(path, sizeof(path), "%s/views.txt", dir);
		list = fopen(path, "w");
		if (!dump_reg || !list)
			result(0, "map the test register of the emulator");
	}
	if (draw(g, &s) || vs3d_read(g, normal))
		result(0, "the normal picture");
	test_errors(g);
	test_mode(g, &s, 0, dir);
	test_mode(g, &s, 1, dir);
	if (list)
		fclose(list);
	result(!vs3d_wide(g, 0, 0, 0) && !draw(g, &s) && !vs3d_read(g, image) && !memcmp(image, normal, sizeof(image)),
	       "the normal mode is back");
	test_delta(g, &s, "BASE");
	test_delta(g, &s, "+3");
	vs3d_close(g);
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
