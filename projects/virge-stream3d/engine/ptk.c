/* SPDX-License-Identifier: MIT */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "ptk.h"

#define FOCAL 160.0
#define CANDIDATES 32	/* planes tried for each node of the tree */
#define FLAT 1e-3		/* nearer to a plane than this counts as on it */

struct corner { double x, y, z; };

struct piece {
	struct corner v[3];
	double nx, ny, nz, d;	/* plane */
	int face;
	int front, back, same;	/* next piece in each part, -1: none */
};

struct scene {
	struct ptk_record point[PTK_POINTS], face[PTK_FACES], camera;
	unsigned short sequence, sky;
	int ready;
};

struct ptk {
	struct scene now, next;
	struct piece *piece;
	int pieces, room, root, dirty;
	unsigned builds;
};

struct ptk *ptk_open(void)
{
	struct ptk *p = calloc(1, sizeof(*p));

	if (p)
		p->root = -1;
	return p;
}

void ptk_close(struct ptk *p)
{
	free(p->piece);
	free(p);
}

int ptk_frame(struct ptk *p, const void *frame, unsigned bytes)
{
	struct ptk_header h;
	struct scene *s = &p->next;
	unsigned i;
	int dirty = p->dirty;

	if (bytes < sizeof(h))
		return -1;
	memcpy(&h, frame, sizeof(h));
	if (h.magic != PTK_MAGIC || !h.records || h.records > PTK_RECORDS || bytes != PTK_BYTES(h.records))
		return -1;
	*s = p->now;
	for (i = 0; i < h.records; i++) {
		struct ptk_record r;

		memcpy(&r, (const char *)frame + PTK_BYTES(i), sizeof(r));
		if (!i && r.op != PTK_RESET && (!s->ready || (unsigned short)(s->sequence + 1) != h.sequence))
			return -1;
		switch (r.op) {
		case PTK_RESET:
			if (i)
				return -1;
			memset(s, 0, sizeof(*s));
			dirty = 1;
			break;
		case PTK_POINT:
			if (r.id >= PTK_POINTS)
				return -1;
			s->point[r.id] = r;
			dirty = 1;
			break;
		case PTK_FACE:
			if (r.id >= PTK_FACES || (unsigned short)r.a >= PTK_POINTS ||
			    (unsigned short)r.b >= PTK_POINTS || (unsigned short)r.c >= PTK_POINTS)
				return -1;
			/* another colour alone does not change the order */
			dirty |= !s->face[r.id].op || s->face[r.id].a != r.a || s->face[r.id].b != r.b ||
				 s->face[r.id].c != r.c;
			s->face[r.id] = r;
			break;
		case PTK_ERASE:
			if (r.id >= PTK_FACES)
				return -1;
			dirty |= s->face[r.id].op != 0;
			s->face[r.id].op = 0;
			break;
		case PTK_CAMERA:
			s->camera = r;
			break;
		case PTK_MASK:		/* ROP 0x6A on the colour: D ^ (P & S) */
			if (r.id >= PTK_FACES || !s->face[r.id].op)
				return -1;
			s->face[r.id].color ^= r.color & (unsigned short)r.a;
			break;
		default:
			return -1;
		}
	}
	for (i = 0; i < PTK_FACES; i++) {
		const struct ptk_record *f = &s->face[i];

		if (f->op && (!s->point[f->a].op || !s->point[f->b].op || !s->point[f->c].op))
			return -1;
	}
	s->ready = 1;
	s->sequence = h.sequence;
	s->sky = h.sky;
	p->now = *s;
	p->dirty = dirty;
	return 0;
}

/* --- The tree of planes */

static double side(const struct piece *q, const struct corner *c)
{
	return q->nx * c->x + q->ny * c->y + q->nz * c->z - q->d;
}

/* -1: no memory, -2: no area */
static int add(struct ptk *p, const struct corner v[3], const struct piece *plane, int face)
{
	struct piece *q;
	double ax = v[1].x - v[0].x, ay = v[1].y - v[0].y, az = v[1].z - v[0].z;
	double bx = v[2].x - v[0].x, by = v[2].y - v[0].y, bz = v[2].z - v[0].z;
	double nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
	double length = sqrt(nx * nx + ny * ny + nz * nz);

	if (length < 1e-9)
		return -2;
	if (p->pieces == p->room) {
		int room = p->room ? 2 * p->room : 1024;

		q = realloc(p->piece, room * sizeof(*q));
		if (!q)
			return -1;
		p->piece = q;
		p->room = room;
	}
	q = &p->piece[p->pieces];
	if (plane) {		/* a part of a face keeps its exact plane */
		*q = *plane;
	} else {
		q->nx = nx / length;
		q->ny = ny / length;
		q->nz = nz / length;
		q->d = q->nx * v[0].x + q->ny * v[0].y + q->nz * v[0].z;
	}
	memcpy(q->v, v, sizeof(q->v));
	q->face = face;
	q->front = q->back = q->same = -1;
	return p->pieces++;
}

