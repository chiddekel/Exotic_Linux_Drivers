/* SPDX-License-Identifier: MIT
 * Shows the PoC scene.	vs3d-corridor [config] [scene] [frames] */
#include <stdio.h>
#include <stdlib.h>
#include "scene.h"

int main(int argc, char **argv)
{
	const struct vs3d_config *c = vs3d_config_find(argc > 1 ? argv[1] : "ALL-2");
	int frames = argc > 3 ? atoi(argv[3]) : 500, i, bad = 0;
	struct scene s;
	struct vs3d *g;

	if (!c) {
		fprintf(stderr, "unknown configuration; see vs3d-bench --list\n");
		return 2;
	}
	g = vs3d_open(c);
	if (!g)
		return 1;
	vs3d_vsync(g, c->frames == 1);	/* with two frames the next one may draw before the retrace */
	bad = scene_open(&s, g, argc > 2 ? argv[2] : "medium");
	for (i = 0; i < frames && !bad; i++)
		bad = vs3d_begin(g) || scene_draw(&s, g, i) || vs3d_end(g);
	if (!bad)
		bad = vs3d_finish(g);
	vs3d_close(g);
	return bad ? 1 : 0;
}
