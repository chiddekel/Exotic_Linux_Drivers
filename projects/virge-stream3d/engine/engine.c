/* SPDX-License-Identifier: MIT */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "engine.h"

#define NEAR 0.1
#define FOCAL VS3D_FOCAL
#define CELLS (V3D_SECTOR * V3D_SECTOR)
#define SECTOR_UNITS (V3D_SECTOR * V3D_CELL)
#define MAX_SECTORS (V3D_MAX_CELLS * V3D_MAX_CELLS / CELLS)
#define MAX_ASSETS (MAX_SECTORS + V3D_MAX_TEXTURES)	/* full meshes, then textures */

enum { EMPTY, LOADING, READY, BAD };

struct page {
	union {
		struct v3d_mesh mesh;
		unsigned short texels[V3D_PAGE / 2];
	} *data;
	int tex;		/* of the library; its pixels are this page */
	int asset, state;
	int fresh;		/* new content: a copy on the card is old */
	unsigned used;		/* tick that wanted it last */
};

struct vs3d_world {
	struct vs3d *g;
	struct vs3d_world_config cfg;
	int fd;
	struct v3d_header head;
	char *dir, *low;		/* tables, and all simple meshes */
	const struct v3d_sector *sector;
	const struct v3d_texture *texture;
	const unsigned char *cell, *pvs;
	const struct v3d_object *object;
	int across, down;		/* sectors */
	unsigned low_at[MAX_SECTORS];

	struct vs3d_camera cam;
	double sin, cos;
	int at;				/* sector of the camera */
	int order[MAX_SECTORS];		/* all sectors, near to far from there */
	char next[MAX_SECTORS];		/* visible from there or from a sector beside it */
	int view[MAX_SECTORS], views;	/* visible sectors, near to far */
	int uploads;			/* textures sent for this frame */
	int have[MAX_ASSETS];		/* page that this frame may use, or -1 */
	struct vs3d_world_stats n;

	/* Shared with the loader. The loader never touches a page that the last tick wanted. */
	pthread_t loader;
	pthread_mutex_t lock;
	pthread_cond_t work;
	int stop;
	unsigned tick;
	struct page *page;
	int want[VS3D_MAX_TEXTURES], wants;
	unsigned wanted[MAX_ASSETS];	/* tick */
	short page_of[MAX_ASSETS];	/* -1: not in memory, -2: unreadable */
	unsigned loads, evictions, errors;
};

/* --- File */

static int read_at(int fd, void *data, unsigned n, unsigned offset)
{
	char *p = data;

	while (n) {
		ssize_t got = pread(fd, p, n, offset);

		if (got < 0 && errno == EINTR)
			continue;
		if (got <= 0)
			return -1;
		p += got;
		n -= got;
		offset += got;
	}
	return 0;
}

static const struct v3d_asset *asset_of(const struct vs3d_world *w, int a)
{
	return a < w->head.sectors ? &w->sector[a].full : &w->texture[a - w->head.sectors].pixels;
}

/* The checksum finds damage; this makes any content safe to use. */
static int mesh_ok(const struct v3d_mesh *m, unsigned size, const struct v3d_sector *s)
{
	unsigned i, quads;

	if (size < sizeof(*m) || size > V3D_PAGE || m->first[0])
		return 0;
	for (i = 0; i < CELLS; i++)
		if (m->first[i] > m->first[i + 1])
			return 0;
	quads = m->first[CELLS];
	if (size != sizeof(*m) + quads * sizeof(struct v3d_quad))
		return 0;
	for (i = 0; i < quads; i++)
		if (m->quad[i].tex >= s->textures)
			return 0;
	return 1;
}

static int read_asset(const struct vs3d_world *w, int sector, const struct v3d_asset *a, void *data)
{
	return !read_at(w->fd, data, a->size, a->offset) && v3d_hash(data, a->size) == a->hash &&
	       (sector < 0 || mesh_ok(data, a->size, &w->sector[sector]));
}

