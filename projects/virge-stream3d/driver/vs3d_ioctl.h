/* SPDX-License-Identifier: GPL-2.0 WITH Linux-syscall-note
 * ViRGE Stream3D: interface between the kernel module and user space. */
#ifndef VS3D_IOCTL_H
#define VS3D_IOCTL_H

#include <linux/types.h>
#include <linux/ioctl.h>

#define VS3D_VERSION 5

#define VS3D_WIDTH 320
#define VS3D_HEIGHT 240
#define VS3D_PITCH (VS3D_WIDTH * 2)	/* ZRGB1555 */
#define VS3D_TEX_LOG2 7			/* 128x128 ARGB1555, no mipmaps */
#define VS3D_TEX_BYTES (2 << (2 * VS3D_TEX_LOG2))
#define VS3D_TEX_SLOTS 48
#define VS3D_MAX_CMD_BYTES (256 * 1024)
#define VS3D_MAX_IMAGE_PACKET 1024	/* guest mode: dwords of a picture in one packet */

/* VRAM layout of the 2 MiB card. Gaps around the buffers belong to the reserve. */
#define VS3D_VRAM_BYTES (2 * 1024 * 1024)
#define VS3D_BUF0 0x10000
#define VS3D_BUF1 0x40000
#define VS3D_TEX_BASE 0x80000

struct vs3d_info {
	__u32 version;
	__u32 vram_bytes;
	__u32 max_cmd_bytes;
	__u32 tex_slots;
	__u32 chip_rev;
	__u32 irq;
};

/* Why a command buffer was rejected (vs3d_submit.err_code). */
enum {
	VS3D_E_NONE,
	VS3D_E_TRUNCATED,	/* packet is longer than the buffer */
	VS3D_E_HEADER,		/* image data, reserved bit, or not 2..64 registers */
	VS3D_E_REGISTER,	/* register is not open to clients */
	VS3D_E_VALUE,		/* value is outside err_min..err_max */
	VS3D_E_STATE,		/* triangle without CMD_SET or TEX_BASE in this frame */
	VS3D_E_LINES,		/* triangle leaves the buffer at the top */
};

#define VS3D_SUBMIT_DMA 1	/* command DMA ring; otherwise paced MMIO */
#define VS3D_SUBMIT_HOLD 2	/* do not start before VS3D_RELEASE */
#define VS3D_SUBMIT_IRQ 4	/* signal completion by interrupt */
#define VS3D_SUBMIT_VSYNC 8	/* WAIT returns after the retrace that shows the frame */
#define VS3D_SUBMIT_SYNC 16	/* paced only: wait for idle after each triangle */
/* DMA only: the frame is shown `pace` retraces after the one before, or at the first retrace
 * after it is complete if that is later. The next frame starts when its buffer has left the
 * screen. Without this flag buffers are switched at once and frames never wait. */
#define VS3D_SUBMIT_CLOCK 32
#define VS3D_MAX_PACE 8
/* Paced only: registers that already hold the wanted value are not written again. The card must
 * keep its triangle registers after a triangle; see docs/real-hardware.md. */
#define VS3D_SUBMIT_DELTA 64

struct vs3d_submit {
	__u64 cmds;		/* user pointer to packets in ring format */
	__u32 bytes;
	__u32 flags;
	__u32 timeout_ms;	/* for a free queue entry */
	__u32 fence;		/* out; also for EIO, 0 if none was given */
	__u32 err_code;		/* out, for EINVAL: VS3D_E_* */
	__u32 err_dword;
	__u32 err_reg;
	__u32 err_value;
	__u32 err_min;
	__u32 err_max;
	__u32 pace;		/* with VS3D_SUBMIT_CLOCK: 1 to VS3D_MAX_PACE retraces */
	__u32 pad;
};

#define VS3D_WAIT_IRQ 1		/* sleep; otherwise poll */

struct vs3d_wait {
	__u32 fence;
	__u32 flags;		/* in: VS3D_WAIT_*, out: VS3D_SUBMIT_* of the frame */
	__u32 timeout_ms;
	__u32 done_by;		/* out: VS3D_BY_* */
	__u64 t_submit;		/* out, ns: SUBMIT was called */
	__u64 t_queued;		/* copied and validated */
	__u64 t_start;		/* first command given to the card */
	__u64 t_released;	/* last command given to the card */
	__u64 t_done;		/* seen complete */
	__u64 t_shown;		/* VS3D_SUBMIT_CLOCK: end of the display that was replaced, 0: not yet */
	__u32 vblank;		/* its number; only differences have a meaning */
	__u32 pad;
};

enum { VS3D_BY_POLL = 1, VS3D_BY_IRQ, VS3D_BY_TIMER };

struct vs3d_upload {
	__u64 data;
	__u32 slot;
	__u32 busy;		/* out: bit 0 engine busy before, bit 1 after the copy */
};

struct vs3d_readback {
	__u64 data;		/* VS3D_PITCH * VS3D_HEIGHT bytes */
	__u32 fence;		/* 0: whole VRAM (2 MiB), only while nothing is queued */
	__u32 pad;
};

struct vs3d_stats {
	__u64 refill_ns;	/* CPU time spent copying into the ring */
	__u64 paced_ns;		/* CPU time spent feeding the FIFO */
	__u64 wait_ns;		/* clients blocked in SUBMIT and WAIT */
	__u64 cmd_bytes;
	__u32 frames;
	__u32 ring_empty;	/* ring ran dry inside a frame */
	__u32 status_reads;
	__u32 interrupts;
	__u32 done_poll;
	__u32 done_irq;
	__u32 done_timer;
	__u32 late_copies;	/* DMA frames copied while the card had nothing to draw */
	__u32 resets;
	__u32 vblanks_lost;	/* expected and not seen for 50 ms */
	__u32 reg_skipped;	/* VS3D_SUBMIT_DELTA: writes that were not needed */
	__u32 views;		/* retraces for which the picture was moved, see VS3D_MOTION */
};

