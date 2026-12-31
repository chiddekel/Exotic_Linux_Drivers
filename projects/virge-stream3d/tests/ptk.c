/* SPDX-License-Identifier: MIT
 * Host test of engine/ptk.c: the order of the faces against a depth buffer, and damaged frames.
 *	ptk [SCENE.PTK]		also writes the example scene of Potok 0.6 to this file
 *	ptk --compare SCENE.PTK PICTURE.ppm	the last frame of a stream against a picture */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/ptk.h"
#include "model.h"

typedef struct vs3d_vertex vertex;	/* the same members as struct potok_point */
static struct potok *potok;
static unsigned dw[VS3D_MAX_CMD_BYTES / 4];
static struct vs3d_cmdbuf cmd;
static unsigned char vram[VS3D_VRAM_BYTES];
static unsigned short *image = (unsigned short *)(vram + VS3D_BUF0), want[320 * 240];
static double depth[320 * 240];
static int passed, failed;

static void *opened(const struct potok_options *o) { (void)o; return &cmd; }
static void closed(void *x) { (void)x; }
static int nothing(void *x) { (void)x; return 0; }
static int links(void *x, const struct potok_link *l, int n)
{
	(void)x;
	for (; n--; l++)
		vs3d_emit(&cmd, (const vertex *)l->p, 0);
	return cmd.overflow ? -1 : 0;
}
static const struct potok_executor model = { .name = "model", .open = opened, .close = closed, .begin = nothing,
	.links = links, .commit = nothing };
const struct potok_executor potok_virge = { .name = "none" }, potok_cpu = { .name = "none" };

static void result(int ok, const char *what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	ok ? passed++ : failed++;
}

/* --- Frames */

static struct { struct ptk_header h; struct ptk_record r[PTK_RECORDS + 1]; } f;

static void begin(unsigned sequence, unsigned sky)
{
	struct ptk_header h = { PTK_MAGIC, sequence, 0, sky };

	f.h = h;
}

static void put(int op, int id, int a, int b, int c, int color)
{
	struct ptk_record r = { op, id, a, b, c, color };

	f.r[f.h.records++] = r;
}

static int send(struct ptk *p) { return ptk_frame(p, &f, PTK_BYTES(f.h.records)); }

static unsigned rgb555(unsigned c) { return (c >> 1 & 0x7fe0) | (c & 31); }

static int draw(struct ptk *p)
{
	vs3d_cmdbuf_init(&cmd, dw, sizeof(dw) / 4, 20);
	memset(image, 0xff, 2 * 320 * 240);
	if (potok_begin(potok) || ptk_draw(p, potok) || potok_commit(potok))
		return -1;
	model_run(vram, VS3D_BUF0, dw, cmd.n);
	return 0;
}

/* Every pixel by itself: the nearest face on the line of sight. close[]: another face or an edge
 * is so near that rounding decides. */