static const char *read_tables(struct vs3d_world *w)
{
	struct v3d_header *h = &w->head;
	struct stat st;
	unsigned i, k, n, low = 0;
	const char *p;

	if (fstat(w->fd, &st) || st.st_size > 0x7fffffff || read_at(w->fd, h, sizeof(*h), 0) ||
	    memcmp(h->magic, V3D_MAGIC, 4))
		return "not a world file";
	if (!h->width || !h->height || h->width > V3D_MAX_CELLS || h->height > V3D_MAX_CELLS ||
	    h->width % V3D_SECTOR || h->height % V3D_SECTOR ||
	    h->sectors != h->width * h->height / CELLS || h->textures > V3D_MAX_TEXTURES ||
	    h->objects > V3D_MAX_OBJECTS || h->dir_bytes != v3d_dir_bytes(h))
		return "damaged header";
	n = h->dir_bytes;
	w->dir = malloc(n);
	if (!w->dir)
		return "out of memory";
	if (read_at(w->fd, w->dir, n, sizeof(*h)) || v3d_hash(w->dir, n) != h->dir_hash)
		return "damaged tables";
	p = w->dir;
	w->sector = (const void *)p;
	p += h->sectors * sizeof(*w->sector);
	w->texture = (const void *)p;
	p += h->textures * sizeof(*w->texture);
	w->cell = (const void *)p;
	p += h->width * h->height;
	w->pvs = (const void *)p;
	p += h->sectors * ((h->sectors + 7) / 8);
	w->object = (const void *)p;
	w->across = h->width / V3D_SECTOR;
	w->down = h->height / V3D_SECTOR;
	for (i = 0; i < h->width; i++)
		if (!w->cell[i] || !w->cell[(h->height - 1) * h->width + i])
			return "the border is open";
	for (i = 0; i < h->height; i++)
		if (!w->cell[i * h->width] || !w->cell[i * h->width + h->width - 1])
			return "the border is open";
	for (i = 0; i < h->objects; i++)
		if (vs3d_world_wall(w, w->object[i].x / (V3D_CELL * V3D_UNIT),
				    w->object[i].z / (V3D_CELL * V3D_UNIT)))
			return "an object is inside a wall";
	if (vs3d_world_wall(w, h->start_x / (V3D_CELL * V3D_UNIT), h->start_z / (V3D_CELL * V3D_UNIT)))
		return "the start is inside a wall";
	for (i = 0; i < h->sectors; i++) {
		const struct v3d_sector *s = &w->sector[i];

		if (s->textures > V3D_SECTOR_TEXTURES)
			return "damaged sector";
		for (k = 0; k < s->textures; k++)
			if (s->tex[k] >= h->textures)
				return "damaged sector";
		if (s->low.size > V3D_PAGE || s->low.size % 4 || s->full.size > V3D_PAGE)
			return "damaged sector";
		low += s->low.size;
	}
	for (i = 0; i < h->textures; i++)
		if (w->texture[i].pixels.size != V3D_PAGE)
			return "damaged texture table";
	for (i = 0; i < (unsigned)h->sectors + h->textures; i++)
		if ((long long)asset_of(w, i)->offset + asset_of(w, i)->size > st.st_size)
			return "the file is too short";
	w->low = malloc(low + 1);
	if (!w->low)
		return "out of memory";
	for (i = low = 0; i < h->sectors; i++) {
		if (!read_asset(w, i, &w->sector[i].low, w->low + low))
			return "damaged simple mesh";
		w->low_at[i] = low;
		low += w->sector[i].low.size;
	}
	return NULL;
}

/* --- RAM cache */

