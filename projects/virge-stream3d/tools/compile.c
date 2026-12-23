/* SPDX-License-Identifier: MIT
 * Offline world compiler, runs on the development machine:
 *	vs3d-compile level.map level.v3d
 *
 * Map: '#' wall, '.' open, '@' start, 'o' object, 'L' 'R' 'G' 'B' lamp (warm, red, green, blue).
 * Makes the meshes in two levels of detail, vertex light with shadows, the sets of sectors that
 * can see each other, and the textures. Same input, same output. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/format.h"

static struct v3d_header head = { .magic = V3D_MAGIC };
static char map[V3D_MAX_CELLS][V3D_MAX_CELLS + 1];
static int W, H;
static struct v3d_object objects[V3D_MAX_OBJECTS];
static struct { double x, z, r, g, b; } lamp[256];
static int lamps;

static int die(const char *what, int line)
{
	fprintf(stderr, "vs3d-compile: %s (line %d)\n", what, line);
	return 1;
}

static int wall(int x, int z)
{
	return x < 0 || z < 0 || x >= W || z >= H || map[z][x] == '#';
}

static int read_map(const char *path)
{
	FILE *f = fopen(path, "r");
	char line[256];
	int x, starts = 0;

	if (!f) {
		perror(path);
		return 1;
	}
	while (fgets(line, sizeof(line), f)) {
		int n = strcspn(line, "\r\n");

		line[n] = 0;
		if (!n || line[0] == ';')
			continue;
		if (!W)
			W = n;
		if (n != W || n > V3D_MAX_CELLS || H == V3D_MAX_CELLS)
			return die("lines must have the same length, at most 64 x 64 cells", H + 1);
		memcpy(map[H], line, n);
		for (x = 0; x < n; x++) {
			double cx = (x + 0.5) * V3D_CELL, cz = (H + 0.5) * V3D_CELL;
			static const struct { char key; double r, g, b; } kind[4] = {
				{ 'L', 1, .9, .7 }, { 'R', 1, .3, .2 }, { 'G', .3, 1, .4 }, { 'B', .35, .5, 1 },
			};
			int k = 0;

			while (k < 4 && kind[k].key != line[x])
				k++;
			if (k < 4) {
				if (lamps == 256)
					return die("more than 256 lamps", H + 1);
				lamp[lamps].x = cx;
				lamp[lamps].z = cz;
				lamp[lamps].r = kind[k].r;
				lamp[lamps].g = kind[k].g;
				lamp[lamps++].b = kind[k].b;
			} else if (line[x] == '@') {
				head.start_x = cx * V3D_UNIT;
				head.start_z = cz * V3D_UNIT;
				starts++;
			} else if (line[x] == 'o') {
				if (head.objects == V3D_MAX_OBJECTS)
					return die("more than 256 objects", H + 1);
				objects[head.objects].x = cx * V3D_UNIT;
				objects[head.objects++].z = cz * V3D_UNIT;
			} else if (line[x] != '#' && line[x] != '.') {
				return die("unknown character", H + 1);
			}
		}
		H++;
	}
	fclose(f);
	if (!W || W % V3D_SECTOR || H % V3D_SECTOR)
		return die("width and height must be multiples of 4", H);
	if (starts != 1)
		return die("exactly one start '@' is needed", H);
	for (x = 0; x < W; x++)
		if (!wall(x, 0) || !wall(x, H - 1))
			return die("the border must be wall", wall(x, 0) ? H : 1);
	for (x = 0; x < H; x++)
		if (!wall(0, x) || !wall(W - 1, x))
			return die("the border must be wall", x + 1);
	return 0;
}

/* --- Visibility. If any point of one open cell sees any point of another one, the line between
 * them can be moved until it touches two grid corners, without entering a wall. So the lines
 * through two corners are enough, when a line that only touches a wall counts as free and every
 * cell that it touches counts as seen. The result can be too large, never too small. */

struct set { uint64_t bit[V3D_MAX_CELLS * V3D_MAX_CELLS / 16 / 64]; };
static struct set pvs[256], run;

