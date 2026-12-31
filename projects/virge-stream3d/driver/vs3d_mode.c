// SPDX-License-Identifier: GPL-2.0
/* 320x240 ZRGB1555 on the 86C325, 60 Hz, lines doubled to 480.
 * The register sequence follows drivers/video/s3fb.c of Linux 3.2 (Ondrej Zajicek). */
#include <linux/delay.h>
#include <linux/io.h>
#include <linux/kernel.h>
#include <linux/string.h>
#include <video/vga.h>
#include "vs3d_mode.h"

static void crt(u8 reg, u8 val) { vga_wcrt(NULL, reg, val); }
static void crt_mask(u8 reg, u8 val, u8 mask)
{
	vga_wcrt(NULL, reg, (vga_rcrt(NULL, reg) & ~mask) | (val & mask));
}
static void seq_mask(u8 reg, u8 val, u8 mask)
{
	vga_wseq(NULL, reg, (vga_rseq(NULL, reg) & ~mask) | (val & mask));
}

void vs3d_mode_unlock(void)
{
	crt(0x38, 0x48);
	crt(0x39, 0xa5);
	vga_wseq(NULL, 0x08, 0x06);
	crt_mask(0x11, 0x00, 0x80);
}

static u8 old_cr11, old_cr38, old_cr39, old_sr08;	/* locks as the BIOS left them */

void vs3d_mode_load_pll(void)
{
	u8 v = vga_rseq(NULL, 0x15) & ~0x20;

	udelay(1000);
	vga_wseq(NULL, 0x15, v);
	vga_wseq(NULL, 0x15, v | 0x20);
	vga_wseq(NULL, 0x15, v);
}

int vs3d_mode_save(struct vgastate *s)
{
	old_cr11 = vga_rcrt(NULL, 0x11);
	old_cr38 = vga_rcrt(NULL, 0x38);
	old_cr39 = vga_rcrt(NULL, 0x39);
	old_sr08 = vga_rseq(NULL, 0x08);
	vs3d_mode_unlock();
	memset(s, 0, sizeof(*s));
	s->flags = VGA_SAVE_MODE | VGA_SAVE_FONTS | VGA_SAVE_TEXT | VGA_SAVE_CMAP;
	s->num_crtc = 0x70;
	s->num_seq = 0x20;
	return save_vga(s);
}

void vs3d_mode_restore(struct vgastate *s)
{
	vs3d_mode_unlock();
	/* restore_vga() writes text and fonts through the planar window at A0000. */
	crt_mask(0x58, 0x00, 0x10);
	crt_mask(0x31, 0x00, 0x08);
	crt_mask(0x66, 0x00, 0x01);
	restore_vga(s);
	vs3d_mode_load_pll();
	crt(0x11, old_cr11);
	vga_wseq(NULL, 0x08, old_sr08);
	crt(0x39, old_cr39);
	crt(0x38, old_cr38);
}

void vs3d_mode_set(void)
{
	/* 12.58 MHz pixel clock; the CRTC runs two units per pixel at 16 bits per pixel. */
	static const struct { u8 reg, val; } timing[] = {
		{ 0x00, 800 / 8 - 5 }, { 0x01, 640 / 8 - 1 }, { 0x02, 640 / 8 + 1 },
		{ 0x03, 0x80 | ((800 / 8 - 3) & 0x1f) }, { 0x04, 656 / 8 },
		{ 0x05, (((800 / 8 - 3) & 0x20) << 2) | ((752 / 8) & 0x1f) },
		{ 0x06, (524 - 2) & 0xff },
		/* overflow: total 522, display 479, sync 490, blank 480, line compare 0x7ff */
		{ 0x07, 0x02 | 0x04 | 0x08 | 0x10 | 0x20 },
		{ 0x08, 0 }, { 0x09, 0x80 | 0x40 }, { 0x0a, 0x20 },
		{ 0x10, 490 & 0xff }, { 0x11, 0x20 | (492 & 0x0f) }, { 0x12, 479 & 0xff },
		{ 0x13, 640 / 8 }, { 0x14, 0 }, { 0x15, 480 & 0xff }, { 0x16, 522 & 0xff },
		{ 0x17, 0xe3 & 0x7f }, { 0x18, 0xff },
	};
	static const u8 gfx[9] = { 0, 0, 0, 0, 0, 0x40, 0x05, 0x0f, 0xff };
	int i, m, n, best = 1 << 30, bm = 0, bn = 0;

	vs3d_mode_unlock();
	seq_mask(0x01, 0x20, 0x20);
	crt_mask(0x17, 0x00, 0x80);

	for (i = 0; i < 9; i++)
		vga_wgfx(NULL, i, gfx[i]);
	vga_r(NULL, 0x3da);
	for (i = 0; i < 0x15; i++)
		vga_wattr(NULL, i, i < 0x10 ? i : i == 0x10 ? 0x01 : i == 0x12 ? 0x0f : 0);
	vga_r(NULL, 0x3da);
	vga_w(NULL, VGA_ATT_W, 0x20);
	vga_wseq(NULL, 0x01, 0x21);
	vga_wseq(NULL, 0x02, 0x0f);
	vga_wseq(NULL, 0x03, 0x00);
	vga_wseq(NULL, 0x04, 0x0e);

	crt_mask(0x53, 0x08, 0x18);	/* new MMIO only */
	crt_mask(0x58, 0x12, 0x13);	/* linear window, 2 MiB */
	crt_mask(0x31, 0x08, 0x48);
	crt_mask(0x32, 0x10, 0x10);	/* interrupts */
	crt_mask(0x33, 0x00, 0x08);
	crt_mask(0x43, 0x00, 0x05);
	crt_mask(0x5d, 0x00, 0x7f);
	crt_mask(0x5e, 0x40, 0x57);
	crt_mask(0x51, 0x00, 0x30);
	crt_mask(0x69, 0x00, 0x1f);
	crt(0x54, 0x18);
	crt(0x60, 0xff);
	crt(0x61, 0xff);
	crt(0x62, 0xff);
	crt(0x3a, 0x35);
	crt_mask(0x42, 0x00, 0x20);
	crt_mask(0x45, 0x00, 0x01);
	crt(0x34, 0x10);
	crt_mask(0x50, 0x10, 0x30);
	crt_mask(0x67, 0x30, 0xfc);
	crt_mask(0x66, 0x01, 0x03);	/* enhanced functions on, engine reset off */
	seq_mask(0x15, 0x00, 0x10);
	seq_mask(0x18, 0x00, 0x80);

	/* f = 14318 kHz * m / n / 8, VCO wants 100.7 MHz */
	for (n = 3; n <= 33; n++)
		for (m = 3; m <= 129; m++) {
			int d = abs(14318 * m / n - 100700);

			if (d < best) {
				best = d;
				bm = m;
				bn = n;
			}
		}
	vga_w(NULL, VGA_MIS_W, vga_r(NULL, VGA_MIS_R) | 0xc0 | 0x0c | 0x01);
	vga_wseq(NULL, 0x12, (bn - 2) | (3 << 5));
	vga_wseq(NULL, 0x13, bm - 2);
	vs3d_mode_load_pll();

	for (i = 0; i < ARRAY_SIZE(timing); i++)
		crt(timing[i].reg, timing[i].val);
	crt(0x3c, (800 / 8 - 5 + 1) / 2);
	crt(0x3b, (95 + 656 / 8 + 1) / 2);
}

