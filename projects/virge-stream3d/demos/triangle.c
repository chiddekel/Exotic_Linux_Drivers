/* SPDX-License-Identifier: MIT
 * The smallest libvs3d program: one shaded and one textured triangle.
 *	vs3d-triangle [seconds] [image.ppm] */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "../lib/vs3d.h"

int main(int argc, char **argv)
{
	/* x, y in pixels; u, v in texels; r, g, b from 0 to 255 */
	const struct vs3d_vertex shaded[3] = {
		{ 160, 30, 0, 0, 248, 0, 0 }, { 280, 210, 0, 0, 0, 248, 0 }, { 40, 210, 0, 0, 0, 0, 248 },
	};
	const struct vs3d_vertex textured[3] = {
		{ 10, 10, 0, 0, 0, 0, 0 }, { 110, 10, 100, 0, 0, 0, 0 }, { 10, 110, 0, 100, 0, 0, 0 },
	};
	static unsigned short checker[128 * 128], image[VS3D_WIDTH * VS3D_HEIGHT];
	int i, tex;

	for (i = 0; i < 128 * 128; i++)
		checker[i] = ((i >> 4) ^ (i >> 11)) & 1 ? 0xffff : 0x8000 | 31 << 10;

	/* "ALL" uses all five mechanisms; vs3d-bench --list shows the other configurations. */
	struct vs3d *g = vs3d_open(vs3d_config_find("ALL"));
	if (!g)
		return 1;
	tex = vs3d_texture(g, checker);		/* uploaded when a frame needs it */

	if (vs3d_begin(g) ||
	    vs3d_triangle(g, shaded, -1) ||	/* -1: no texture */
	    vs3d_triangle(g, textured, tex) ||
	    vs3d_end(g) ||			/* give the frame to the card */
	    vs3d_read(g, image)) {		/* wait for it and copy it back */
		vs3d_close(g);
		return 1;
	}
	sleep(argc > 1 ? atoi(argv[1]) : 3);
	vs3d_close(g);				/* text mode again */

	if (argc > 2) {
		FILE *f = fopen(argv[2], "wb");

		if (!f) {
			perror(argv[2]);
			return 1;
		}
		fprintf(f, "P6 %d %d 255\n", VS3D_WIDTH, VS3D_HEIGHT);
		for (i = 0; i < VS3D_WIDTH * VS3D_HEIGHT; i++) {
			fputc((image[i] >> 10 & 31) << 3, f);
			fputc((image[i] >> 5 & 31) << 3, f);
			fputc((image[i] & 31) << 3, f);
		}
		fclose(f);
	}
	printf("ok\n");
	return 0;
}