/* With the lock held. Loads one wanted asset; returns 0 if there is nothing to do. */
static int load_one(struct vs3d_world *w)
{
	struct page *p, *best = NULL;
	int i, a = -1, ok;

	for (i = 0; i < w->wants && a < 0; i++)
		if (w->page_of[w->want[i]] == -1)
			a = w->want[i];
	if (a < 0)
		return 0;
	for (i = 0; i < w->cfg.pages; i++) {
		p = &w->page[i];
		if (p->state != LOADING && (p->state != READY || p->used != w->tick) &&
		    (!best || (p->state == READY) < (best->state == READY) ||
		     ((p->state == READY) == (best->state == READY) && p->used < best->used)))
			best = p;
	}
	if (!best)
		return 0;
	p = best;
	if (p->state == READY) {
		w->page_of[p->asset] = -1;
		w->evictions++;
	}
	p->asset = a;
	p->used = w->tick;
	p->state = LOADING;
	w->page_of[a] = p - w->page;
	pthread_mutex_unlock(&w->lock);

	if (w->cfg.disk_ms)
		usleep(w->cfg.disk_ms * 1000);
	ok = read_asset(w, a < w->head.sectors ? a : -1, asset_of(w, a), p->data);

	pthread_mutex_lock(&w->lock);
	w->loads++;
	if (ok) {
		p->state = READY;
		p->fresh = 1;
	} else {
		p->state = EMPTY;
		w->page_of[a] = -2;	/* never again; the simple look stays */
		w->errors++;
	}
	return 1;
}

static void *loader(void *arg)
{
	struct vs3d_world *w = arg;

	pthread_mutex_lock(&w->lock);
	while (!w->stop)
		if (!load_one(w))
			pthread_cond_wait(&w->work, &w->lock);
	pthread_mutex_unlock(&w->lock);
	return NULL;
}

struct vs3d_world *vs3d_world_open(struct vs3d *g, const char *path,
				   const struct vs3d_world_config *cfg)
{
	struct vs3d_world *w = calloc(1, sizeof(*w));
	const char *problem;
	int i;

	if (!w)
		return NULL;
	w->g = g;
	if (cfg)
		w->cfg = *cfg;
	if (!w->cfg.pages)
		w->cfg.pages = 96;
	if (!w->cfg.uploads)
		w->cfg.uploads = 4;
	if (!w->cfg.detail)
		w->cfg.detail = 2;
	w->fd = open(path, O_RDONLY | O_CLOEXEC);
	problem = w->fd < 0 ? strerror(errno) : read_tables(w);
	if (!problem && (w->cfg.pages < 1 || w->cfg.pages > VS3D_MAX_TEXTURES))
		problem = "the RAM cache must have 1 to 512 pages";
	if (!problem && !(w->page = calloc(w->cfg.pages, sizeof(*w->page))))
		problem = "out of memory";
	for (i = 0; !problem && i < w->cfg.pages; i++) {
		w->page[i].data = calloc(1, V3D_PAGE);
		if (!w->page[i].data)
			problem = "out of memory";
		else if ((w->page[i].tex = vs3d_texture(g, w->page[i].data->texels)) < 0)
			problem = "too many textures";
	}
	w->at = -1;
	memset(w->page_of, -1, sizeof(w->page_of));
	pthread_mutex_init(&w->lock, NULL);
	pthread_cond_init(&w->work, NULL);
	if (!problem && !w->cfg.wait && pthread_create(&w->loader, NULL, loader, w))
		problem = "cannot start the loader thread";
	if (problem) {
		fprintf(stderr, "vs3d: %s: %s\n", path, problem);
		w->cfg.wait = 1;	/* no thread to stop */
		vs3d_world_close(w);
		return NULL;
	}
	return w;
}

void vs3d_world_close(struct vs3d_world *w)
{
	int i;

	if (!w->cfg.wait) {
		pthread_mutex_lock(&w->lock);
		w->stop = 1;
		pthread_cond_signal(&w->work);
		pthread_mutex_unlock(&w->lock);
		pthread_join(w->loader, NULL);
	}
	for (i = 0; w->page && i < w->cfg.pages; i++)
		free(w->page[i].data);
	free(w->page);
	free(w->low);
	free(w->dir);
	if (w->fd >= 0)
		close(w->fd);
	free(w);
}

/* --- What is visible, what to load */

/* 0: a circle on the floor is outside of the view. */
static int in_view(const struct vs3d_world *w, double x, double z, double radius)
{
	double dx = x - w->cam.x, dz = z - w->cam.z;
	double side = fabs(dx * w->cos - dz * w->sin), ahead = dx * w->sin + dz * w->cos;
	double slope = (160 + w->cfg.margin) / FOCAL;

	return ahead > -radius && side - ahead * slope < radius * sqrt(1 + slope * slope);
}

