/* SPDX-License-Identifier: MIT */
#include <math.h>
#include <string.h>
#include "game.h"

#define EYE 1.1
#define SPEED 4.0		/* units per second */
#define TURN 2.2		/* radians per second */
#define RADIUS 0.35		/* distance kept from walls */

void game_start(struct game *s, const struct vs3d_world *w)
{
	const struct v3d_header *h = vs3d_world_header(w);
	const struct v3d_object *o = vs3d_world_objects(w);
	int i;

	memset(s, 0, sizeof(*s));
	s->w = w;
	s->cam.x = h->start_x / (double)V3D_UNIT;
	s->cam.y = EYE;
	s->cam.z = h->start_z / (double)V3D_UNIT;
	s->cam.yaw = h->start_angle * (2 * M_PI / 65536);
	s->crystals = h->objects;
	for (i = 0; i < h->objects; i++) {
		struct vs3d_object c = { o[i].x / (double)V3D_UNIT, 0.8, o[i].z / (double)V3D_UNIT,
					 0.25, 0, 90, 255, 230 };
		s->left[i] = c;
	}
}

static int blocked(const struct game *s, double x, double z)
{
	int i;

	for (i = 0; i < 4; i++)
		if (vs3d_world_wall(s->w, floor((x + (i & 1 ? RADIUS : -RADIUS)) / V3D_CELL),
				    floor((z + (i & 2 ? RADIUS : -RADIUS)) / V3D_CELL)))
			return 1;
	return 0;
}

static void move(struct game *s, double dx, double dz)
{
	int i;

	if (!blocked(s, s->cam.x + dx, s->cam.z))	/* one axis at a time: slide along walls */
		s->cam.x += dx;
	if (!blocked(s, s->cam.x, s->cam.z + dz))
		s->cam.z += dz;
	for (i = 0; i < s->crystals; i++) {
		s->left[i].turn = 2 * s->time + i;
		if (hypot(s->left[i].x - s->cam.x, s->left[i].z - s->cam.z) < 0.7)
			s->left[i--] = s->left[--s->crystals];
	}
}

void game_step(struct game *s, double dt, double walk, double strafe, double turn)
{
	double c, n;

	if (dt > 0.1)		/* a slow frame must not jump through a wall */
		dt = 0.1;
	s->time += dt;
	s->cam.yaw = fmod(s->cam.yaw + turn * TURN * dt, 2 * M_PI);
	c = cos(s->cam.yaw);
	n = sin(s->cam.yaw);
	move(s, SPEED * dt * (walk * n + strafe * c), SPEED * dt * (walk * c - strafe * n));
}

void game_auto(struct game *s, double dt)
{
	static const int step[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
	const struct v3d_header *h = vs3d_world_header(s->w);
	short from[V3D_MAX_CELLS * V3D_MAX_CELLS], queue[V3D_MAX_CELLS * V3D_MAX_CELLS];
	int width = h->width, here, goal = -1, head = 0, tail = 0, i, k;
	double tx, tz, turn;

	here = (int)(s->cam.z / V3D_CELL) * width + (int)(s->cam.x / V3D_CELL);
	memset(from, -1, sizeof(from));
	from[here] = here;
	queue[tail++] = here;
	while (head < tail && goal < 0) {
		int at = queue[head++];

		for (i = 0; i < s->crystals; i++)
			if ((int)(s->left[i].z / V3D_CELL) * width + (int)(s->left[i].x / V3D_CELL) == at)
				goal = at;
		for (k = 0; k < 4; k++) {
			int to = at + step[k][0] + step[k][1] * width;

			if (!vs3d_world_wall(s->w, to % width, to / width) && from[to] < 0) {
				from[to] = at;
				queue[tail++] = to;
			}
		}
	}
	if (goal < 0) {
		game_step(s, dt, 0, 0, 0.3);
		return;
	}
	while (from[goal] != here)
		goal = from[goal];
	tx = (goal % width + 0.5) * V3D_CELL - s->cam.x;
	tz = (goal / width + 0.5) * V3D_CELL - s->cam.z;
	turn = remainder(atan2(tx, tz) - s->cam.yaw, 2 * M_PI);
	k = fabs(turn) < 0.3;
	turn /= TURN * dt;
	game_step(s, dt, k ? fmin(1, hypot(tx, tz) / (SPEED * dt)) : 0, 0, fmax(-1, fmin(1, turn)));
}

void game_motion(const struct vs3d_world *w, const struct vs3d_camera *from, const struct vs3d_camera *to,
		 double retraces, double *pan_step, double *zoom_step)
{
	double s = sin(to->yaw), c = cos(to->yaw), dx = to->x - from->x, dz = to->z - from->z;
	double turn = remainder(to->yaw - from->yaw, 2 * M_PI), ahead = dx * s + dz * c, side = dx * c - dz * s;
	double depth = 1;

	*pan_step = *zoom_step = 0;
	if (retraces <= 0)
		return;
	if (ahead || side)
		depth = fmax(0.3, vs3d_world_depth(w, to));
	*pan_step = VS3D_FOCAL * (turn + side / depth) / retraces;
	/* The scanout cannot make a picture smaller, so walking backwards shows it unchanged. */
	*zoom_step = fmax(0, VS3D_WIDTH * ahead / depth / retraces);
}
