/* SPDX-License-Identifier: MIT
 * Draws a world that is larger than the video memory and larger than the RAM cache.
 *
 *	struct vs3d_world *w = vs3d_world_open(g, "level01.v3d", NULL);
 *	while (running) {
 *		vs3d_stream_tick(w, &camera);		// what is visible, what to load
 *		vs3d_begin(g);
 *		vs3d_draw_visible(w, objects, n);
 *		vs3d_end(g);
 *	}
 *	vs3d_finish(g);
 *	vs3d_world_close(w);
 *
 * A thread reads the file. The drawing loop never waits for it: a texture that is not there yet
 * is replaced by its average colour, and a detailed mesh by the simple one. */
#ifndef VS3D_ENGINE_H
#define VS3D_ENGINE_H
#include "format.h"
#include "../lib/vs3d.h"

#define VS3D_FOCAL 200.0	/* pixels: a view of 77 degrees */

struct vs3d_camera { double x, y, z, yaw; };	/* y is up; yaw 0 looks along z */

struct vs3d_world_config {
	int pages;		/* RAM cache, pages of 32 KiB; default 96 */
	int uploads;		/* textures sent to the card per frame at most; default 4 */
	int detail;		/* sectors nearer than this use the full mesh; default 2 */
	int disk_ms;		/* tests: extra time of each read */
	int margin;		/* draw this many columns more on both sides, see vs3d_wide() */
	int wait;		/* load all wanted assets inside the tick, for repeatable pictures */
};

/* An octahedron, for example something to collect. It must stay inside its cell. */
struct vs3d_object { double x, y, z, size, turn; int r, g, b; };

struct vs3d_world_stats {
	/* the last frame */
	unsigned sectors, quads;	/* drawn */
	unsigned textured, plain;	/* sector sides with their texture, and with its average colour */
	/* since the last call */
	unsigned loads, evictions, errors;	/* assets */
	unsigned pages;		/* in use now */
};

/* cfg NULL: defaults. Each page takes one of the VS3D_MAX_TEXTURES textures of `g`, also after
 * vs3d_world_close(), so open one world for each vs3d_open(). */
struct vs3d_world *vs3d_world_open(struct vs3d *g, const char *path,
				   const struct vs3d_world_config *cfg);
void vs3d_world_close(struct vs3d_world *w);	/* after vs3d_finish() */
int vs3d_stream_tick(struct vs3d_world *w, const struct vs3d_camera *cam);
int vs3d_draw_visible(struct vs3d_world *w, const struct vs3d_object *o, int n);
void vs3d_world_stats(struct vs3d_world *w, struct vs3d_world_stats *out);

const struct v3d_header *vs3d_world_header(const struct vs3d_world *w);
const struct v3d_object *vs3d_world_objects(const struct vs3d_world *w);
/* Typical distance of what the camera sees, for vs3d_motion(): a few rays through the cells, no
 * look at the picture. */
double vs3d_world_depth(const struct vs3d_world *w, const struct vs3d_camera *cam);
int vs3d_world_wall(const struct vs3d_world *w, int cell_x, int cell_z);
#endif