static unsigned char close_call[320 * 240];
static void reference_scene(struct ptk_record *point, struct ptk_record *face, struct ptk_record cam, unsigned sky)
{
	int i, x, y;

	for (i = 0; i < 320 * 240; i++) {
		want[i] = rgb555(sky);
		depth[i] = 1e9;
		close_call[i] = 0;
	}
	for (i = 0; i < PTK_FACES; i++) {
		const struct ptk_record *r[3] = { &point[face[i].a], &point[face[i].b], &point[face[i].c] };
		double ax, ay, az, bx, by, bz, cx, cy, cz, e[3][3];
		int k;

		if (!face[i].op)
			continue;
		ax = r[0]->a - cam.a, ay = r[0]->b - cam.b, az = r[0]->c - cam.c;
		bx = r[1]->a - cam.a, by = r[1]->b - cam.b, bz = r[1]->c - cam.c;
		cx = r[2]->a - cam.a, cy = r[2]->b - cam.b, cz = r[2]->c - cam.c;
		/* the volume between a line of sight d and each side: d . (p x q) */
#define CROSS(k, p, q) e[k][0] = p##y * q##z - p##z * q##y, e[k][1] = p##z * q##x - p##x * q##z, \
		       e[k][2] = p##x * q##y - p##y * q##x
		CROSS(0, b, c);
		CROSS(1, c, a);
		CROSS(2, a, b);
		for (y = 0; y < 240; y++)
			for (x = 0; x < 320; x++) {
				double dx = (x + 0.5 - 160) / 160, dy = (120 - y - 0.5) / 160, w[3], sum, z;
				double edge = 1e9;
				int at = y * 320 + x, inside;

				for (k = 0; k < 3; k++)
					w[k] = dx * e[k][0] + dy * e[k][1] + e[k][2];
				sum = w[0] + w[1] + w[2];
				if (fabs(sum) < 1e-9)
					continue;
				inside = (w[0] >= 0 && w[1] >= 0 && w[2] >= 0) || (w[0] <= 0 && w[1] <= 0 && w[2] <= 0);
				z = (ax * e[0][0] + ay * e[0][1] + az * e[0][2]) / sum;
				if (z < PTK_NEAR) {
					close_call[at] |= inside && z > PTK_NEAR - 0.05;
					continue;
				}
				for (k = 0; k < 3; k++) {	/* distance to the side, in pixels */
					double d = fabs(w[k]) * 160 / (hypot(e[k][0], e[k][1]) + 1e-9);

					edge = d < edge ? d : edge;
				}
				if (edge < 0.02 || z < PTK_NEAR + 0.05)
					close_call[at] |= z < depth[at] + 0.05;
				if (!inside)
					continue;
				if (fabs(z - depth[at]) < 0.05 * z / 32)
					close_call[at] = 1;
				else if (z < depth[at] && edge >= 0.02 && z >= PTK_NEAR + 0.05)
					close_call[at] = 0;
				if (z < depth[at] - 1e-9) {
					depth[at] = z;
					want[at] = rgb555(face[i].color);
				}
			}
	}
}

static double rnd(double lo, double hi) { return lo + (hi - lo) * (rand() / (double)RAND_MAX); }

#define ROUNDS 40
/* All 256 points and 512 faces: 64 bodies, each face given twice. */
static void test_full(void)
{
	static const int corner[4][3] = { { 0, 1, 2 }, { 0, 1, 3 }, { 0, 2, 3 }, { 1, 2, 3 } };
	static struct ptk_record point[PTK_POINTS], face[PTK_FACES];
	struct ptk_record cam = { PTK_CAMERA };
	struct ptk *p = ptk_open();
	struct ptk_stats st;
	int i, k, wrong = 0, bad, x, y, z;

	begin(0, 0x1084);
	put(PTK_RESET, 0, 0, 0, 0, 0);
	for (i = 0; i < 64; i++) {
		x = i % 4 * 80 - 120;
		y = i / 4 % 4 * 60 - 90;
		z = 200 + i / 16 * 90;
		for (k = 0; k < 4; k++) {
			put(PTK_POINT, 4 * i + k, x + rnd(-12, 12) + (k == 1) * 40, y + rnd(-9, 9) + (k == 2) * 32,
			    z + rnd(-12, 12) + (k == 3) * 40, 0);
			point[4 * i + k] = f.r[f.h.records - 1];
		}
	}
	for (i = 0; i < PTK_FACES; i++) {	/* each face twice: the lower number is seen */
		int body = i / 4 % 64;

		put(PTK_FACE, i, 4 * body + corner[i % 4][0], 4 * body + corner[i % 4][1], 4 * body + corner[i % 4][2],
		    (i + 1) * 2113 & 0xffff);
		face[i] = f.r[f.h.records - 1];
	}
	bad = send(p) || draw(p);
	reference_scene(point, face, cam, 0x1084);
	/* equal depth is what this scene is about, so only edges are left out */
	for (i = 0; i < 320 * 240; i++)
		if (image[i] != want[i])
			wrong++;
	ptk_stats(p, &st);
	printf("full scene: %u faces, %u pieces, %d KiB of commands, %d of 76800 pixels differ\n", st.faces, st.pieces,
	       cmd.n / 256, wrong);
	result(!bad && st.faces == PTK_FACES && wrong < 768, "a scene with all 512 faces fits into one frame");
	ptk_close(p);
}

