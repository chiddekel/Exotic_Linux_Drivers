/* SPDX-License-Identifier: MIT
 * The PoC scene: a textured corridor with a fixed camera path. Same input every run. */
#ifndef SCENE_H
#define SCENE_H

/* Where the triangles go is chosen by the linker: demos/scene_potok.c for a program on Potok, or
 * bench/scene_card.c for measurements and tests of the card itself. */
struct scene_point { double x, y, u, v, r, g, b; };
int scene_form(void *to, const unsigned short *pixels);
int scene_triangle(void *to, const struct scene_point v[3], int form);	/* -1: colours */

#define SCENE_SIDE 128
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
int scene_open(struct scene *s, void *to, const char *name);
int scene_draw(struct scene *s, void *to, int frame);
void scene_close(struct scene *s);
#endif