static void touch(int x, int z)
{
	if (!wall(x, z)) {
		int s = z / V3D_SECTOR * (W / V3D_SECTOR) + x / V3D_SECTOR;

		run.bit[s / 64] |= 1ull << s % 64;
	}
}

static void corner(int x, int z)
{
	touch(x, z);
	touch(x - 1, z);
	touch(x, z - 1);
	touch(x - 1, z - 1);
}

static void end_run(void)
{
	int s, i;

	for (s = 0; s < head.sectors; s++)
		if (run.bit[s / 64] >> s % 64 & 1)
			for (i = 0; i < 4; i++)
				pvs[s].bit[i] |= run.bit[i];
	memset(&run, 0, sizeof(run));
}

/* From the corner x,z to the next corner on the line, which is dx,dz away. */
static void walk(int x, int z, int dx, int dz)
{
	int az = abs(dz), i = 0, j = 0;

	corner(x, z);
	if (!dx || !dz) {		/* along the border of two cells */
		if (wall(x, dz ? z : z - 1) && wall(dz ? x - 1 : x, z))
			end_run();
	} else {
		while (i < dx && j < az) {
			int cx = x + i, cz = dz > 0 ? z + j : z - j - 1;

			if (wall(cx, cz))
				end_run();
			else
				touch(cx, cz);
			if ((i + 1) * az < (j + 1) * dx)
				i++;
			else if ((i + 1) * az > (j + 1) * dx)
				j++;
			else
				break;
		}
	}
	corner(x + dx, z + dz);
}

static int gcd(int a, int b) { return b ? gcd(b, a % b) : a; }

static void visibility(void)
{
	int dx, dz, x, z, s;

	for (s = 0; s < head.sectors; s++)
		pvs[s].bit[s / 64] |= 1ull << s % 64;
	for (dx = 0; dx <= W; dx++)
		for (dz = dx ? -H : 1; dz <= (dx ? H : 1); dz++) {
			if (gcd(dx, abs(dz)) != 1)
				continue;
			for (z = 0; z <= H; z++)
				for (x = 0; x <= W; x++) {
					int px = x - dx, pz = z - dz;

					if (px >= 0 && px <= W && pz >= 0 && pz <= H)
						continue;	/* not the first corner */
					do {
						walk(px, pz, dx, dz);
						px += dx;
						pz += dz;
					} while (px <= W && pz >= 0 && pz <= H);
					end_run();
				}
		}
}

/* --- Light */

static int lit(double x0, double z0, double x1, double z1)
{
	int i, n = 1 + (int)(hypot(x1 - x0, z1 - z0) / 0.05);

	for (i = 0; i <= n; i++) {
		double k = (double)i / n;

		if (wall((int)floor((x0 + k * (x1 - x0)) / V3D_CELL),
			 (int)floor((z0 + k * (z1 - z0)) / V3D_CELL)))
			return 0;
	}
	return 1;
}

static void light(struct v3d_vertex *v, const struct v3d_quad *q, double x, double y, double z,
		  int cx, int cz)
{
	double c[3] = { 0.16, 0.16, 0.2 };
	/* a point inside the cell, because the vertex itself lies on the walls */
	double sx = x * 0.96 + (cx + 0.5) * V3D_CELL * 0.04, sz = z * 0.96 + (cz + 0.5) * V3D_CELL * 0.04;
	int i;

	for (i = 0; i < lamps; i++) {
		double dx = lamp[i].x - x, dy = 1.5 - y, dz = lamp[i].z - z;
		double d2 = dx * dx + dy * dy + dz * dz + 0.01;
		double k = (q->nx * dx + q->ny * dy + q->nz * dz) / 127 / sqrt(d2);

		if (d2 > 200 || !lit(sx, sz, lamp[i].x, lamp[i].z))
			continue;
		k = (0.35 + 0.65 * (k > 0 ? k : 0)) * 1.5 / (1 + d2 / 10);
		c[0] += k * lamp[i].r;
		c[1] += k * lamp[i].g;
		c[2] += k * lamp[i].b;
	}
	v->r = 255 * (c[0] < 1 ? c[0] : 1);
	v->g = 255 * (c[1] < 1 ? c[1] : 1);
	v->b = 255 * (c[2] < 1 ? c[2] : 1);
}