static void test_order(void)
{
	struct ptk *p = ptk_open();
	struct ptk_stats st;
	int round, i, wrong = 0, unsure = 0, bad = 0, builds = 0, most = 0;

	for (round = 0; round < ROUNDS; round++) {
		struct ptk_record point[PTK_POINTS] = { { 0 } }, face[PTK_FACES] = { { 0 } }, cam = { PTK_CAMERA };
		int faces = 2 + round / 2, move;

		begin(rand(), rand());
		put(PTK_RESET, 0, 0, 0, 0, 0);
		for (i = 0; i < 3 * faces; i++) {	/* large triangles, most of them cut each other */
			put(PTK_POINT, i, rnd(-200, 200), rnd(-150, 150), rnd(round % 4 ? 60 : -20, 500), 0);
			point[i] = f.r[f.h.records - 1];
		}
		for (i = 0; i < faces; i++) {
			put(PTK_FACE, i, 3 * i, 3 * i + 1, 3 * i + 2, (i + 1) * 2113 & 0xffff);
			face[i] = f.r[f.h.records - 1];
		}
		bad += send(p) != 0;
		for (move = 0; move < 3; move++) {
			if (move) {	/* only the camera and a colour change: the tree must still be right */
				begin(f.h.sequence + 1, f.h.sky);
				put(PTK_CAMERA, 0, rnd(-60, 60), rnd(-60, 60), rnd(-100, 100), 0);
				cam = f.r[0];
				put(PTK_MASK, 0, 0x1234, 0, 0, 0x0ff0);
				face[0].color ^= 0x1234 & 0x0ff0;
				bad += send(p) != 0;
			}
			bad += draw(p) != 0;
			reference_scene(point, face, cam, f.h.sky);
			for (i = 0; i < 320 * 240; i++) {
				unsure += close_call[i];
				wrong += !close_call[i] && image[i] != want[i];
			}
		}
		ptk_stats(p, &st);
		most = (int)st.pieces > most ? (int)st.pieces : most;
	}
	ptk_stats(p, &st);
	builds = st.builds;
	printf("order: %d pictures, %d pixels wrong, %.2f%% too close to say; at most %d pieces\n", 3 * ROUNDS, wrong,
	       unsure / (3 * ROUNDS * 768.), most);
	result(!bad && wrong <= 3 * ROUNDS * 320 * 240 / 100000, "faces that cut each other are drawn as with a depth buffer");
	result(builds == ROUNDS, "a new camera or colour needs no sorting");

	/* two faces in one plane: the lower number wins */
	begin(0, 0);
	put(PTK_RESET, 0, 0, 0, 0, 0);
	put(PTK_POINT, 0, -50, -50, 100, 0);
	put(PTK_POINT, 1, 50, -50, 100, 0);
	put(PTK_POINT, 2, 0, 50, 100, 0);
	put(PTK_FACE, 7, 0, 1, 2, 0xf800);
	put(PTK_FACE, 3, 0, 1, 2, 0x001f);
	result(!send(p) && !draw(p) && image[120 * 320 + 160] == 31, "of two faces in one plane the first one is seen");
	ptk_close(p);
}

static void test_damage(void)
{
	struct ptk *p = ptk_open();
	static unsigned short before[320 * 240];
	static const struct ptk_record wrong[] = {
		{ PTK_POINT, 256 }, { PTK_FACE, 0, 0, 1, 255 }, { PTK_FACE, 0, -1, 1, 2 }, { PTK_FACE, 512 },
		{ PTK_ERASE, 512 }, { PTK_MASK, 9 }, { PTK_RESET }, { 99 }, { 0 },
	};
	int i, ok = 1, n;

	result(ptk_draw(p, potok) && !ptk_frame(p, "", 0) == 0, "nothing to draw before the first frame");
	begin(65535, 0x1234);
	put(PTK_CAMERA, 0, 0, 0, 0, 0);
	result(send(p) != 0, "a stream must begin with RESET");
	begin(65535, 0x1234);
	put(PTK_RESET, 0, 0, 0, 0, 0);
	put(PTK_POINT, 0, -50, -50, 100, 0);
	put(PTK_POINT, 1, 50, -50, 100, 0);
	put(PTK_POINT, 2, 0, 50, 100, 0);
	put(PTK_FACE, 0, 0, 1, 2, 0xf800);
	ok &= !send(p) && !draw(p);
	memcpy(before, image, sizeof(before));
	for (i = 0; i < (int)(sizeof(wrong) / sizeof(wrong[0])); i++) {
		begin(0, 0);		/* 65535 + 1 */
		put(PTK_POINT, 0, 0, 0, 200, 0);
		f.r[f.h.records++] = wrong[i];
		ok &= send(p) == -1;
	}
	begin(5, 0);
	put(PTK_CAMERA, 0, 1, 0, 0, 0);
	ok &= send(p) == -1;		/* wrong sequence */
	begin(0, 0);
	ok &= send(p) == -1;		/* no records */
	put(PTK_CAMERA, 0, 1, 0, 0, 0);
	for (n = 0; n < (int)PTK_BYTES(1); n++)
		ok &= ptk_frame(p, &f, n) == -1;
	f.h.magic++;
	ok &= send(p) == -1;
	f.h.records = PTK_RECORDS + 1;
	f.h.magic--;
	ok &= send(p) == -1;
	ok &= !draw(p) && !memcmp(before, image, sizeof(before));
	result(ok, "damaged frames are refused and leave the scene alone");
	begin(0, 0x1234);
	put(PTK_ERASE, 0, 0, 0, 0, 0);
	result(!send(p) && !draw(p) && image[120 * 320 + 160] == rgb555(0x1234), "the sequence goes on after them, ERASE");
	ptk_close(p);
}

