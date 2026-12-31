/* SPDX-License-Identifier: MIT */
#include "../demos/scene.h"
#include "../lib/vs3d.h"

typedef char same_point[sizeof(struct scene_point) == sizeof(struct vs3d_vertex) ? 1 : -1];
typedef struct vs3d_vertex vertex;

int scene_form(void *to, const unsigned short *pixels) { return vs3d_texture(to, pixels); }

int scene_triangle(void *to, const struct scene_point v[3], int form)
{
	return vs3d_triangle(to, (const vertex *)v, form);
}