static int distance(const struct vs3d_world *w, int s, int from)
{
	return abs(s % w->across - from % w->across) + abs(s / w->across - from / w->across);
}

static int sees(const struct vs3d_world *w, int from, int s)
{
	return w->pvs[from * ((w->head.sectors + 7) / 8) + s / 8] >> s % 8 & 1;
}

static void enter_sector(struct vs3d_world *w, int at)
{
	int d, s, i, n = 0;

	w->at = at;
	for (d = 0; d < w->across + w->down; d++)
		for (s = 0; s < w->head.sectors; s++)
			if (distance(w, s, at) == d)
				w->order[n++] = s;
	memset(w->next, 0, sizeof(w->next));
	for (i = 0; i < n && distance(w, w->order[i], at) <= 1; i++)
		for (s = 0; s < n; s++)
			w->next[s] |= sees(w, at, w->order[i]) && sees(w, w->order[i], s);
}

static void want(struct vs3d_world *w, int asset)
{
	if (w->wanted[asset] == w->tick || w->wants == w->cfg.pages)
		return;
	w->wanted[asset] = w->tick;
	w->want[w->wants++] = asset;
}

static void want_sector(struct vs3d_world *w, int s, int detail)
{
	int i;

	if (detail)
		want(w, s);
	for (i = 0; i < w->sector[s].textures; i++)
		want(w, w->head.sectors + w->sector[s].tex[i]);
}

int vs3d_stream_tick(struct vs3d_world *w, const struct vs3d_camera *cam)
{
	int cx = floor(cam->x / V3D_CELL), cz = floor(cam->z / V3D_CELL);
	int at, pass, i, hint[VS3D_FRAME_TEXTURES], hints = 0;

	if (vs3d_world_wall(w, cx, cz)) {
		fprintf(stderr, "vs3d: the camera is inside a wall\n");
		errno = EINVAL;
		return -1;
	}
	at = cz / V3D_SECTOR * w->across + cx / V3D_SECTOR;
	if (at != w->at)
		enter_sector(w, at);
	w->cam = *cam;
	w->sin = sin(cam->yaw);
	w->cos = cos(cam->yaw);

	pthread_mutex_lock(&w->lock);
	w->tick++;
	w->wants = w->views = 0;
	/* In view; then visible after a turn; then visible from the sectors next to this one. */
	for (pass = 0; pass < 3; pass++)
		for (i = 0; i < w->head.sectors; i++) {
			int s = w->order[i];
			double x = (s % w->across + 0.5) * SECTOR_UNITS;
			double z = (s / w->across + 0.5) * SECTOR_UNITS;

			if (pass == 2 ? !w->next[s] :
			    !sees(w, at, s) || in_view(w, x, z, SECTOR_UNITS * 0.71) == pass)
				continue;
			if (!pass)
				w->view[w->views++] = s;
			want_sector(w, s, distance(w, s, at) < w->cfg.detail + pass / 2);
		}
	for (i = 0; i < w->cfg.pages; i++)
		if (w->page[i].state == READY && w->wanted[w->page[i].asset] == w->tick)
			w->page[i].used = w->tick;
	if (w->cfg.wait)
		while (load_one(w))
			;
	/* From here to the next tick the loader leaves these pages alone. */
	for (i = 0; i < w->head.sectors + w->head.textures; i++)
		w->have[i] = -1;
	for (i = 0, w->n.pages = 0; i < w->cfg.pages; i++) {
		struct page *p = &w->page[i];

		w->n.pages += p->state != EMPTY;
		if (p->state != READY || p->used != w->tick)
			continue;
		if (p->fresh)
			vs3d_texture_changed(w->g, p->tex);
		p->fresh = 0;
		w->have[p->asset] = i;
	}
	w->n.loads += w->loads;
	w->n.evictions += w->evictions;
	w->n.errors += w->errors;
	w->loads = w->evictions = w->errors = 0;
	pthread_cond_signal(&w->work);
	pthread_mutex_unlock(&w->lock);

	/* The previous frame still draws: a good time to send the next textures. */
	for (i = 0; i < w->views && hints < w->cfg.uploads; i++) {
		const struct v3d_sector *v = &w->sector[w->view[i]];
		int k, p;

		for (k = 0; k < v->textures && hints < w->cfg.uploads && hints < VS3D_FRAME_TEXTURES; k++) {
			p = w->have[w->head.sectors + v->tex[k]];
			if (p >= 0 && !vs3d_is_resident(w->g, w->page[p].tex))
				hint[hints++] = w->page[p].tex;
		}
	}
	w->uploads = 0;
	if (vs3d_hint(w->g, hint, hints))
		return -1;
	for (i = 0; i < hints; i++)
		w->uploads += vs3d_is_resident(w->g, hint[i]);
	return 0;
}