/* The example of Potok 0.6: a body with four faces, then 32 frames of 12 bytes each. */
static int example(const char *path)
{
	FILE *o = fopen(path, "wb");
	int i;

	if (!o)
		return -1;
	begin(0, 0x1084);
	put(PTK_RESET, 0, 0, 0, 0, 0);
	put(PTK_POINT, 0, -100, -60, 220, 0);
	put(PTK_POINT, 1, 100, -60, 220, 0);
	put(PTK_POINT, 2, 0, 105, 300, 0);
	put(PTK_POINT, 3, 0, -15, 125, 0);
	put(PTK_FACE, 0, 0, 1, 2, 0x001f);
	put(PTK_FACE, 1, 0, 2, 3, 0x05bf);
	put(PTK_FACE, 2, 1, 2, 3, 0xfcc0);
	put(PTK_FACE, 3, 0, 1, 3, 0xf986);
	fwrite(&f, 1, PTK_BYTES(f.h.records), o);
	for (i = 1; i <= 32; i++) {
		begin(i, 0x1084);
		put(PTK_CAMERA, 0, 2 * i, 0, 0, 0);
		if (i == 16)
			put(PTK_MASK, 1, 31, 0, 0, 31);
		fwrite(&f, 1, PTK_BYTES(f.h.records), o);
	}
	return fclose(o);
}

static int compare(const char *stream, const char *picture)
{
	struct ptk *p = ptk_open();
	FILE *s = fopen(stream, "rb"), *o = fopen(picture, "rb");
	int i, k, w, h, max, differ = 0, inner = 0, n = 0;

	if (!s || !o || fscanf(o, "P6 %d %d %d", &w, &h, &max) != 3 || w != 320 || h != 240 || max != 255 || fgetc(o) < 0) {
		fprintf(stderr, "cannot read %s or %s\n", stream, picture);
		return 1;
	}
	while (fread(&f.h, sizeof(f.h), 1, s) == 1) {
		if (f.h.records > PTK_RECORDS || fread(f.r, sizeof(f.r[0]), f.h.records, s) != f.h.records || send(p))
			return 1;
		n++;
	}
	if (draw(p))
		return 1;
	for (i = 0; i < 320 * 240; i++) {
		unsigned c = 0;

		for (k = 0; k < 3; k++)
			c = c << 5 | (fgetc(o) & 255) >> 3;
		if (c == image[i])
			continue;
		differ++;
		/* Potok 0.6 rounds the corners to whole pixels and fills both edges, so pixels next to
		 * an edge may differ. Inside a face none may. */
		for (k = 0; k < 9; k++) {
			int x = i % 320 + k % 3 - 1, y = i / 320 + k / 3 - 1;

			if (x >= 0 && x < 320 && y >= 0 && y < 240 && image[y * 320 + x] != image[i])
				break;
		}
		inner += k == 9;
	}
	printf("%d frames; last picture: %d pixels differ, %d of them more than a pixel from an edge\n", n, differ, inner);
	printf("VS3D-RESULT pass=%d fail=%d\n", !inner && differ < 768, inner || differ >= 768);
	return inner || differ >= 768;
}

int main(int argc, char **argv)
{
	potok = potok_open(&model, NULL);
	if (argc == 4 && !strcmp(argv[1], "--compare"))
		return compare(argv[2], argv[3]);
	srand(1);
	test_order();
	test_full();
	test_damage();
	if (argc > 1)
		result(!example(argv[1]), argv[1]);
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed != 0;
}
