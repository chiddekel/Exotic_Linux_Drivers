/* SPDX-License-Identifier: MIT
 * Software for tests: an S3d engine that executes register packets, and an independent
 * reference rasterizer that knows only pixel centres and planes. */
#ifndef MODEL_H
#define MODEL_H
#include "../lib/setup.h"
#include "../driver/vs3d_core.h"

/* Executes validated packets on a 2 MiB video memory image. Returns drawn triangles. */
int model_run(unsigned char *vram, unsigned dest, const unsigned *cmd, unsigned n);

extern int model_pitch;		/* bytes; 640 */
extern int model_clobber;	/* 1: a triangle changes TXS and TYS, which breaks register delta */

/* The 320x480 pixels on the monitor, with the counters of the data book (sec. 10.2.2). */
void model_scanout(const unsigned char *vram, unsigned buffer, const struct vs3d_wide *w,
		   const struct vs3d_scan *s, unsigned short *out);

/* coverage[y * 320 + x] is increased for each pixel whose centre is inside; color (may be
 * NULL) receives ZRGB1555. tex: 128x128 texels or NULL for Gouraud. */
void reference(const struct vs3d_vertex v[3], const unsigned short *tex,
	       unsigned char *coverage, unsigned short *color);
#endif