/* --- Drawing. Cells hide each other only in one order: a line of sight always moves away from
 * the cell of the camera, on both axes. So far cells first, counted along the grid, needs no
 * depth buffer. Inside a cell nothing overlaps, because only the inner sides are drawn. */

struct point { double x, y, z, u, v, r, g, b; };

static int polygon(struct vs3d_world *w, const struct point *in, int count, int tex)
{
	struct point p[5], q[4];
	struct vs3d_vertex v[5], t[3];
	int i, n = 0, out[5] = { 0 }, side = 160 + w->cfg.margin;

	for (i = 0; i < count; i++) {
		double x = in[i].x - w->cam.x, z = in[i].z - w->cam.z;

		q[i] = in[i];
		q[i].x = x * w->cos - z * w->sin;
		q[i].y = in[i].y - w->cam.y;
		q[i].z = x * w->sin + z * w->cos;
		out[0] += q[i].z < NEAR;
		out[1] += q[i].x * FOCAL > q[i].z * side;
		out[2] += q[i].x * FOCAL < q[i].z * -side;
		out[3] += q[i].y * FOCAL > q[i].z * 120;
		out[4] += q[i].y * FOCAL < q[i].z * -120;
	}
	for (i = 0; i < 5; i++)
		if (out[i] == count)
			return 0;
	for (i = 0; i < count; i++) {
		const struct point *s = &q[i], *e = &q[(i + 1) % count];

		if (s->z >= NEAR)
			p[n++] = *s;
		if ((s->z < NEAR) != (e->z < NEAR)) {
			double k = (NEAR - s->z) / (e->z - s->z);

#define CUT(f) p[n].f = s->f + k * (e->f - s->f)
			CUT(x); CUT(y); CUT(u); CUT(v); CUT(r); CUT(g); CUT(b);
#undef CUT
			p[n++].z = NEAR;
		}
	}
	for (i = 0; i < n; i++) {
		v[i].x = 160 + FOCAL * p[i].x / p[i].z;
		v[i].y = 120 - FOCAL * p[i].y / p[i].z;
		v[i].u = p[i].u;
		v[i].v = p[i].v;
		v[i].r = p[i].r;
		v[i].g = p[i].g;
		v[i].b = p[i].b;
	}
	w->n.quads++;
	for (i = 1; i + 1 < n; i++) {
		t[0] = v[0];
		t[1] = v[i];
		t[2] = v[i + 1];
		if (tex >= 0 ? vs3d_triangle_lit(w->g, t, tex) : vs3d_triangle(w->g, t, -1))
			return -1;
	}
	return 0;
}

static int faces_camera(const struct vs3d_world *w, const struct point *p, double nx, double ny,
			double nz)
{
	return nx * (w->cam.x - p->x) + ny * (w->cam.y - p->y) + nz * (w->cam.z - p->z) > 0;
}