/* --- Meshes */

/* One side of a cell as n x n quads. o: first corner; a, b: edges, in cells. */
static int side(struct v3d_quad *q, int cx, int cz, int n, int tex, const int o[3], const int a[3],
		const int b[3], const int normal[3])
{
	static const int step[4][2] = { { 0, 0 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
	int i, j, k;

	for (j = 0; j < n; j++)
		for (i = 0; i < n; i++, q++) {
			memset(q, 0, sizeof(*q));
			q->nx = 127 * normal[0];
			q->ny = 127 * normal[1];
			q->nz = 127 * normal[2];
			q->tex = tex;
			for (k = 0; k < 4; k++) {
				double s = (double)(i + step[k][0]) / n, t = (double)(j + step[k][1]) / n;
				double x = (cx + o[0] + s * a[0] + t * b[0]) * V3D_CELL;
				double y = (o[1] + s * a[1] + t * b[1]) * V3D_CELL;
				double z = (cz + o[2] + s * a[2] + t * b[2]) * V3D_CELL;

				q->v[k].x = x * V3D_UNIT;
				q->v[k].y = y * V3D_UNIT;
				q->v[k].z = z * V3D_UNIT;
				q->v[k].u = s * 128;
				q->v[k].v = t * 128;
				light(&q->v[k], q, x, y, z, cx, cz);
			}
		}
	return n * n;
}

static int mesh(struct v3d_mesh *m, int sector, int n)
{
	static const struct { int dx, dz, tex, o[3], a[3], b[3], normal[3]; } s[6] = {
		{ 0, 0, 1, { 0, 0, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, 1, 0 } },	/* floor */
		{ 0, 0, 2, { 0, 1, 0 }, { 1, 0, 0 }, { 0, 0, 1 }, { 0, -1, 0 } },	/* ceiling */
		{ -1, 0, 0, { 0, 1, 0 }, { 0, 0, 1 }, { 0, -1, 0 }, { 1, 0, 0 } },
		{ 1, 0, 0, { 1, 1, 1 }, { 0, 0, -1 }, { 0, -1, 0 }, { -1, 0, 0 } },
		{ 0, -1, 0, { 1, 1, 0 }, { -1, 0, 0 }, { 0, -1, 0 }, { 0, 0, 1 } },
		{ 0, 1, 0, { 0, 1, 1 }, { 1, 0, 0 }, { 0, -1, 0 }, { 0, 0, -1 } },
	};
	int per_row = W / V3D_SECTOR, c, i, quads = 0;

	memset(m, 0, sizeof(*m));
	for (c = 0; c < V3D_SECTOR * V3D_SECTOR; c++) {
		int x = sector % per_row * V3D_SECTOR + c % V3D_SECTOR;
		int z = sector / per_row * V3D_SECTOR + c / V3D_SECTOR;

		for (i = 0; i < 6 && !wall(x, z); i++)
			if (i < 2 || wall(x + s[i].dx, z + s[i].dz))
				quads += side(m->quad + quads, x, z, n, s[i].tex, s[i].o, s[i].a,
					      s[i].b, s[i].normal);
		m->first[c + 1] = quads;
	}
	return sizeof(*m) + quads * sizeof(struct v3d_quad);
}

/* --- Textures: integer noise, bricks for walls, tiles for floors, planks for ceilings */

static void texture(uint16_t *p, int n, struct v3d_texture *t)
{
	unsigned seed = n * 7919 + 17, sum[3] = { 0 };
	int kind = n % 3, hue = n / 3 * 5 % 7, x, y, i, size = kind == 1 ? 32 : 16 + 16 * (n / 3 % 2);

	for (y = 0; y < 128; y++)
		for (x = 0; x < 128; x++) {
			int row = y / size, shift = kind ? 0 : (row & 1) * size, c[3], v;
			int joint = kind == 2 ? x % 16 < 1 : y % size < 2 || (x + shift) % (kind ? size : 2 * size) < 2;

			seed = seed * 1103515245 + 12345;
			v = joint ? 9 : 20 + (int)(seed >> 16 & 7) + (row * 5 + x / size + n) % 5;
			for (i = 0; i < 3; i++) {
				c[i] = (hue + 1) >> i & 1 ? v : v * 5 / 8;
				sum[i] += c[i];
			}
			p[y * 128 + x] = 0x8000 | c[0] << 10 | c[1] << 5 | c[2];
		}
	t->r = sum[0] * 255 / 31 / 16384;
	t->g = sum[1] * 255 / 31 / 16384;
	t->b = sum[2] * 255 / 31 / 16384;
}

int main(int argc, char **argv)
{
	static union { struct v3d_mesh mesh; uint16_t tex[128 * 128]; char bytes[V3D_PAGE * 2]; } a;
	static struct v3d_sector sector[256];
	static struct v3d_texture tex[256 * 3];
	static char dir[1 << 20];
	uint32_t at, n = 0;
	int i, z, sum = 0;
	FILE *f;

	if (argc != 3) {
		fprintf(stderr, "usage: vs3d-compile level.map level.v3d\n");
		return 2;
	}
	if (read_map(argv[1]))
		return 1;
	head.width = W;
	head.height = H;
	head.sectors = W * H / (V3D_SECTOR * V3D_SECTOR);
	head.textures = head.sectors * 3;
	head.dir_bytes = v3d_dir_bytes(&head);
	visibility();

	f = fopen(argv[2], "wb");
	if (!f) {
		perror(argv[2]);
		return 1;
	}
	at = sizeof(head) + head.dir_bytes;
	fseek(f, at, SEEK_SET);
#define PUT(asset, bytes) do { \
		(asset)->offset = at; \
		(asset)->size = (bytes); \
		(asset)->hash = v3d_hash(&a, (bytes)); \
		fwrite(&a, 1, (bytes), f); \
		at += (bytes); \
	} while (0)
	for (i = 0; i < head.sectors; i++) {
		sector[i].textures = 3;
		for (z = 0; z < 3; z++)
			sector[i].tex[z] = 3 * i + z;
		z = mesh(&a.mesh, i, 1);
		PUT(&sector[i].low, z);
	}
	for (i = 0; i < head.sectors; i++) {
		z = mesh(&a.mesh, i, 2);
		PUT(&sector[i].full, z);
	}
	for (i = 0; i < head.textures; i++) {
		texture(a.tex, i, &tex[i]);
		PUT(&tex[i].pixels, sizeof(a.tex));
	}
#define ADD(data, bytes) do { memcpy(dir + n, data, bytes); n += (bytes); } while (0)
	ADD(sector, head.sectors * sizeof(*sector));
	ADD(tex, head.textures * sizeof(*tex));
	for (z = 0; z < H; z++)
		for (i = 0; i < W; i++)
			dir[n++] = wall(i, z);
	for (i = 0; i < head.sectors; i++) {
		ADD(&pvs[i], (head.sectors + 7) / 8);
		for (z = 0; z < 4; z++)
			sum += __builtin_popcountll(pvs[i].bit[z]);
	}
	ADD(objects, head.objects * sizeof(*objects));
	head.dir_hash = v3d_hash(dir, n);
	rewind(f);
	fwrite(&head, sizeof(head), 1, f);
	fwrite(dir, 1, n, f);
	if (n != head.dir_bytes || ferror(f) | fclose(f)) {
		fprintf(stderr, "vs3d-compile: cannot write %s\n", argv[2]);
		remove(argv[2]);
		return 1;
	}
	printf("%s: %d sectors, on average %.1f visible, %d textures, %u KiB\n", argv[2], head.sectors,
	       (double)sum / head.sectors, head.textures, at / 1024);
	return 0;
}
