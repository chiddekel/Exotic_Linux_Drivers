/* Faster polygon functions for a game that draws by itself, see vs3d_fill.c. */
enum { VS3D_FILL_FIRST = 0x55575651 };	/* what such a function begins with */

/* Is there one at `at`, in memory `from` ... `to`? Then it is replaced. */
void vs3d_fill_look(char *at, const char *from, const char *to);