/* Wide mode: buffers with a margin on both sides of the 320x240 screen, so that the scanout can
 * move, and with `zoom` enlarge, a finished picture while the next one is drawn. The commands of
 * SUBMIT use buffer coordinates: pixel 0 is the left end of the left margin. READBACK gives the
 * screen without the margins. */
#define VS3D_MAX_MARGIN 32
#define VS3D_MAX_ZOOM 80	/* columns; 320 of 240 is an enlargement of 1.33 */
#define VS3D_MAX_HUD 80		/* fits into the 64 KiB in front of the first buffer */
struct vs3d_wide {
	__u32 margin;		/* pixels, a multiple of 4 */
	__u32 hud;		/* lines at the bottom that stay in place; drawn only by VS3D_HUD */
	__u32 zoom;		/* 1: show the picture through the Streams Processor, which can enlarge */
	__u32 pad;
};

/* How a frame moves on the screen, in 1/256 of a pixel. At its retrace number n = 0, 1, ... the
 * picture is shown from pan + n * pan_step pixels further right, and zoom + n * zoom_step fewer
 * columns fill the screen. Stops after VS3D_MAX_PACE retraces and at the end of the margin. */
struct vs3d_motion {
	__u32 fence;		/* 0: the next SUBMIT; otherwise a frame in a buffer, n starts again */
	__s32 pan, pan_step;
	__s32 zoom, zoom_step;
	__u32 pad;
};

/* Rectangles that the 2D engine computes for the next SUBMIT, before its triangles or after them.
 * Each bit of the result is a function of the same bit of the pattern, the source and the old
 * destination: bit (pattern << 2 | source << 1 | destination) of `rop`. 0xcc copies. */
#define VS3D_PREVIOUS 0		/* the frame before, as it was completed; only a source */
#define VS3D_CURRENT 1		/* the frame that the triangles draw */
#define VS3D_SLOT(n) (16 + (n))	/* texture slot n, 128x128 */
#define VS3D_OP_AFTER 1		/* after the triangles; needs VS3D_SUBMIT_DMA */
#define VS3D_MAX_OPS 64
struct vs3d_op {
	__u8 dst, src;		/* the same surface: the same rectangle, or one that does not touch */
	__u8 rop, flags;
	__u16 dx, dy, sx, sy;	/* pixels; in wide mode of the buffer, like the triangles */
	__u16 w, h;
	__u32 pattern[2];	/* 8x8 bits, aligned to the destination: 1 is fg, 0 is bg */
	__u32 fg, bg;		/* 16 bits each */
};

struct vs3d_relate {
	__u64 ops;		/* struct vs3d_op[n]; replaces what was given before */
	__u32 n;		/* 0: none */
	__u32 bad;		/* out, for EINVAL: the first operation that is not possible */
};

struct vs3d_hud {
	__u64 data;		/* VS3D_PITCH * hud bytes */
};

/* Guest mode, for an emulated computer whose ViRGE is this card (DOSBox). mmap() gives the
 * whole video memory, SUBMIT takes the register writes of the guest as they are, and nothing
 * is flipped or drawn by the driver itself. Needs fb=1. */
struct vs3d_guest {
	__u32 width, height;
	__u32 bits;		/* 8, 15, 16 or 32 */
	__u32 pitch;		/* bytes, a multiple of 8 */
	__u32 start;		/* first byte shown */
};

/* Colours of an 8 bit guest mode. They belong to the picture of the next VS3D_GUEST_FLIP and
 * change at the same retrace. */
struct vs3d_palette {
	__u8 rgb[256][3];	/* 0 to 63 */
};

#define VS3D_GET_INFO _IOR('3', 0, struct vs3d_info)
#define VS3D_SET_MODE _IO('3', 1)
#define VS3D_RESTORE_MODE _IO('3', 2)
#define VS3D_SUBMIT _IOWR('3', 3, struct vs3d_submit)
#define VS3D_RELEASE _IOW('3', 4, __u32)
#define VS3D_WAIT _IOWR('3', 5, struct vs3d_wait)
#define VS3D_UPLOAD _IOWR('3', 6, struct vs3d_upload)
#define VS3D_READBACK _IOW('3', 7, struct vs3d_readback)
#define VS3D_GET_STATS _IOR('3', 8, struct vs3d_stats)	/* and clears them */
#define VS3D_GUEST_MODE _IOW('3', 10, struct vs3d_guest)
#define VS3D_GUEST_FLIP _IOW('3', 11, __u32)	/* new start, when all submitted frames are complete */
#define VS3D_GUEST_PALETTE _IOW('3', 12, struct vs3d_palette)
#define VS3D_WIDE_MODE _IOW('3', 13, struct vs3d_wide)	/* like SET_MODE */
#define VS3D_MOTION _IOW('3', 14, struct vs3d_motion)
#define VS3D_HUD _IOW('3', 15, struct vs3d_hud)
#define VS3D_RELATE _IOWR('3', 16, struct vs3d_relate)
/* Slow-device emulator only: hang the engine after n triangles. EPERM without test_stall=1. */
#define VS3D_TEST_STALL _IOW('3', 9, __u32)

#endif
