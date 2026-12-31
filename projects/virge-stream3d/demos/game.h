/* SPDX-License-Identifier: MIT
 * Rules of the walk demo: move, do not pass walls, collect all crystals. No drawing. */
#ifndef GAME_H
#define GAME_H
#include "../engine/engine.h"

struct game {
	const struct world *w;
	struct world_camera cam;
	struct world_object left[V3D_MAX_OBJECTS];
	int crystals;		/* not collected yet */
	double time;
};

void game_start(struct game *s, const struct world *w);
/* walk, strafe, turn: -1 to 1 */
void game_step(struct game *s, double dt, double walk, double strafe, double turn);
/* The same without a player: the shortest way to the nearest crystal. */
void game_auto(struct game *s, double dt);
/* How the picture of `to` moves with every retrace if the camera goes on as it did from `from`
 * to `to` during `retraces` of them. For potok_view(). */
void game_motion(const struct world *w, const struct world_camera *from, const struct world_camera *to,
		 double retraces, double *pan_step, double *zoom_step);
#endif
