/* SPDX-License-Identifier: GPL-2.0
 * Pure logic shared by the kernel module and the host tests: validator and ring. */
#ifndef VS3D_CORE_H
#define VS3D_CORE_H

#include "vs3d_ioctl.h"
#include "vs3d_regs.h"

#define VS3D_MAX_PACKET 64	/* registers; keeps every packet far smaller than the ring */

struct vs3d_check {
	__u32 code, dword, reg, value, min, max;	/* first error */
	__u32 triangles;
	__u64 textures;					/* slots the frame reads */
};

/* Returns 0 if the card may execute the n dwords, -1 with *c describing the first problem. */
int vs3d_validate(const __u32 *cmd, __u32 n, struct vs3d_check *c);

/* The same for guest mode: any 2D or 3D engine register. All addresses in them are inside the
 * video memory by design of the chip. A blit from the CPU must be followed by exactly its
 * picture in image packets, because the engine waits for ever for a missing dword. */
int vs3d_validate_guest(const __u32 *cmd, __u32 n, struct vs3d_check *c);

/* An operation of VS3D_RELATE for buffers of width x lines pixels: 0 if it stays inside its
 * surfaces. *textures gets the slots that it uses. */
int vs3d_op_check(const struct vs3d_op *o, __u32 width, __u32 lines, __u64 *textures);
#define VS3D_OP_DW (1 + BLT_REGS)
/* Writes its packet, VS3D_OP_DW dwords; the bases are those of the two buffers. */
__u32 *vs3d_op_write(__u32 *p, const struct vs3d_op *o, __u32 shown, __u32 drawn, __u32 pitch);

/* What the scanout must do to show a buffer moved by pan and enlarged by zoom (1/256 pixel).
 * With the Streams Processor, two hardware counters pick the source pixels: the horizontal one
 * is tested before it is changed, the vertical one after. */
struct vs3d_scan {
	__u32 start;		/* byte offset in the buffer of the first pixel shown */
	__u32 x;		/* first screen column of the moved picture, 0 to 3 */
	__u32 width, lines;	/* of the moved picture on the screen; two lines for a line of 240 */
	__s32 acc_x, k1_x, k2_x;
	__s32 acc_y, k1_y, k2_y;
};
int vs3d_wide_check(const struct vs3d_wide *w);
void vs3d_scan(const struct vs3d_wide *w, __s32 pan, __s32 zoom, struct vs3d_scan *s);

/* Register values that the card holds; {0}: nothing known. */
struct vs3d_shadow {
	__u32 last[(TYS - TEX_BASE) / 4 + 1];
	__u64 known;
};
/* 0: the write changes nothing and may be left out. Never for the register that draws. */
int vs3d_shadow_write(struct vs3d_shadow *s, __u32 reg, __u32 value);

/* The card does not answer, or reports what it cannot have. */
static inline int vs3d_bad_status(__u32 st) { return st == ~0u || ST_SLOTS(st) > 16; }

struct vs3d_ring {
	__u32 *mem;
	__u32 size;	/* dwords, power of two */
	__u32 wr;	/* dword index of the next free entry */
};

/* Copies whole packets from cmd[pos..n) while they fit in front of the read index rd and
 * at most max dwords are written. Returns the new pos. The caller publishes ring->wr. */
__u32 vs3d_ring_fill(struct vs3d_ring *r, __u32 rd, const __u32 *cmd, __u32 pos, __u32 n,
		     __u32 max);

#endif