static int draw_quad(struct vs3d_world *w, const struct v3d_quad *q, int tex,
		     const struct v3d_texture *t)
{
	struct point p[4];
	int i;

	for (i = 0; i < 4; i++) {
		p[i].x = q->v[i].x / (double)V3D_UNIT;
		p[i].y = q->v[i].y / (double)V3D_UNIT;
		p[i].z = q->v[i].z / (double)V3D_UNIT;
		if (!i && !faces_camera(w, p, q->nx, q->ny, q->nz))
			return 0;
		p[i].u = q->v[i].u;
		p[i].v = q->v[i].v;
		p[i].r = tex >= 0 ? q->v[i].r : q->v[i].r * t->r / 255;
		p[i].g = tex >= 0 ? q->v[i].g : q->v[i].g * t->g / 255;
		p[i].b = tex >= 0 ? q->v[i].b : q->v[i].b * t->b / 255;
	}
	return polygon(w, p, 4, tex);
}

static int draw_object(struct vs3d_world *w, const struct vs3d_object *o)
{
	double s = sin(o->turn), c = cos(o->turn);
	int side, k;

	for (side = 0; side < 8; side++) {
		int up = side & 4 ? 1 : -1;
		struct point p[3];
		double a[2][2], shade = 0.55 + 0.1 * (side & 3) + 0.15 * (up > 0);

		for (k = 0; k < 2; k++) {	/* corners of the square in the middle */
			int q = (side + k) & 3;

			a[k][0] = q == 0 ? c : q == 1 ? -s : q == 2 ? -c : s;
			a[k][1] = q == 0 ? s : q == 1 ? c : q == 2 ? -s : -c;
			p[k].x = o->x + o->size * a[k][0];
			p[k].y = o->y;
			p[k].z = o->z + o->size * a[k][1];
		}
		p[2].x = o->x;
		p[2].y = o->y + 1.5 * up * o->size;
		p[2].z = o->z;
		if (!faces_camera(w, p, 1.5 * (a[0][0] + a[1][0]), up, 1.5 * (a[0][1] + a[1][1])))
			continue;
		for (k = 0; k < 3; k++) {
			p[k].u = p[k].v = 0;
			p[k].r = o->r * shade;
			p[k].g = o->g * shade;
			p[k].b = o->b * shade;
		}
		if (polygon(w, p, 3, -1))
			return -1;
	}
	return 0;
}

static int draw_cell(struct vs3d_world *w, int s, int c, const struct v3d_mesh *m, int *tex,
		     const struct vs3d_object *o, int objects)
{
	const struct v3d_sector *sector = &w->sector[s];
	int x = s % w->across * V3D_SECTOR + c % V3D_SECTOR;
	int z = s / w->across * V3D_SECTOR + c / V3D_SECTOR, i;

	if (!in_view(w, (x + 0.5) * V3D_CELL, (z + 0.5) * V3D_CELL, V3D_CELL * 0.71))
		return 0;
	for (i = m->first[c]; i < m->first[c + 1]; i++) {
		const struct v3d_quad *q = &m->quad[i];
		int t = tex[q->tex], send = t >= 0 && !vs3d_is_resident(w->g, t);

		if (send && w->uploads >= w->cfg.uploads) {
			t = tex[q->tex] = -1;	/* in a later frame */
			w->n.textured--;
			w->n.plain++;
			send = 0;
		}
		if (draw_quad(w, q, t, &w->texture[sector->tex[q->tex]]))
			return -1;
		/* A side that faces away sends nothing and must not use up the limit. */
		w->uploads += send && vs3d_is_resident(w->g, t);
	}
	for (i = 0; i < objects; i++)
		if (floor(o[i].x / V3D_CELL) == x && floor(o[i].z / V3D_CELL) == z &&
		    draw_object(w, &o[i]))
			return -1;
	return 0;
}

