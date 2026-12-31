/* SPDX-License-Identifier: MIT */
#include <string.h>
#include "scene.h"
#include "../potok/potok.h"

int scene_form(void *to, const unsigned short *pixels) { return potok_form(to, pixels); }

int scene_triangle(void *to, const struct scene_point v[3], int form)
{
	struct potok_link *l = potok_link(to, form < 0 ? POTOK_COLOR : POTOK_FORM, form);
	int i;

	for (i = 0; i < 3; i++) {
		struct potok_point p = { v[i].x, v[i].y, v[i].u, v[i].v, v[i].r, v[i].g, v[i].b };

		l->p[i] = p;
	}
	return 0;
}
