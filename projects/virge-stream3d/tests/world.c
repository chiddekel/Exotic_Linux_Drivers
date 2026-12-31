/* SPDX-License-Identifier: MIT
 * Host tests of the engine: world file, visibility, streaming, drawing order, game rules.
 *	world build/level01.v3d
 * Potok runs on an executor that paints the number of the texture instead of its texels. */
#include <fcntl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "model.h"
#include "../demos/game.h"
#include "../driver/vs3d_core.h"

static int passed, failed;
#define CHECK(cond, ...) do { \
	if (cond) passed++; \
	else { failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); puts(""); } \
} while (0)

/* --- An executor for Potok */

static struct potok *potok;
static const unsigned short *pixels[POTOK_FORMS];
static int textures, resident[POTOK_FORMS], seen[POTOK_FORMS], distinct, sent, paint;
static int early = 1;	/* potok_expect() sends forms, as the way ALL+p */
static unsigned char vram[VS3D_VRAM_BYTES];
static unsigned dw[VS3D_MAX_CMD_BYTES / 4];
static struct vs3d_cmdbuf cmd;
static char *file;
static long file_size;

static void *opened(const struct potok_options *o) { (void)o; return &cmd; }
static void closed(void *x) { (void)x; }
static int form(void *x, const unsigned short *p)
{
	(void)x;
	pixels[textures] = p;
	return textures < POTOK_FORMS ? textures++ : -1;
}
static void changed(void *x, int tex) { (void)x; resident[tex] = 0; }
static int ready(void *x, int tex) { (void)x; return resident[tex]; }
static int expect(void *x, const int *tex, int n)
{
	(void)x;
	while (early && n--) {
		sent++;
		resident[tex[n]] = 1;
	}
	return 0;
}

static const struct v3d_header *head(void) { return (void *)file; }
static struct v3d_sector *sectors(void) { return (void *)(file + sizeof(struct v3d_header)); }
static struct v3d_texture *table(void) { return (void *)(sectors() + head()->sectors); }
static unsigned char *cells(void) { return (void *)(table() + head()->textures); }
static int is_wall(int x, int z) { return cells()[z * head()->width + x]; }

/* Which texture of the world a page holds now: 1 and up. */
static int identify(const unsigned short *p)
{
	int i;

	for (i = 0; i < head()->textures; i++)
		if (!memcmp(p, file + table()[i].pixels.offset, 512) &&
		    !memcmp(p, file + table()[i].pixels.offset, V3D_PAGE))
			return i + 1;
	return -1;
}

static int triangle(const struct potok_point v[3], int id)
{
	struct vs3d_vertex t[3];
	int i;

	for (i = 0; i < 3; i++) {
		if (!(v[i].r >= 0 && v[i].r <= 255 && v[i].g >= 0 && v[i].g <= 255 && v[i].b >= 0 &&
		      v[i].b <= 255))
			CHECK(0, "a colour is out of range");
		t[i].x = v[i].x, t[i].y = v[i].y;
		t[i].u = v[i].u, t[i].v = v[i].v;
		t[i].r = (id >> 10 & 31) * 8 + 4;
		t[i].g = (id >> 5 & 31) * 8 + 4;
		t[i].b = (id & 31) * 8 + 4;
	}
	if (paint)
		vs3d_emit(&cmd, t, 0);
	return cmd.overflow ? -1 : 0;
}
static int links(void *x, const struct potok_link *l, int n)
{
	int bad = 0;

	(void)x;
	for (; n--; l++) {
		int tex = l->form;

		if (l->law == POTOK_COLOR) {
			bad |= triangle(l->p, 0);
			continue;
		}
		if (l->law != POTOK_LIGHT)
			CHECK(0, "a form without light");
		if (!seen[tex]) {
			sent += !resident[tex];
			resident[tex] = 1;
			seen[tex] = paint ? identify(pixels[tex]) : 1;
			if (seen[tex] < 0)
				CHECK(0, "a page with unknown content is drawn");
			distinct++;
		}
		bad |= triangle(l->p, seen[tex]);
	}
	return bad;
}
static int begin(void *x) { (void)x; return 0; }

static const struct potok_executor model = { .name = "model", .open = opened, .close = closed, .form = form,
	.changed = changed, .ready = ready, .expect = expect, .begin = begin, .links = links, .commit = begin };
const struct potok_executor potok_virge = { .name = "none" }, potok_cpu = { .name = "none" };

