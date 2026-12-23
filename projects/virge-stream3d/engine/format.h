/* SPDX-License-Identifier: MIT
 * World file (.v3d), little endian. Written by tools/compile.c, read by engine/engine.c.
 *
 *	header, sectors[], textures[], cells[height][width], pvs[sectors][pvs_row], objects[],
 *	then the assets: meshes and 128x128 ARGB1555 textures
 *
 * A world is a grid of cells, 2 x 2 x 2 units each, wall or open. A sector is 4 x 4 cells. */
#ifndef V3D_FORMAT_H
#define V3D_FORMAT_H
#include <stdint.h>

#define V3D_MAGIC "V3D1"
#define V3D_CELL 2		/* units */
#define V3D_SECTOR 4		/* cells */
#define V3D_UNIT 128		/* coordinate steps in one unit */
#define V3D_MAX_CELLS 64	/* width and height; so at most 256 sectors */
#define V3D_MAX_TEXTURES 1024
#define V3D_MAX_OBJECTS 256
#define V3D_SECTOR_TEXTURES 8
#define V3D_PAGE 32768		/* largest asset, and one page of the RAM cache */

struct v3d_header {
	char magic[4];
	uint16_t width, height;		/* cells, multiples of V3D_SECTOR */
	uint16_t sectors, textures, objects, start_angle;	/* 65536 is a full turn */
	int16_t start_x, start_z;
	uint32_t dir_bytes, dir_hash;	/* everything between the header and the assets */
};

struct v3d_asset { uint32_t offset, size, hash; };

struct v3d_sector {
	struct v3d_asset low, full;	/* meshes; low is always in memory */
	uint16_t textures, tex[V3D_SECTOR_TEXTURES], pad;
};

struct v3d_texture {
	struct v3d_asset pixels;
	uint8_t r, g, b, pad;		/* average, drawn while the pixels are missing */
};

struct v3d_object { int16_t x, z; };

struct v3d_vertex {
	int16_t x, y, z, u, v;		/* y is up, u and v are texels */
	uint8_t r, g, b, pad;		/* baked light, 255: full */
};

struct v3d_quad {
	int8_t nx, ny, nz;		/* the side that is seen, 127: one */
	uint8_t tex;			/* index into v3d_sector.tex */
	struct v3d_vertex v[4];
};

struct v3d_mesh {
	uint16_t first[V3D_SECTOR * V3D_SECTOR + 1], pad;	/* quads of each cell */
	struct v3d_quad quad[];
};

static inline uint32_t v3d_hash(const void *data, uint32_t n)
{
	const uint8_t *p = data;
	uint32_t h = 2166136261u;

	while (n--)
		h = (h ^ *p++) * 16777619u;
	return h;
}

static inline uint32_t v3d_dir_bytes(const struct v3d_header *h)
{
	return h->sectors * sizeof(struct v3d_sector) + h->textures * sizeof(struct v3d_texture) +
	       h->width * h->height + h->sectors * ((h->sectors + 7) / 8) +
	       h->objects * sizeof(struct v3d_object);
}
#endif
