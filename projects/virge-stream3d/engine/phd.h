/* SPDX-License-Identifier: MIT
 * Turns the polygon list of a DOS game into a transition of Potok. The software renderer of the game (Tomb
 * Raider, 1996) sorts a list of screen polygons for each picture and then fills them with the CPU.
 * This file reads the same list from the memory of the game and gives links to Potok.
 * The game is not changed and nothing of it is contained here; see docs/games.md. */
#ifndef PHD_H
#define PHD_H
#include "../potok/potok.h"

#define PHD_PAGES 32		/* texture pages of 256x256 pixels, 8 bits */
#define PHD_MAX_ITEMS 8000

/* Where the game keeps its data. The pointers are those of the game, valid in this process. */
struct phd_scene {
	const unsigned (*item)[2];	/* address of the record, depth; far ones first */
	int items;
	const unsigned char *const *page;	/* PHD_PAGES pointers, NULL: not used */
	const unsigned char *sprite;	/* 16 bytes each: page, offset, width, height, ... */
	const unsigned char *light;	/* 32 tables of 256 colours; number 16 changes nothing */
	const unsigned char *palette;	/* of the level, 256 times r, g, b from 0 to 63 */
	const unsigned char *shown;	/* on the screen now: differs while it fades */
	const unsigned char *picture;	/* what the game drew itself below the polygons */
	int width, height;		/* of that picture */
	int left, top;			/* of the 3D view in it */
	int below;		/* what potok_keep() gave: it is below the polygons, not `picture`; -1: no */
	int shade;		/* with it: number of the table in `light` */
};

struct phd_stats {
	unsigned frames, polygons, triangles, unknown, tiles, pictures, recalled;
	unsigned bright, corners;	/* corners lighter than the texture, which no law can show */
};

struct phd;
struct phd *phd_open(void);
void phd_close(struct phd *p);
void phd_new_textures(struct phd *p);	/* after another level was loaded */
/* Between potok_begin() and potok_commit(). -1: the list is not understood, do not commit. */
int phd_draw(struct phd *p, struct potok *g, const struct phd_scene *s);
void phd_stats(struct phd *p, struct phd_stats *out);	/* and clears them */
#endif