/* One frame into `image`: texture numbers, 0 for a plain colour, 0x8000 for nothing. */
static unsigned short *image = (unsigned short *)(vram + VS3D_BUF0);
static int frame(struct world *w, const struct world_camera *cam, const struct world_object *o, int n)
{
	struct vs3d_check ck;
	int i;

	memset(seen, 0, sizeof(seen));
	distinct = sent = 0;
	vs3d_cmdbuf_init(&cmd, dw, sizeof(dw) / 4, 20);
	if (world_tick(w, cam) || potok_begin(potok) || world_draw(w, o, n) || potok_commit(potok))
		return -1;
	if (!paint)
		return 0;
	for (i = 0; i < 320 * 240; i++)
		image[i] = 0x8000;
	CHECK(!vs3d_validate(dw, cmd.n, &ck), "the driver would refuse the frame: %u", ck.code);
	model_run(vram, VS3D_BUF0, dw, cmd.n);
	return 0;
}

static struct world *open_world(const char *path, int pages, int disk_ms, int wait)
{
	struct world_config c = { .pages = pages, .disk_ms = disk_ms, .wait = wait };

	textures = 0;
	memset(resident, 0, sizeof(resident));
	if (potok)
		potok_close(potok);
	potok = potok_open(&model, NULL);
	return world_open(potok, path, &c);
}

/* --- An independent answer: follow the line of sight through the grid. Returns the texture. */
static int look(const struct world_camera *cam, double px, double py, double *edge)
{
	double sx = (px - 160) / 200, up = (120 - py) / 200;
	double dx = sx * cos(cam->yaw) + sin(cam->yaw), dz = cos(cam->yaw) - sx * sin(cam->yaw);
	double t = 0, fx, fz, plane = up > 0 ? (V3D_CELL - cam->y) / up : up < 0 ? -cam->y / up : 1e9;
	int x = floor(cam->x / V3D_CELL), z = floor(cam->z / V3D_CELL), kind;

	for (;;) {
		double tx = dx ? ((x + (dx > 0)) * V3D_CELL - cam->x) / dx : 1e9;
		double tz = dz ? ((z + (dz > 0)) * V3D_CELL - cam->z) / dz : 1e9;
		int nx = x, nz = z;

		t = tx < tz ? tx : tz;
		if (tx < tz)
			nx += dx > 0 ? 1 : -1;
		else
			nz += dz > 0 ? 1 : -1;
		if (t > plane || is_wall(nx, nz)) {
			kind = t > plane ? up > 0 ? 2 : 1 : 0;
			break;
		}
		x = nx;
		z = nz;
	}
	if (t > plane)
		t = plane;
	/* near an edge of the grid the neighbour is as good */
	fx = remainder(cam->x + t * dx, V3D_CELL);
	fz = remainder(cam->z + t * dz, V3D_CELL);
	*edge = fmin(kind ? fmin(fabs(fx), fabs(fz)) : fmax(fabs(fx), fabs(fz)),
		     fmin(fabs(cam->y + t * up), fabs(V3D_CELL - cam->y - t * up)) + (kind ? 1 : 0)) / t;
	return (z / V3D_SECTOR * (head()->width / V3D_SECTOR) + x / V3D_SECTOR) * 3 + kind + 1;
}

static double rnd(double lo, double hi) { return lo + (hi - lo) * (rand() / (double)RAND_MAX); }

static struct world_camera somewhere(void)
{
	struct world_camera c = { 0, 1.1, 0, rnd(0, 2 * M_PI) };
	int i, near;

	do {	/* a player keeps this distance from walls, too */
		c.x = rnd(1, head()->width * V3D_CELL - 1);
		c.z = rnd(1, head()->height * V3D_CELL - 1);
		for (i = near = 0; i < 4; i++)
			near |= is_wall((c.x + (i & 1 ? 0.3 : -0.3)) / V3D_CELL,
					(c.z + (i & 2 ? 0.3 : -0.3)) / V3D_CELL);
	} while (near);
	return c;
}

static void test_visibility(void)
{
	const unsigned char *pvs = cells() + head()->width * head()->height;
	int i, bad = 0, across = head()->width / V3D_SECTOR, row = (head()->sectors + 7) / 8, far = 0;

	for (i = 0; i < 300000; i++) {
		struct world_camera c = somewhere();
		int from = (int)(c.z / 8) * across + (int)(c.x / 8), to;
		double dx = sin(c.yaw), dz = cos(c.yaw), t;

		for (t = 0; !is_wall((c.x + t * dx) / V3D_CELL, (c.z + t * dz) / V3D_CELL); t += 0.02) {
			to = (int)((c.z + t * dz) / 8) * across + (int)((c.x + t * dx) / 8);
			bad += !(pvs[from * row + to / 8] >> to % 8 & 1);
			bad += !(pvs[to * row + from / 8] >> from % 8 & 1);
		}
		far += t > 16;
	}
	CHECK(!bad && far > 1000, "%d times a visible sector is missing, %d long lines", bad, far);
}

