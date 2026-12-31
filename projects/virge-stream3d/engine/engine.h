/* SPDX-License-Identifier: MIT
 * Draws a world that is larger than the video memory and larger than the RAM cache.
 *
 *	struct world *w = world_open(p, "level01.v3d", NULL);
 *	while (running) {
 *		world_tick(w, &camera);		// what is visible, what to load
 *		potok_begin(p);
 *		world_draw(w, objects, n);
 *		potok_commit(p);
 *	}
 *	world_close(w);
 *
 * A thread reads the file. The drawing loop never waits for it: a texture that is not there yet
 * is replaced by its average colour, and a detailed mesh by the simple one. */
#ifndef VS3D_ENGINE_H
#define VS3D_ENGINE_H
#include "format.h"
#include "../potok/potok.h"

#define WORLD_FOCAL 200.0	/* pixels: a view of 77 degrees */

struct world_camera { double x, y, z, yaw; };	/* y is up; yaw 0 looks along z */

struct world_config {
	int pages;		/* RAM cache, pages of 32 KiB; default 96 */
	int uploads;		/* textures sent to the card per frame at most; default 4 */
	int detail;		/* sectors nearer than this use the full mesh; default 2 */
	int disk_ms;		/* tests: extra time of each read */
	int margin;		/* draw this many columns more on both sides, see the options of Potok */
	int wait;		/* load all wanted assets inside the tick, for repeatable pictures */
};

/* An octahedron, for example something to collect. It must stay inside its cell. */
struct world_object { double x, y, z, size, turn; int r, g, b; };

struct world_stats {
	/* the last frame */
	unsigned sectors, quads;	/* drawn */
	unsigned textured, plain;	/* sector sides with their texture, and with its average colour */
	/* since the last call */
	unsigned loads, evictions, errors;	/* assets */
	unsigned pages;		/* in use now */
};

/* cfg NULL: defaults. Each page takes one of the POTOK_FORMS forms of `p`, also after
 * world_close(), so open one world for each potok_open(). */
struct world *world_open(struct potok *p, const char *path,
				   const struct world_config *cfg);
void world_close(struct world *w);	/* before potok_close() */
int world_tick(struct world *w, const struct world_camera *cam);
int world_draw(struct world *w, const struct world_object *o, int n);
void world_stats(struct world *w, struct world_stats *out);

const struct v3d_header *world_header(const struct world *w);
const struct v3d_object *world_objects(const struct world *w);
/* Typical distance of what the camera sees, for potok_view(): a few rays through the cells, no
 * look at the picture. */
double world_depth(const struct world *w, const struct world_camera *cam);
int world_wall(const struct world *w, int cell_x, int cell_z);
#endif