/* The part of piece i on one side of the plane of `at`, as up to two pieces in front of *list. */
static int cut(struct ptk *p, int at, int i, double sign, int *list)
{
	struct piece plane = p->piece[at], old = p->piece[i];
	struct corner c[4], t[3];
	int k, n = 0;

	for (k = 0; k < 3; k++) {
		const struct corner *a = &old.v[k], *b = &old.v[(k + 1) % 3];
		double da = sign * side(&plane, a), db = sign * side(&plane, b);

		if (da >= -FLAT)
			c[n++] = *a;
		if ((da > FLAT && db < -FLAT) || (da < -FLAT && db > FLAT)) {
			double m = da / (da - db);

			c[n].x = a->x + m * (b->x - a->x);
			c[n].y = a->y + m * (b->y - a->y);
			c[n++].z = a->z + m * (b->z - a->z);
		}
	}
	for (k = 1; k + 1 < n; k++) {
		int new;

		t[0] = c[0];
		t[1] = c[k];
		t[2] = c[k + 1];
		new = add(p, t, &old, old.face);
		if (new == -1)
			return -1;
		if (new >= 0) {
			p->piece[new].same = *list;
			*list = new;
		}
	}
	return 0;
}

/* Moves the piece whose plane cuts the fewest others to the head of the list. It looks at some of
 * them only: the work grows with the length of the list. */
static int choose(struct ptk *p, int list)
{
	int i, j, k, n = 0, step, best = list, before = -1, prev = -1, least = 1 << 30;

	for (i = list; i >= 0; i = p->piece[i].same)
		n++;
	step = n / CANDIDATES + 1;
	for (i = list, n = 0; i >= 0; prev = i, i = p->piece[i].same, n++) {
		int cuts = 0;

		if (n % step)
			continue;
		for (j = list; j >= 0 && cuts < least; j = p->piece[j].same) {
			int sides = 0;

			for (k = 0; k < 3; k++) {
				double s = side(&p->piece[i], &p->piece[j].v[k]);

				sides |= s > FLAT ? 1 : s < -FLAT ? 2 : 0;
			}
			cuts += sides == 3;
		}
		if (cuts < least) {
			least = cuts;
			best = i;
			before = prev;
		}
	}
	if (before >= 0) {
		p->piece[before].same = p->piece[best].same;
		p->piece[best].same = list;
	}
	return best;
}

/* Makes a tree of a list (linked by `same`): one piece divides the others. The depth is at
 * most the number of pieces; faces are short lists in practice. */
static int build(struct ptk *p, int list)
{
	int i, next, front = -1, back = -1, same = -1, k;

	if (list < 0)
		return -1;
	list = choose(p, list);
	for (i = p->piece[list].same; i >= 0; i = next) {
		double least = 0, most = 0;

		next = p->piece[i].same;
		for (k = 0; k < 3; k++) {
			double s = side(&p->piece[list], &p->piece[i].v[k]);

			least = s < least ? s : least;
			most = s > most ? s : most;
		}
		if (least >= -FLAT && most <= FLAT) {
			p->piece[i].same = same;
			same = i;
		} else if (least >= -FLAT) {
			p->piece[i].same = front;
			front = i;
		} else if (most <= FLAT) {
			p->piece[i].same = back;
			back = i;
		} else if (cut(p, list, i, 1, &front) || cut(p, list, i, -1, &back)) {
			return -2;
		}
	}
	p->piece[list].same = same;
	front = build(p, front);
	back = build(p, back);
	if (front == -2 || back == -2)
		return -2;
	p->piece[list].front = front;
	p->piece[list].back = back;
	return list;
}

