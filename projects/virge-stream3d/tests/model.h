/* SPDX-License-Identifier: MIT
 * Software for tests: an S3d engine that executes register packets, and an independent
 * reference rasterizer that knows only pixel centres and planes. */
#ifndef MODEL_H
#define MODEL_H
#include "../lib/setup.h"

/* Executes validated packets on a 2 MiB video memory image. Returns drawn triangles. */
int model_run(unsigned char *vram, unsigned dest, const unsigned *cmd, unsigned n);

/* coverage[y * 320 + x] is increased for each pixel whose centre is inside; color (may be
 * NULL) receives ZRGB1555. tex: 128x128 texels or NULL for Gouraud. */
void reference(const struct vs3d_vertex v[3], const unsigned short *tex,
	       unsigned char *coverage, unsigned short *color);
#endif
