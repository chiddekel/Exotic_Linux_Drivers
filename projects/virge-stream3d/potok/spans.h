/* SPDX-License-Identifier: MIT
 * Links of a state of 8 bit numbers, carried out by the processor: a convex polygon that shows a part
 * of a form of 256x256 numbers. For games whose polygon function is known, but whose picture has to
 * stay in memory, because the game itself goes on drawing in it. The laws are FORM and HOLES. */
#ifndef POTOK_SPANS_H
#define POTOK_SPANS_H

struct spans_state {
	unsigned char *to;
	int width, height;	/* bytes per line = width */
};

/* n corners in the order that has the inside on the right; u and v have 16 bits behind the point.
 * holes = 0: every number is drawn; both ends of an edge belong to the polygon.
 * holes = 1: 0 is a hole; the last line belongs to the next polygon. */
void spans_polygon(const struct spans_state *s, const int (*at)[2], int n, const int *u, const int *v,
		   const unsigned char *form, int holes);
#endif
