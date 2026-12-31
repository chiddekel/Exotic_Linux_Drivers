/* SPDX-License-Identifier: GPL-2.0 OR MIT
 * S3 ViRGE 86C325 registers used by this project. See docs/registers.md. */
#ifndef VS3D_REGS_H
#define VS3D_REGS_H

#define MM_OFFSET 0x1000000	/* new MMIO window inside BAR0 */

#define SUBSYS 0x8504		/* status when read, clear and enable when written */
#define  ST_VSY (1u << 0)
#define  ST_3DD (1u << 1)
#define  ST_CDD (1u << 5)
#define  ST_ALL 0x7fu
#define  ST_SLOTS(v) (((v) >> 8) & 31)
#define  ST_IDLE (1u << 13)
#define  EN_VSY (1u << 8)
#define  EN_3DD (1u << 9)
#define  EN_CDD (1u << 12)
#define  S3D_ENABLE (1u << 14)
#define  S3D_RESET (2u << 14)
#define CDMA_BASE 0x8590
#define  CDMA_64K (1u << 1)
#define CDMA_WRITE 0x8594
#define  CDMA_WPU (1u << 16)
#define CDMA_READ 0x8598
#define CDMA_ENABLE 0x859c

/* Streams Processor (sec. 10 and 21) */
#define PRI_CTRL 0x8180
#define  STREAM_RGB555 (3u << 24)
#define KEY_CTRL 0x8184
#define SEC_CTRL 0x8190		/* format, first value of the horizontal DDA */
#define SEC_SCALE 0x8198	/* K1, K2 */
#define BLEND_CTRL 0x81a0	/* 0: secondary stream on top */
#define PRI_FB0 0x81c0
#define PRI_STRIDE 0x81c8
#define STREAM_BUFFER 0x81cc
#define SEC_FB0 0x81d0
#define SEC_STRIDE 0x81d8
#define OPAQUE_CTRL 0x81dc
#define SEC_K1_VERT 0x81e0
#define SEC_K2_VERT 0x81e4
#define SEC_DDA_VERT 0x81e8
#define PRI_START 0x81f0	/* x + 1, y + 1 */
#define PRI_SIZE 0x81f4		/* width - 1, lines */
#define SEC_START 0x81f8
#define SEC_SIZE 0x81fc

#define ENGINE_FIRST 0xa000	/* 2D and 3D engine: patterns, blits, lines, triangles */
#define ENGINE_LAST 0xb57c
/* A blit uses BLT_SRC_BASE to BLT_DEST_XY. Most of these registers are also those of the triangles
 * under another address (Z_BASE, DEST_BASE, ...), so a blit destroys their values. */
#define BLT_SRC_BASE 0xa4d4	/* then DST_BASE, CLIP_L_R, CLIP_T_B, DST<<16|SRC_STRIDE, */
#define BLT_REGS 15		/* PAT_0, PAT_1, PAT_BG, PAT_FG, SRC_BG, SRC_FG, CMD_SET, SIZE, SRC_XY, DEST_XY */
#define BLT_CMD_SET 0xa500
/* left to right, top to bottom, pattern of two colours, draw, 16 bits, clipping, autoexecute */
#define BLT_CMD(rop) ((__u32)(rop) << 17 | 3u << 25 | 1u << 8 | 1u << 5 | 1u << 2 | 1u << 1 | 1u)
#define BLT_NOP (15u << 27)
#define  BLT_AUTOEXEC 1u		/* starts at BLT_DEST_XY instead of BLT_CMD_SET */
#define  BLT_MONO (1u << 6)
#define  BLT_FROM_CPU (1u << 7)
#define BLT_SIZE 0xa504		/* width - 1, height */
#define BLT_DEST_XY 0xa50c
#define LINE_CMD_SET 0xa900
#define POLY_CMD_SET 0xad00

#define Z_BASE 0xb4d4
#define DEST_BASE 0xb4d8
#define CLIP_L_R 0xb4dc
#define CLIP_T_B 0xb4e0
#define DEST_SRC_STR 0xb4e4
#define Z_STRIDE 0xb4e8
#define TEX_BASE 0xb4ec
#define TEX_BDR_CLR 0xb4f0
#define CMD_SET 0xb500
#define TBV 0xb504
#define TBU 0xb508
#define TDVDX 0xb51c		/* TDUDX, TDDDY, TDVDY, TDUDY, TDS, TVS, TUS follow */
#define TUS 0xb538
#define TDGDX_DBDX 0xb53c	/* AR/X, GB/Y, AR/Y, GB start, AR start follow */
#define TAS_RS 0xb550
#define TDXDY12 0xb560
#define TXEND12 0xb564
#define TDXDY01 0xb568
#define TXEND01 0xb56c
#define TDXDY02 0xb570
#define TXS 0xb574
#define TYS 0xb578
#define TY01_Y12 0xb57c		/* executes the triangle */

/* 3D, no Z, texture wrap, hardware clipping, autoexecute, ZRGB1555 destination */
#define CMD_COMMON (1u << 31 | 3u << 24 | 1u << 26 | 1u << 2 | 1u << 1 | 1u)
#define CMD_FLAT (CMD_COMMON | 0u << 27)
/* unlit, decal, nearest, 128x128, ARGB1555 */
#define CMD_TEX (CMD_COMMON | 2u << 27 | 2u << 15 | 4u << 12 | 7u << 8 | 2u << 5)
/* the same, multiplied by the Gouraud colour */
#define CMD_LIT (CMD_COMMON | 1u << 27 | 1u << 15 | 4u << 12 | 7u << 8 | 2u << 5)
/* the same; texels with alpha 0 are not drawn */
#define CMD_LIT_KEY (CMD_LIT | 2u << 18)
/* Gouraud colour, mixed with the picture by the alpha of the vertices */
#define CMD_MIX (CMD_FLAT | 3u << 18)
#define CMD_NOP (15u << 27 | 1u << 31)

#define PKT(reg, n) (((unsigned)(reg) >> 2) << 16 | (unsigned)(n))
#define PKT_REG(h) (((h) >> 16 & 0x3fff) << 2)
#define PKT_LEN(h) ((h) & 0xffff)
/* The picture of a blit "from the CPU", which the card then reads itself (sec. 15.6.2). */
#define PKT_IMAGE_BIT (1u << 31)
#define PKT_IMAGE(n) (PKT_IMAGE_BIT | (unsigned)(n))

#endif