int vs3d_draw_visible(struct vs3d_world *w, const struct vs3d_object *o, int n)
{
	int tex[MAX_SECTORS][V3D_SECTOR_TEXTURES];
	int used[VS3D_FRAME_TEXTURES], uses = 0, i, j, k, d, c, far;
	int cx = floor(w->cam.x / V3D_CELL), cz = floor(w->cam.z / V3D_CELL);

	w->n.textured = w->n.plain = w->n.quads = 0;
	w->n.sectors = w->views;
	/* The nearest sectors get the textures: those in memory, up to the limits of a frame. */
	for (i = 0; i < w->views; i++) {
		const struct v3d_sector *s = &w->sector[w->view[i]];

		for (k = 0; k < s->textures; k++) {
			int p = w->have[w->head.sectors + s->tex[k]], t = p < 0 ? -1 : w->page[p].tex;

			for (j = 0; j < uses && used[j] != t; j++)
				;
			if (t >= 0 && j == uses) {
				if (uses == VS3D_FRAME_TEXTURES)
					t = -1;
				else
					used[uses++] = t;
			}
			tex[i][k] = t;
			w->n.textured += t >= 0;
			w->n.plain += t < 0;
		}
	}
	for (i = w->views - 1; i >= 0; i--) {
		int s = w->view[i], page = w->have[s];
		const struct v3d_mesh *m = page >= 0 ? &w->page[page].data->mesh :
				(const void *)(w->low + w->low_at[s]);
		int x0 = s % w->across * V3D_SECTOR, z0 = s / w->across * V3D_SECTOR;

		far = abs(2 * (x0 - cx) + V3D_SECTOR - 1) + abs(2 * (z0 - cz) + V3D_SECTOR - 1);
		far = far / 2 + V3D_SECTOR - 1;
		for (d = far; d >= 0 && d >= far - 2 * (V3D_SECTOR - 1); d--)
			for (c = 0; c < CELLS; c++)
				if (abs(x0 + c % V3D_SECTOR - cx) + abs(z0 + c / V3D_SECTOR - cz) == d &&
				    draw_cell(w, s, c, m, tex[i], o, n))
					return -1;
	}
	return 0;
}

void vs3d_world_stats(struct vs3d_world *w, struct vs3d_world_stats *out)
{
	*out = w->n;
	w->n.loads = w->n.evictions = w->n.errors = 0;
}

const struct v3d_header *vs3d_world_header(const struct vs3d_world *w) { return &w->head; }
const struct v3d_object *vs3d_world_objects(const struct vs3d_world *w) { return w->object; }

int vs3d_world_wall(const struct vs3d_world *w, int x, int z)
{
	return x < 0 || z < 0 || x >= w->head.width || z >= w->head.height ||
	       w->cell[z * w->head.width + x];
}

/* --- How far away the picture is */

static double ray(const struct vs3d_world *w, double x, double z, double dx, double dz)
{
	int cx = floor(x / V3D_CELL), cz = floor(z / V3D_CELL);
	double tx = dx > 0 ? ((cx + 1) * V3D_CELL - x) / dx : dx < 0 ? (cx * V3D_CELL - x) / dx : HUGE_VAL;
	double tz = dz > 0 ? ((cz + 1) * V3D_CELL - z) / dz : dz < 0 ? (cz * V3D_CELL - z) / dz : HUGE_VAL;
	double t = 0;

	while (!vs3d_world_wall(w, cx, cz) && t < 60) {	/* outside of the map is wall */
		if (tx < tz) {
			t = tx;
			tx += V3D_CELL / fabs(dx);
			cx += dx > 0 ? 1 : -1;
		} else {
			t = tz;
			tz += V3D_CELL / fabs(dz);
			cz += dz > 0 ? 1 : -1;
		}
	}
	return t;
}

double vs3d_world_depth(const struct vs3d_world *w, const struct vs3d_camera *cam)
{
	double z[35], s = sin(cam->yaw), c = cos(cam->yaw);
	int i, j, k, n = 0;

	for (i = -3; i <= 3; i++) {
		double x = i * 45 / FOCAL, wall = ray(w, cam->x, cam->z, s + c * x, c - s * x);

		for (j = -2; j <= 2; j++) {	/* the floor or the ceiling may be nearer */
			double y = j * 48 / FOCAL, d = wall;

			if (y > 0)
				d = fmin(d, (V3D_CELL - cam->y) / y);
			else if (y < 0)
				d = fmin(d, cam->y / -y);
			for (k = n++; k > 0 && z[k - 1] > d; k--)
				z[k] = z[k - 1];
			z[k] = d;
		}
	}
	return z[n / 2];
}