static void test_picture(const char *path)
{
	struct world *w = open_world(path, 200, 0, 1);
	struct world_stats n;
	int i, x, y, holes = 0, wrong = 0, plain = 0, tested = 0, most = 0, over = 0;

	CHECK(w, "the world does not open");
	if (!w)
		return;
	for (i = 0; i < 250; i++) {
		struct world_camera c = somewhere();
		int k;

		for (k = 0; k < 7; k++)		/* until all textures are on the card */
			if (frame(w, &c, NULL, 0))
				CHECK(0, "frame %d fails", i);
			else
				over += sent > 4 || distinct > POTOK_TOGETHER;
		world_stats(w, &n);
		most = (int)n.quads > most ? (int)n.quads : most;
		for (y = 0; y < 240; y++)
			for (x = 0; x < 320; x++) {
				unsigned got = image[y * 320 + x];
				double edge;
				int want = look(&c, x + 0.5, y + 0.5, &edge);

				holes += got == 0x8000;
				if (got == 0x8000 || edge < 0.02)
					continue;
				tested++;
				plain += !got;
				wrong += got && (int)got != want;
			}
	}
	printf("pictures: %d pixels, %d wrong, %d holes, %d in plain colour; at most %d quads\n", tested,
	       wrong, holes, plain, most);
	CHECK(tested > 10000000 && !wrong, "wrong surface in %d pixels", wrong);
	CHECK(holes < 250, "%d pixels are not drawn", holes);
	CHECK(plain < tested / 20, "too many plain pixels: %d", plain);
	CHECK(!over, "%d frames over the limits of uploads or textures", over);
	world_close(w);
}

static void test_streaming(const char *path)
{
	struct world *w = open_world(path, 40, 3, 0);
	struct world_stats n;
	struct world_camera c;
	unsigned loads = 0, evictions = 0, plain = 0, last = 1;
	struct game s;
	int i, bad = 0;

	CHECK(w, "the world does not open");
	if (!w)
		return;
	game_start(&s, w);
	c = s.cam;
	CHECK(!frame(w, &c, NULL, 0) && !distinct, "the first frame does not wait for the disk");
	paint = 0;
	for (i = 0; i < 3000; i++) {
		game_auto(&s, 0.05);
		bad += frame(w, &s.cam, s.left, s.crystals) != 0;
		world_stats(w, &n);
		loads += n.loads;
		evictions += n.evictions;
		plain += n.plain > 0;
		bad += n.pages > 40 || n.errors;
		usleep(200);
	}
	for (i = 0; i < 1000 && last; i++) {
		usleep(1000);
		bad += frame(w, &s.cam, NULL, 0) != 0;
		world_stats(w, &n);
		last = n.plain;
	}
	paint = 1;
	printf("streaming: %u loads, %u evictions, %u frames with a plain colour\n", loads, evictions, plain);
	CHECK(!bad && loads > 100 && evictions > 50 && plain, "streaming with 40 pages");
	CHECK(!last, "the textures never arrive");
	world_close(w);
}

static void test_game(const char *path)
{
	struct world *w = open_world(path, 96, 0, 1);
	struct game s;
	int i, inside = 0;

	game_start(&s, w);
	CHECK(s.crystals == head()->objects && s.crystals > 0, "crystals");
	for (i = 0; i < 20000 && s.crystals; i++) {
		game_auto(&s, 0.04);
		inside += is_wall(s.cam.x / V3D_CELL, s.cam.z / V3D_CELL);
	}
	printf("game: all crystals after %.0f s\n", s.time);
	CHECK(!s.crystals && !inside, "%d crystals cannot be reached", s.crystals);
	for (i = 0; i < 200000; i++) {
		if (!(i % 50))
			s.cam.yaw = rnd(0, 6);
		game_step(&s, rnd(0, 0.5), 1, rnd(-1, 1), 0);
		inside += is_wall(s.cam.x / V3D_CELL, s.cam.z / V3D_CELL);
	}
	CHECK(!inside, "the player is inside a wall");
	world_close(w);
}

static void save(const char *path, const char *data, long size)
{
	FILE *f = fopen(path, "wb");

	if (!f || fwrite(data, 1, size, f) != (size_t)size || fclose(f)) {
		perror(path);
		exit(1);
	}
}