void vs3d_mode_show(void)
{
	crt_mask(0x17, 0x80, 0x80);
	seq_mask(0x01, 0x00, 0x20);
}

/* The CRTC takes the start address at the next vertical retrace. */
void vs3d_mode_flip(u32 vram_offset)
{
	u8 index = vga_io_r(VGA_CRT_IC);
	u32 a = vram_offset >> 2;

	crt(0x0d, a);
	crt(0x0c, a >> 8);
	crt_mask(0x69, a >> 16, 0x1f);
	vga_io_w(VGA_CRT_IC, index);
}

void vs3d_mode_wide(void __iomem *mm, const struct vs3d_wide *w)
{
	u32 pitch = VS3D_PITCH + 4 * w->margin;
	int split = 2 * (VS3D_HEIGHT - w->hud) - 1;

	crt(0x13, pitch / 8);
	if (!w->zoom) {
		if (w->hud) {		/* the line after this one comes from address 0 */
			crt(0x18, split);
			crt_mask(0x07, split >> 4, 0x10);
			crt_mask(0x09, split >> 3, 0x40);
			crt_mask(0x5e, split >> 4, 0x40);
		}
		return;
	}
	writel(STREAM_RGB555, mm + PRI_CTRL);
	writel(0, mm + KEY_CTRL);
	writel(0, mm + BLEND_CTRL);
	writel(0, mm + STREAM_BUFFER);
	writel(0, mm + OPAQUE_CTRL);
	writel(pitch, mm + PRI_STRIDE);
	writel(pitch, mm + SEC_STRIDE);
	writel(1 << 16 | 1, mm + PRI_START);
	writel((VS3D_WIDTH - 1) << 16 | 2 * VS3D_HEIGHT, mm + PRI_SIZE);
	crt_mask(0x67, 0x0c, 0x0c);
}

void vs3d_mode_view(void __iomem *mm, const struct vs3d_wide *w, u32 buffer, s32 pan, s32 zoom)
{
	struct vs3d_scan s;

	vs3d_scan(w, pan, zoom, &s);
	if (!w->zoom) {
		vs3d_mode_flip(buffer + s.start);
		return;
	}
	/* Not moved: seen where the moved picture ends, and it has the lines of the HUD. */
	writel(buffer + 2 * w->margin, mm + PRI_FB0);
	writel(buffer + s.start, mm + SEC_FB0);
	writel(STREAM_RGB555 | (s.acc_x & 0xfff), mm + SEC_CTRL);
	writel((s.k2_x & 0x7ff) << 16 | s.k1_x, mm + SEC_SCALE);
	writel(s.k1_y, mm + SEC_K1_VERT);
	writel(s.k2_y & 0x7ff, mm + SEC_K2_VERT);
	writel(s.acc_y & 0xfff, mm + SEC_DDA_VERT);
	writel((s.x + 1) << 16 | 1, mm + SEC_START);
	writel((s.width - 1) << 16 | s.lines, mm + SEC_SIZE);
}

int vs3d_mode_in_retrace(void)
{
	return vga_io_r(0x3da) & 8;
}

void vs3d_mode_palette(u8 (*rgb)[3], u8 (*old)[3], bool all)
{
	int i, next = -1;

	vga_io_w(VGA_PEL_MSK, 0xff);
	for (i = 0; i < 256; i++) {
		if (!all && !memcmp(rgb[i], old[i], 3))
			continue;
		if (i != next)
			vga_io_w(VGA_PEL_IW, i);
		vga_io_w(VGA_PEL_D, rgb[i][0]);
		vga_io_w(VGA_PEL_D, rgb[i][1]);
		vga_io_w(VGA_PEL_D, rgb[i][2]);
		memcpy(old[i], rgb[i], 3);
		next = i + 1;
	}
}
