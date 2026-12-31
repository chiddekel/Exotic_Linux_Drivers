/* SPDX-License-Identifier: MIT
 * Triangle setup: screen-space triangles to S3d register packets. No device access. */
#ifndef VS3D_SETUP_H
#define VS3D_SETUP_H

struct vs3d_vertex {
	double x, y;		/* pixels, origin at the top left corner of the screen */
	double u, v;		/* texels */
	double r, g, b;		/* 0..255 */
};

struct vs3d_cmdbuf {
	unsigned *dw;
	unsigned n, max;	/* dwords */
	int uv_shift;		/* position of the texel integer bits, see docs/registers.md */
	unsigned set, tex;	/* state already in the buffer */
	unsigned triangles;
	double pixels;		/* area of all triangles */
	int lit;		/* textures are multiplied by r, g, b */
	int key;		/* with lit: texels with alpha 0 are left out */
	double alpha;		/* without texture: 255 covers, less mixes with the picture */
	int overflow;
	int width, height;	/* of the picture; triangles are clipped to it */
	double left;		/* added to x: columns of the picture left of the screen */
};

void vs3d_cmdbuf_init(struct vs3d_cmdbuf *c, unsigned *dw, unsigned max, int uv_shift);

/* tex_base: VRAM offset of a 128x128 ARGB1555 texture, or 0 for a Gouraud triangle.
 * Clips to the picture, 320x240 unless width and height were changed; may emit up to six triangles or none. */
void vs3d_emit(struct vs3d_cmdbuf *c, const struct vs3d_vertex v[3], unsigned tex_base);

/* floor() for values that fit into an int. The one of the C library costs about as much as a
 * division on a Pentium, and the setup needs thirty for a triangle. */
static inline int vs3d_floor(double v)
{
	int i;

#ifdef __i386__
	__asm__ ("fistl %0" : "=m" (i) : "t" (v));	/* to the nearest, the default of the FPU */
	return i - (i > v);
#else
	i = v;
	return i - (i > v);
#endif
}

#endif
