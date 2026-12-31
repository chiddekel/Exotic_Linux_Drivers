/* SPDX-License-Identifier: MIT
 * libvs3d: frames of screen-space triangles on an S3 ViRGE through /dev/vs3d.
 *
 *	struct vs3d *g = vs3d_open(vs3d_config_find("ALL"));
 *	int tex = vs3d_texture(g, pixels);		// 128x128 ARGB1555, kept by the caller
 *	vs3d_begin(g);
 *	vs3d_triangle(g, v, tex);			// tex < 0: Gouraud shaded
 *	vs3d_end(g);
 *	vs3d_finish(g);
 *	vs3d_close(g);
 *
 * Calls that fail print the reason and what to do to stderr and return -1 (or NULL). */
#ifndef VS3D_H
#define VS3D_H

#include "setup.h"
#include "../driver/vs3d_ioctl.h"

enum { VS3D_RELOAD, VS3D_CACHE, VS3D_PREFETCH };

/* The five mechanisms of the experiment, one switch each. */
struct vs3d_config {
	const char *name;
	int dma;		/* 1: submit=dma, 0: submit=paced */
	int frames;		/* 2: prepare a frame while the previous one draws */
	int tex;		/* VS3D_RELOAD, VS3D_CACHE, VS3D_PREFETCH */
	int irq;		/* 1: wait=irq, 0: wait=poll */
	int overlap;		/* 1: upload textures while the previous frame draws */
	int sync;		/* wait for idle after each triangle */
	const char *versus;	/* configuration it is compared with */
	int clock;		/* 1: buffers change and frames begin at the retrace */
};

extern const struct vs3d_config vs3d_configs[];	/* 15, ends with name == NULL */
const struct vs3d_config *vs3d_config_find(const char *name);
/* NULL, or what is wrong and how to fix it. */
const char *vs3d_config_problem(const struct vs3d_config *c);

#define VS3D_MAX_TEXTURES 512
#define VS3D_FRAME_TEXTURES 24	/* so that two frames always fit into 48 slots */
/* More are possible, up to VS3D_TEX_SLOTS. If they do not fit beside those of the frame before, the
 * library waits for that frame. */

struct vs3d_counters {
	unsigned frames, triangles;
	unsigned uploads, prefetches, cache_hits;
	unsigned overlapped;	/* uploads with the engine busy before and after */
	unsigned blocked;	/* uploads that had to wait for a frame */
	unsigned slots;		/* texture slots in use now, of VS3D_TEX_SLOTS */
	double pixels;		/* drawn, also those that later triangles cover */
	double gap_ns;		/* card without work between two frames, sum */
	double latency_ns;	/* begin of a frame to its completion, sum */
	double upload_ns, submit_ns, wait_ns;	/* time of the CPU in calls to the driver */
	unsigned shown;		/* frames with a clock that are known to be on the screen */
	unsigned late;		/* of them, shown later than vs3d_pace() asks for */
};

struct vs3d;

struct vs3d *vs3d_open(const struct vs3d_config *c);
void vs3d_close(struct vs3d *g);
int vs3d_fd(struct vs3d *g);
int vs3d_uv_shift(struct vs3d *g);
unsigned vs3d_fence(struct vs3d *g);	/* of the last frame */
void vs3d_frame_limit(struct vs3d *g, int textures);	/* of one frame, 24 at first */
int vs3d_configure(struct vs3d *g, const struct vs3d_config *c);	/* also empties the cache */
/* After EIO: waiting frames are lost, textures are uploaded again when needed. */
int vs3d_reset(struct vs3d *g);
void vs3d_vsync(struct vs3d *g, int on);
/* With `clock`: a new frame every `retraces` retraces, 1 to 8. 2 is 30 per second. */
void vs3d_pace(struct vs3d *g, int retraces);

/* Frames of `margin` more columns on both sides, so that vs3d_motion() can move them. The lowest
 * `hud` lines of the screen show vs3d_hud() instead. zoom: the picture can also be enlarged.
 * All 0: the normal mode. Coordinates stay those of the screen. Empties the cache. */
int vs3d_wide(struct vs3d *g, int margin, int hud, int zoom);
/* Needs a configuration with `clock`. Pixels to the right, and columns less, that the screen
 * shows of the next frame: at its first retrace, and the change with every retrace after it. */
int vs3d_motion(struct vs3d *g, double pan, double pan_step, double zoom, double zoom_step);
int vs3d_hud(struct vs3d *g, const unsigned short *pixels);	/* 320 x hud, ZRGB1555 */
/* Without DMA: do not repeat values that the registers of the card already have. */
void vs3d_delta(struct vs3d *g, int on);

int vs3d_texture(struct vs3d *g, const unsigned short *pixels);
int vs3d_begin(struct vs3d *g);
int vs3d_triangle(struct vs3d *g, const struct vs3d_vertex v[3], int tex);
/* The texture times r, g, b of the vertices (255: unchanged). */
int vs3d_triangle_lit(struct vs3d *g, const struct vs3d_vertex v[3], int tex);
/* The same without the texels whose alpha is 0. */
int vs3d_triangle_key(struct vs3d *g, const struct vs3d_vertex v[3], int tex);
/* No texture; alpha 0 to 255: how much of the picture the colour covers. */
int vs3d_triangle_mix(struct vs3d *g, const struct vs3d_vertex v[3], double alpha);
/* 128x128 pixels of video memory without a copy outside it: written by vs3d_op(), used like a
 * texture. Keeps its slot until vs3d_surface_free(). Empty after vs3d_reset() and vs3d_wide(). */
int vs3d_surface(struct vs3d *g);
void vs3d_surface_free(struct vs3d *g, int tex);
/* Between begin and end. A rectangle for the 2D engine before or after all triangles of the frame,
 * see struct vs3d_op; dst and src are VS3D_PREVIOUS, VS3D_CURRENT or vs3d_slot() of a texture. */
int vs3d_slot(struct vs3d *g, int tex);
int vs3d_op(struct vs3d *g, const struct vs3d_op *o);
int vs3d_end(struct vs3d *g);
/* After changing the pixels of a texture; not between vs3d_begin() and vs3d_end(). */
void vs3d_texture_changed(struct vs3d *g, int tex);
int vs3d_is_resident(struct vs3d *g, int tex);	/* 1: drawing it needs no upload */
/* Textures of a coming frame; used only with VS3D_PREFETCH, after vs3d_end(). */
int vs3d_hint(struct vs3d *g, const int *tex, int n);
int vs3d_finish(struct vs3d *g);		/* wait for all frames */
int vs3d_read(struct vs3d *g, unsigned short *pixels);	/* the last frame, 320x240 */
void vs3d_counters(struct vs3d *g, struct vs3d_counters *out);	/* and clear */

#endif
