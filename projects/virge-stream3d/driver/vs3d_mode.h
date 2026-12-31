/* SPDX-License-Identifier: GPL-2.0 */
#ifndef VS3D_MODE_H
#define VS3D_MODE_H
#include <video/vga.h>
#include "vs3d_core.h"

int vs3d_mode_save(struct vgastate *s);
void vs3d_mode_restore(struct vgastate *s);
void vs3d_mode_unlock(void);
void vs3d_mode_load_pll(void);
void vs3d_mode_set(void);	/* screen stays blank until vs3d_mode_show() */
void vs3d_mode_show(void);
void vs3d_mode_flip(u32 vram_offset);
void vs3d_mode_palette(u8 (*rgb)[3], u8 (*old)[3], bool all);	/* only what differs from old */
int vs3d_mode_in_retrace(void);
/* After vs3d_mode_set(): other line length, lines at the bottom from address 0, or the Streams
 * Processor. Then vs3d_mode_view() replaces vs3d_mode_flip(). */
void vs3d_mode_wide(void __iomem *mm, const struct vs3d_wide *w);
void vs3d_mode_view(void __iomem *mm, const struct vs3d_wide *w, u32 buffer, s32 pan, s32 zoom);
#endif
