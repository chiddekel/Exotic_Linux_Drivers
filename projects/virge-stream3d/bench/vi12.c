/* Host-only A/B test. Build with bench/vi12.sh. No card or game required. */
#include <stdio.h>
#include <time.h>
#include "../engine/phd.c"

static unsigned char pal[768], shown[768], light[8192];
static const unsigned char *pages[PHD_PAGES];
static struct phd state;
static struct phd_scene scene;
static double run(int fade)
{
	int i, count = 300000;
	clock_t start = clock();
	for (i = 0; i < count; i++) {
		if (fade)
			shown[i % 768] ^= 1;
		look_at_palette(&state);
		__asm__ volatile("" ::: "memory");
	}
	return (clock() - start) * 1e9 / CLOCKS_PER_SEC / count;
}

int main(int argc, char **argv)
{
	unsigned i;
	(void)argv;
	scene.palette = pal;
	scene.shown = shown;
	scene.page = pages;
	scene.light = light;
	state.s = &scene;
	for (i = 0; i < sizeof(light); i++)
		light[i] = i;
	if (argc > 1) {
		for (i = 0; i < 4096; i++) {
			if (i % 3 == 1)
				pal[i % 768] ^= 37;
			if (i % 5 == 1)
				shown[i % 768] ^= 29;
			if (i % 7 == 1)
				pages[0] = pages[0] ? NULL : light;
			look_at_palette(&state);
			fwrite(&state.r, sizeof(double), 1, stdout);
			fwrite(&state.g, sizeof(double), 1, stdout);
			fwrite(&state.b, sizeof(double), 1, stdout);
			fwrite(state.color, 1, sizeof(state.color), stdout);
		}
		return ferror(stdout);
	}
	for (i = 0; i < 768; i++)
		pal[i] = shown[i] = i & 63;
	for (i = 0; i < 2; i++)
		printf("%.1f ", run(i));
	puts("");
	return 0;
}
