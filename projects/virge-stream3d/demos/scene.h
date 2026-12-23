/* SPDX-License-Identifier: MIT
 * The PoC scene: a textured corridor with a fixed camera path. Same input every run. */
#ifndef SCENE_H
#define SCENE_H
#include "../lib/vs3d.h"

#define SCENE_VERSION 1
#define SCENE_MAX_TEXTURES 512

struct scene {
	const char *name;
	int grid;		/* each wall section is grid x grid quads */
	unsigned hash;		/* generator version, grid and textures */
	int textures;		/* 96: 3 MiB, twice the texture memory of the card; 512: 16 MiB */
	int tex[SCENE_MAX_TEXTURES];
	unsigned short *pixels;
};

/* name: "small", "medium" or "large" triangles, or "16MB" of textures (medium triangles).
 * Prints an error and returns -1. */
int scene_open(struct scene *s, struct vs3d *g, const char *name);
int scene_draw(struct scene *s, struct vs3d *g, int frame);
void scene_close(struct scene *s);
#endif