static int rebuild(struct ptk *p)
{
	const struct scene *s = &p->now;
	int i, k, list = -1;

	p->pieces = 0;
	for (i = PTK_FACES - 1; i >= 0; i--) {
		const struct ptk_record *f = &s->face[i];
		const struct ptk_record *r[3];
		struct corner v[3];
		int new;

		if (!f->op)
			continue;
		r[0] = &s->point[f->a];
		r[1] = &s->point[f->b];
		r[2] = &s->point[f->c];
		for (k = 0; k < 3; k++) {
			v[k].x = r[k]->a;
			v[k].y = r[k]->b;
			v[k].z = r[k]->c;
		}
		new = add(p, v, NULL, i);
		if (new == -1)
			return -1;
		if (new >= 0) {
			p->piece[new].same = list;
			list = new;
		}
	}
	p->root = build(p, list);
	p->builds++;
	return p->root == -2 ? -1 : 0;
}

/* --- Drawing */

static int triangle(struct vs3d *g, const struct corner *v, const struct ptk_record *cam, unsigned color)
{
	struct corner q[4];
	struct vs3d_vertex s[4], t[3];
	int i, n = 0;

	for (i = 0; i < 3; i++) {
		const struct corner *a = &v[i], *b = &v[(i + 1) % 3];
		double za = a->z - cam->c - PTK_NEAR, zb = b->z - cam->c - PTK_NEAR;

		if (za >= 0)
			q[n++] = *a;
		if ((za < 0) != (zb < 0)) {
			double m = za / (za - zb);

			q[n].x = a->x + m * (b->x - a->x);
			q[n].y = a->y + m * (b->y - a->y);
			q[n++].z = cam->c + PTK_NEAR;
		}
	}
	for (i = 0; i < n; i++) {
		double scale = FOCAL / (q[i].z - cam->c);

		memset(&s[i], 0, sizeof(s[i]));
		s[i].x = 160 + scale * (q[i].x - cam->a);
		s[i].y = 120 - scale * (q[i].y - cam->b);
		s[i].r = (color >> 11) << 3;		/* 5 bits; the lowest of green is lost */
		s[i].g = (color >> 6 & 31) << 3;
		s[i].b = (color & 31) << 3;
	}
	for (i = 1; i + 1 < n; i++) {
		t[0] = s[0];
		t[1] = s[i];
		t[2] = s[i + 1];
		if (vs3d_triangle(g, t, -1))
			return -1;
	}
	return 0;
}

/* Far to near: first what is behind the plane, seen from the camera. */
static int walk(struct ptk *p, struct vs3d *g, int at)
{
	const struct scene *s = &p->now;
	struct corner eye = { s->camera.a, s->camera.b, s->camera.c };
	int n, i, in_front;

	if (at < 0)
		return 0;
	in_front = side(&p->piece[at], &eye) > 0;
	if (walk(p, g, in_front ? p->piece[at].back : p->piece[at].front))
		return -1;
	/* In one plane the face with the lowest number wins, so it comes last. */
	if (p->piece[at].same < 0) {
		if (triangle(g, p->piece[at].v, &s->camera, s->face[p->piece[at].face].color))
			return -1;
	} else {
		int last = PTK_FACES;

		do {
			for (i = at, n = -1; i >= 0; i = p->piece[i].same)
				if (p->piece[i].face < last && p->piece[i].face > n)
					n = p->piece[i].face;
			for (i = at; i >= 0 && n >= 0; i = p->piece[i].same)
				if (p->piece[i].face == n &&
				    triangle(g, p->piece[i].v, &s->camera, s->face[n].color))
					return -1;
			last = n;
		} while (n >= 0);
	}
	return walk(p, g, in_front ? p->piece[at].front : p->piece[at].back);
}

int ptk_draw(struct ptk *p, struct vs3d *g)
{
	const struct ptk_record none = { 0 };
	struct corner sky[2][3] = { { { -160, 120, 160 }, { 160, 120, 160 }, { 160, -120, 160 } },
				    { { -160, 120, 160 }, { 160, -120, 160 }, { -160, -120, 160 } } };

	if (!p->now.ready)
		return -1;
	if (p->dirty && rebuild(p))
		return -1;
	p->dirty = 0;
	return triangle(g, sky[0], &none, p->now.sky) || triangle(g, sky[1], &none, p->now.sky) ||
	       walk(p, g, p->root) ? -1 : 0;
}

void ptk_stats(const struct ptk *p, struct ptk_stats *out)
{
	int i;

	memset(out, 0, sizeof(*out));
	for (i = 0; i < PTK_FACES; i++)
		out->faces += p->now.face[i].op != 0;
	out->pieces = p->pieces;
	out->builds = p->builds;
}
