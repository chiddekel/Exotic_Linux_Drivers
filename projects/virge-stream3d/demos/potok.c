/* SPDX-License-Identifier: MIT
 * Runs a .PTK stream through Potok, from a file or from a program that is still writing it.
 *	vs3d-potok [--on virge|cpu] [--way NAME] [--pace N] [--shot FILE] [FILE.PTK] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../engine/ptk.h"

int main(int argc, char **argv)
{
	static unsigned char frame[PTK_BYTES(PTK_RECORDS)];
	static unsigned short px[POTOK_WIDTH * POTOK_HEIGHT];
	const char *on = NULL, *shot = NULL, *path = NULL;
	struct ptk_header h;
	struct ptk_stats st;
	struct ptk *p = ptk_open();
	struct potok_options o = { 0 };
	struct potok *g;
	FILE *in = stdin;
	unsigned n = 0, bytes = 0;
	size_t got;
	int i, pace = 2, bad = 0;

	for (i = 1; i < argc; i++) {
		if (argv[i][0] != '-')
			path = argv[i];
		else if (i + 1 == argc)
			goto usage;
		else if (!strcmp(argv[i], "--on"))
			on = argv[++i];
		else if (!strcmp(argv[i], "--way"))
			o.way = argv[++i];
		else if (!strcmp(argv[i], "--pace"))
			pace = atoi(argv[++i]);
		else if (!strcmp(argv[i], "--shot"))
			shot = argv[++i];
		else
			goto usage;
	}
	if (!p || !potok_find(on) || pace < 1 || pace > 8)
		goto usage;
	if (path && !(in = fopen(path, "rb"))) {
		perror(path);
		return 1;
	}
	o.retraces = pace;
	g = potok_open(potok_find(on), &o);
	if (!g)
		return 1;
	while (!bad && (got = fread(&h, 1, sizeof(h), in)) != 0) {
		bad = got != sizeof(h) || h.records > PTK_RECORDS ||
		      fread(frame + sizeof(h), sizeof(struct ptk_record), h.records, in) != h.records;
		memcpy(frame, &h, sizeof(h));
		if (bad || ptk_frame(p, frame, PTK_BYTES(h.records))) {
			fprintf(stderr, "vs3d-potok: frame %u is damaged or out of sequence\n", n);
			bad = 1;
			break;
		}
		bad = potok_begin(g) || ptk_draw(p, g) || potok_commit(g);
		bytes += PTK_BYTES(h.records);
		n++;
	}
	bad = bad || !n || potok_observe(g, px);	/* also waits for the last state */
	if (!bad && shot) {
		FILE *f = fopen(shot, "wb");

		if (f) {
			fprintf(f, "P6 %d %d 255\n", POTOK_WIDTH, POTOK_HEIGHT);
			for (i = 0; i < POTOK_WIDTH * POTOK_HEIGHT; i++) {
				fputc((px[i] >> 10 & 31) << 3, f);
				fputc((px[i] >> 5 & 31) << 3, f);
				fputc((px[i] & 31) << 3, f);
			}
		}
		bad = !f || fclose(f);
	}
	potok_close(g);
	ptk_stats(p, &st);
	printf("%u frames, %.1f bytes of scene per frame, %u faces in %u pieces, sorted %u times\n", n,
	       n ? (double)bytes / n : 0, st.faces, st.pieces, st.builds);
	printf("VS3D-RESULT pass=%d fail=%d\n", !bad, bad);
	ptk_close(p);
	return bad;
usage:
	fprintf(stderr, "usage: vs3d-potok [--on virge|cpu] [--way NAME] [--pace N] [--shot FILE] [FILE.PTK]\n");
	return 2;
}
