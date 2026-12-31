/* SPDX-License-Identifier: MIT
 * Runs Potok on an S3 ViRGE: triangles of its 3D engine, forms in its memory. The only file
 * between the games and the card. */
#include <stddef.h>
#include "potok.h"
#include "../lib/vs3d.h"

/* Points are given to the card library without copying them. */
typedef char same_point[sizeof(struct potok_point) == sizeof(struct vs3d_vertex) ? 1 : -1];
typedef struct vs3d_vertex vertex;	/* read in another file only */

static void *open_card(const struct potok_options *o)
{
	struct vs3d *g = vs3d_open(vs3d_config_find("ALL+clock"));

	if (!g)
		return NULL;
	vs3d_pace(g, o->retraces ? o->retraces : 1);
	vs3d_frame_limit(g, o->forms ? o->forms : VS3D_FRAME_TEXTURES);
	return g;
}

static void close_card(void *x) { vs3d_close(x); }
static int form(void *x, const unsigned short *pixels) { return vs3d_texture(x, pixels); }
static void changed(void *x, int tex) { vs3d_texture_changed(x, tex); }
static int begin(void *x) { return vs3d_begin(x); }

static int links(void *x, const struct potok_link *l, int n)
{
	int bad = 0;

	for (; n-- && !bad; l++) {
		const vertex *v = (const vertex *)l->p;

		switch (l->law) {
		case POTOK_COLOR:
			bad = vs3d_triangle(x, v, -1);
			break;
		case POTOK_FORM:
			bad = vs3d_triangle(x, v, l->form);
			break;
		case POTOK_LIGHT:
			bad = vs3d_triangle_lit(x, v, l->form);
			break;
		case POTOK_HOLES:
			bad = vs3d_triangle_key(x, v, l->form);
			break;
		case POTOK_MIX:
			bad = vs3d_triangle_mix(x, v, l->cover);
			break;
		default:
			bad = -1;
		}
	}
	return bad;
}

static int commit(void *x) { return vs3d_end(x); }
static int observe(void *x, unsigned short *pixels) { return vs3d_read(x, pixels); }

static void stats(void *x, struct potok_stats *out)
{
	struct vs3d_counters c;

	vs3d_counters(x, &c);
	out->loads = c.uploads;
	out->shown = c.shown;
	out->late = c.late;
	out->area = c.pixels;
	out->load_ns = c.upload_ns;
	out->give_ns = c.submit_ns;
	out->wait_ns = c.wait_ns;
}

const struct potok_executor potok_virge = {
	"virge", open_card, close_card, form, changed, begin, links, commit, observe, stats
};