/* Damaged files are refused or drawn without the damaged part, but never harmful. */
static void test_damage(const char *path)
{
	char *copy = malloc(file_size), name[512];
	struct v3d_header *h = (void *)copy;
	long small = table()[0].pixels.offset + V3D_PAGE;
	struct world_stats n;
	struct world *w;
	struct world_camera c;
	int i, k, opened = 0, out = dup(2);

	snprintf(name, sizeof(name), "%s.damaged", path);
	freopen("/dev/null", "w", stderr);
	memcpy(copy, file, file_size);
	copy[sizeof(*h) + 100] ^= 1;
	save(name, copy, file_size);
	CHECK(!open_world(name, 40, 0, 1), "damaged tables are accepted");
	save(name, file, file_size - 1);
	CHECK(!open_world(name, 40, 0, 1), "a short file is accepted");
	save(name, file, 20);
	CHECK(!open_world(name, 40, 0, 1), "a piece of a header is accepted");
	CHECK(!open_world("/nonexistent", 40, 0, 1), "a missing file is accepted");

	/* one bad texture: its colour is drawn instead */
	memcpy(copy, file, file_size);
	c.x = head()->start_x / 128.;
	c.y = 1.1;
	c.z = head()->start_z / 128.;
	c.yaw = 1;
	i = (int)(c.z / 8) * (head()->width / 4) + (int)(c.x / 8);
	copy[table()[3 * i].pixels.offset + 5000] ^= 1;
	copy[sectors()[i].full.offset + 60] ^= 1;
	save(name, copy, file_size);
	w = open_world(name, 40, 0, 1);
	CHECK(w && !frame(w, &c, NULL, 0) && !frame(w, &c, NULL, 0), "a damaged texture stops the program");
	if (w) {
		world_stats(w, &n);
		CHECK(n.errors == 2 && n.plain, "%u errors, %u plain", n.errors, n.plain);
		world_close(w);
	}

	/* wrong values with correct checksums; textures past the first are missing to save time */
	paint = 0;
	for (i = 0; i < 1500; i++) {
		struct v3d_sector *s = (void *)(copy + sizeof(*h));

		memcpy(copy, file, small);
		for (k = 0; k < 1 + i % 3; k++) {
			long at = i % 4 == 0 ? rand() % (int)sizeof(*h) :
				  i % 4 == 1 ? (long)sizeof(*h) + rand() % head()->dir_bytes :
				  (long)sizeof(*h) + head()->dir_bytes +
				  rand() % (small - V3D_PAGE - (long)sizeof(*h) - head()->dir_bytes);

			copy[at] ^= 1 << rand() % 8;
		}
		for (k = 0; k < head()->sectors; k++) {
			struct v3d_asset *a[2] = { &s[k].low, &s[k].full };
			int j;

			for (j = 0; j < 2; j++)
				if ((long long)a[j]->offset + a[j]->size <= small)
					a[j]->hash = v3d_hash(copy + a[j]->offset, a[j]->size);
		}
		h->dir_hash = v3d_hash(copy + sizeof(*h), head()->dir_bytes);
		save(name, copy, small);
		truncate(name, file_size);
		w = open_world(name, 40, 0, 1);
		if (!w)
			continue;
		opened++;
		for (k = 0; k < 4; k++) {
			c = somewhere();
			frame(w, &c, NULL, 0);
		}
		world_close(w);
	}
	paint = 1;
	fflush(stderr);
	dup2(out, 2);
	printf("damaged files: %d of %d can still be shown\n", opened, i);
	CHECK(opened > 300 && opened < i, "damage has no effect");
	unlink(name);
	free(copy);
}

/* Without early uploads, textures of sides that face away must not block the visible ones. */
static void test_upload_limit(const char *path)
{
	struct world *w = open_world(path, 0, 0, 1);
	struct world_stats n = { 0 };
	struct game s;
	int i, bad = 0;

	CHECK(w, "the world does not open");
	if (!w)
		return;
	early = paint = 0;
	game_start(&s, w);
	for (i = 0; i < 20; i++) {
		bad += frame(w, &s.cam, NULL, 0) != 0 || sent > 4;
		world_stats(w, &n);
	}
	early = paint = 1;
	CHECK(!bad && n.textured && !n.plain, "%u sides stay plain at the start", n.plain);
	world_close(w);
}

int main(int argc, char **argv)
{
	const char *path = argc > 1 ? argv[1] : "build/level01.v3d";
	FILE *f = fopen(path, "rb");

	if (!f) {
		perror(path);
		return 1;
	}
	fseek(f, 0, SEEK_END);
	file_size = ftell(f);
	rewind(f);
	file = malloc(file_size);
	if (!file || fread(file, 1, file_size, f) != (size_t)file_size)
		return 1;
	fclose(f);
	srand(1);
	paint = 1;
	test_visibility();
	test_picture(path);
	test_streaming(path);
	test_upload_limit(path);
	test_game(path);
	test_damage(path);
	free(file);
	printf("VS3D-RESULT pass=%d fail=%d\n", passed, failed);
	return failed ? 1 : 0;
}
