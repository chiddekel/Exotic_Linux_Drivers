/* SPDX-License-Identifier: MIT
 * Shows the PoC scene.	vs3d-corridor [virge|cpu] [scene] [frames] */
#include <stdio.h>
#include <stdlib.h>
#include "scene.h"
#include "../potok/potok.h"

int main(int argc, char **argv)
{
	static unsigned short last[POTOK_WIDTH * POTOK_HEIGHT];
	const struct potok_executor *how = potok_find(argc > 1 ? argv[1] : NULL);
	int frames = argc > 3 ? atoi(argv[3]) : 500, i, bad = 0;
	struct potok *p;
	struct scene s;

	if (!how) {
		fprintf(stderr, "usage: vs3d-corridor [virge|cpu] [scene] [frames]\n");
		return 2;
	}
	p = potok_open(how, NULL);
	if (!p)
		return 1;
	bad = scene_open(&s, p, argc > 2 ? argv[2] : "medium");
	for (i = 0; i < frames && !bad; i++)
		bad = potok_begin(p) || scene_draw(&s, p, i) || potok_commit(p);
	bad = bad || potok_observe(p, last);	/* waits for the last state */
	potok_close(p);
	return bad ? 1 : 0;
}
