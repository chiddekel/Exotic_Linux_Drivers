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
