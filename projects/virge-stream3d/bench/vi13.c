/* Exercise below() with no rasterization. Compare all tile texels. */
#include <stdio.h>
#include <time.h>
#include "../engine/phd.c"
static struct potok_link link_out;
static unsigned picture[640 * 480 / 4];
static unsigned char palette[768], light[8192];
static const unsigned char *pages[PHD_PAGES];
struct potok_link *potok_link(struct potok *p, int law, int f)
{
	(void)p; (void)law; (void)f;
	return &link_out;
}
int potok_form(struct potok *p, const unsigned short *pixels)
{
	(void)p; (void)pixels;
	return 0;
}
void potok_changed(struct potok *p, int f) { (void)p; (void)f; }
int main(int argc, char **argv)
{
	struct phd_scene s = { 0 };
	struct phd *p = phd_open();
	int i, k, n;
	(void)argv;
	if (!p)
		return 1;
	s.palette = s.shown = palette;
	s.light = light;
	s.page = pages;
	s.picture = (unsigned char *)picture;
	s.below = -1;
	p->s = &s;
	for (i = 0; i < 640 * 480 / 4; i++)
		picture[i] = (unsigned)i * 1234567 + 1;
	for (i = 0; i < 768; i++)
		palette[i] = i & 63;
	for (k = 1; k <= 2; k++) {
		clock_t start = clock();
		s.width = 320 * k;
		s.height = 200 * k;
		n = argc > 1 ? 12 : 1200;
		for (i = 0; i < n; i++) {
			int j;
			if (argc > 1 && !(i % 3))
				palette[i] ^= 37;
			for (j = 0; j < s.width * s.height / 4; j += 64)
				picture[j] += 17;
			look_at_palette(p);
			if (below(p, NULL))
				return 1;
			if (argc > 1)
				for (j = 0; j < BACKS; j++)
					if (p->back[j].ready)
						fwrite(p->back[j].pixels, 2, TILE * TILE, stdout);
		}
		if (argc == 1)
			printf("%.2f ", (clock() - start) * 1e6 / CLOCKS_PER_SEC / n);
	}
	if (argc == 1) puts("");
	phd_close(p);
	return ferror(stdout);
}
