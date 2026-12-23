/* SPDX-License-Identifier: MIT */
#include <string.h>
#include "vs3d.h"

const struct vs3d_config vs3d_configs[] = {
	/* name    dma fr  textures        irq over sync versus, clock */
	{ "BASE",   0, 1, VS3D_RELOAD,   0, 0, 0, NULL },
	{ "+1",     1, 1, VS3D_RELOAD,   0, 0, 0, "BASE" },
	{ "+2",     0, 2, VS3D_RELOAD,   0, 0, 0, "BASE" },
	{ "+3",     0, 1, VS3D_CACHE,    0, 0, 0, "BASE" },
	{ "+4",     0, 1, VS3D_RELOAD,   1, 0, 0, "BASE" },
	{ "+5",     0, 2, VS3D_RELOAD,   0, 1, 0, "+2" },
	{ "ALL",    1, 2, VS3D_CACHE,    1, 1, 0, "+3" },
	{ "ALL+p",  1, 2, VS3D_PREFETCH, 1, 1, 0, "ALL" },
	{ "ALL-1",  0, 2, VS3D_CACHE,    1, 1, 0, "ALL" },
	{ "ALL-2",  1, 1, VS3D_CACHE,    1, 0, 0, "ALL" },
	{ "ALL-3",  1, 2, VS3D_RELOAD,   1, 1, 0, "ALL" },
	{ "ALL-4",  1, 2, VS3D_CACHE,    0, 1, 0, "ALL" },
	{ "ALL-5",  1, 2, VS3D_CACHE,    1, 0, 0, "ALL" },
	{ "SYNC",   0, 1, VS3D_RELOAD,   0, 0, 1, "BASE" },
	{ "ALL+clock", 1, 2, VS3D_CACHE, 1, 1, 0, "ALL", 1 },
	{ NULL }
};

const struct vs3d_config *vs3d_config_find(const char *name)
{
	const struct vs3d_config *c;

	for (c = vs3d_configs; c->name; c++)
		if (!strcmp(c->name, name))
			return c;
	return NULL;
}

const char *vs3d_config_problem(const struct vs3d_config *c)
{
	if (c->frames != 1 && c->frames != 2)
		return "frames must be 1 or 2";
	if (c->overlap && c->frames != 2)
		return "overlap needs frames=2";
	if (c->sync && (c->dma || c->frames != 1))
		return "sync needs submit=paced and frames=1";
	if (c->clock && !c->dma)
		return "clock needs submit=dma";
	return NULL;
}
