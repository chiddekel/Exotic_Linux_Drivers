// SPDX-License-Identifier: GPL-2.0
/* 2D stream. Programs draw into a copy of the screen in system memory and never wait for the
 * card. A worker sends the changed pages to video memory. In 3D mode it only pauses.
 * The register values follow drivers/video/s3fb.c of Linux 3.2 (Ondrej Zajicek). */
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/svga.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <video/vga.h>
#include "vs3d_fb.h"
#include "vs3d_ioctl.h"
#include "vs3d_mode.h"

static bool fb;
module_param(fb, bool, 0444);
MODULE_PARM_DESC(fb, "provide /dev/fbN and the console on it (default: off)");
static char *mode = "800x600-16@60";
module_param(mode, charp, 0444);
MODULE_PARM_DESC(mode, "first mode of the framebuffer, for example 640x480-8@60");

static struct fb_info *info;
static void __iomem *card;
static struct vgastate text;
static u32 pseudo_palette[16];
static struct { u8 r, g, b; } palette[256];
static DEFINE_MUTEX(card_lock);		/* who may use the card: 2D or 3D */
static bool paused;
static DEFINE_SPINLOCK(dirty_lock);	/* the kernel also draws from interrupts */
static u32 dirty_from = ~0u, dirty_to;	/* bytes changed by the kernel, not through mmap */

static const struct svga_fb_format formats[] = {
	{  8, {  0, 8, 0 }, { 0, 8, 0 }, { 0, 8, 0 }, { 0, 0, 0 }, 0,
	  FB_TYPE_PACKED_PIXELS, 0, FB_VISUAL_PSEUDOCOLOR, 4, 8 },
	{ 16, { 10, 5, 0 }, { 5, 5, 0 }, { 0, 5, 0 }, { 0, 0, 0 }, 0,
	  FB_TYPE_PACKED_PIXELS, 0, FB_VISUAL_TRUECOLOR, 2, 4 },
	{ 16, { 11, 5, 0 }, { 5, 6, 0 }, { 0, 5, 0 }, { 0, 0, 0 }, 0,
	  FB_TYPE_PACKED_PIXELS, 0, FB_VISUAL_TRUECOLOR, 2, 4 },
	{ 32, { 16, 8, 0 }, { 8, 8, 0 }, { 0, 8, 0 }, { 0, 0, 0 }, 0,
	  FB_TYPE_PACKED_PIXELS, 0, FB_VISUAL_TRUECOLOR, 1, 2 },
	SVGA_FORMAT_END
};
static const struct svga_pll pll = { 3, 129, 3, 33, 0, 3, 35000, 240000, 14318 };

static const struct vga_regset h_total[] = { { 0x00, 0, 7 }, { 0x5d, 0, 0 }, VGA_REGSET_END };
static const struct vga_regset h_display[] = { { 0x01, 0, 7 }, { 0x5d, 1, 1 }, VGA_REGSET_END };
static const struct vga_regset h_blank_start[] = { { 0x02, 0, 7 }, { 0x5d, 2, 2 }, VGA_REGSET_END };
static const struct vga_regset h_blank_end[] = { { 0x03, 0, 4 }, { 0x05, 7, 7 }, VGA_REGSET_END };
static const struct vga_regset h_sync_start[] = { { 0x04, 0, 7 }, { 0x5d, 4, 4 }, VGA_REGSET_END };
static const struct vga_regset h_sync_end[] = { { 0x05, 0, 4 }, VGA_REGSET_END };
static const struct vga_regset v_total[] = {
	{ 0x06, 0, 7 }, { 0x07, 0, 0 }, { 0x07, 5, 5 }, { 0x5e, 0, 0 }, VGA_REGSET_END };
static const struct vga_regset v_display[] = {
	{ 0x12, 0, 7 }, { 0x07, 1, 1 }, { 0x07, 6, 6 }, { 0x5e, 1, 1 }, VGA_REGSET_END };
static const struct vga_regset v_blank_start[] = {
	{ 0x15, 0, 7 }, { 0x07, 3, 3 }, { 0x09, 5, 5 }, { 0x5e, 2, 2 }, VGA_REGSET_END };
static const struct vga_regset v_blank_end[] = { { 0x16, 0, 7 }, VGA_REGSET_END };
static const struct vga_regset v_sync_start[] = {
	{ 0x10, 0, 7 }, { 0x07, 2, 2 }, { 0x07, 7, 7 }, { 0x5e, 4, 4 }, VGA_REGSET_END };
static const struct vga_regset v_sync_end[] = { { 0x11, 0, 3 }, VGA_REGSET_END };
static const struct vga_regset line_compare[] = {
	{ 0x18, 0, 7 }, { 0x07, 4, 4 }, { 0x09, 6, 6 }, { 0x5e, 6, 6 }, VGA_REGSET_END };
static const struct vga_regset start_address[] = {
	{ 0x0d, 0, 7 }, { 0x0c, 0, 7 }, { 0x69, 0, 4 }, VGA_REGSET_END };
static const struct vga_regset line_offset[] = { { 0x13, 0, 7 }, { 0x51, 4, 5 }, VGA_REGSET_END };
static const struct vga_regset dtpc[] = { { 0x3b, 0, 7 }, { 0x5d, 6, 6 }, VGA_REGSET_END };
static const struct svga_timing_regs timing_regs = {
	h_total, h_display, h_blank_start, h_blank_end, h_sync_start, h_sync_end,
	v_total, v_display, v_blank_start, v_blank_end, v_sync_start, v_sync_end,
};

static u32 screen_bytes(void)
{
	return info->fix.line_length * info->var.yres;
}

static void load_color(int i)
{
	vga_w(NULL, VGA_PEL_MSK, 0xff);
	vga_w(NULL, VGA_PEL_IW, i);
	vga_w(NULL, VGA_PEL_D, palette[i].r);
	vga_w(NULL, VGA_PEL_D, palette[i].g);
	vga_w(NULL, VGA_PEL_D, palette[i].b);
}

/* Programs the card; the screen stays blank until vs3d_mode_show(). */
static void program(const struct fb_var_screeninfo *v, u32 pitch)
{
	int bpp = v->bits_per_pixel, hmul = bpp == 16 ? 2 : 1, total, sync;
	bool twice = bpp == 8 && v->pixclock <= 20000;	/* two pixels per clock above 50 MHz */
	u8 color = bpp == 8 ? (twice ? 0x10 : 0x00) : bpp == 32 ? 0xd0 :
		   v->green.length == 5 ? 0x30 : 0x50;
	u16 m, n, r;

	vs3d_mode_unlock();
	svga_wseq_mask(NULL, 0x01, 0x20, 0x20);
	svga_wcrt_mask(NULL, 0x17, 0x00, 0x80);
	svga_set_default_gfx_regs(NULL);
	svga_set_default_atc_regs(NULL);
	svga_set_default_seq_regs(NULL);
	svga_set_default_crt_regs(NULL);
	svga_wcrt_multi(NULL, line_compare, 0xffffffff);
	svga_wcrt_multi(NULL, start_address, 0);

	svga_wcrt_mask(NULL, 0x53, 0x08, 0x18);	/* new MMIO only, as in 3D */
	svga_wcrt_mask(NULL, 0x58, 0x12, 0x13);	/* linear window, 2 MiB */
	svga_wcrt_mask(NULL, 0x31, 0x08, 0x48);
	svga_wcrt_mask(NULL, 0x33, 0x00, 0x08);
	svga_wcrt_mask(NULL, 0x43, 0x00, 0x05);
	svga_wcrt_mask(NULL, 0x5d, 0x00, 0x28);
	svga_wcrt_multi(NULL, line_offset, pitch / 8);
	vga_wcrt(NULL, 0x54, 0x18);
	vga_wcrt(NULL, 0x60, 0xff);
	vga_wcrt(NULL, 0x61, 0xff);
	vga_wcrt(NULL, 0x62, 0xff);
	vga_wcrt(NULL, 0x3a, 0x35);
	svga_wattr(NULL, 0x33, 0x00);
	svga_wcrt_mask(NULL, 0x09, v->vmode & FB_VMODE_DOUBLE ? 0x80 : 0, 0x80);
	svga_wcrt_mask(NULL, 0x42, v->vmode & FB_VMODE_INTERLACED ? 0x20 : 0, 0x20);
	svga_wcrt_mask(NULL, 0x45, 0x00, 0x01);
	vga_wcrt(NULL, 0x34, 0x10);
	svga_wcrt_mask(NULL, 0x50, bpp == 8 ? 0x00 : bpp == 16 ? 0x10 : 0x30, 0x30);
	svga_wcrt_mask(NULL, 0x67, color, 0xfc);
	svga_wcrt_mask(NULL, 0x66, 0x01, 0x03);
	svga_wseq_mask(NULL, 0x15, twice ? 0x10 : 0x00, 0x10);
	svga_wseq_mask(NULL, 0x18, twice ? 0x80 : 0x00, 0x80);

	if (!svga_compute_pll(&pll, PICOS2KHZ(v->pixclock), &m, &n, &r, info->node)) {
		vga_w(NULL, VGA_MIS_W, vga_r(NULL, VGA_MIS_R) | VGA_MIS_ENB_PLL_LOAD);
		vga_wseq(NULL, 0x12, (n - 2) | (r << 5));
		vga_wseq(NULL, 0x13, m - 2);
		vs3d_mode_load_pll();
	}
	svga_set_timings(NULL, &timing_regs, (struct fb_var_screeninfo *)v, hmul, 1,
			 v->vmode & FB_VMODE_DOUBLE ? 2 : 1,
			 v->vmode & FB_VMODE_INTERLACED ? 2 : 1, hmul, info->node);
	total = (v->xres + v->left_margin + v->right_margin + v->hsync_len) * hmul / 8 - 5;
	sync = (v->xres + v->right_margin) * hmul / 8;
	vga_wcrt(NULL, 0x3c, (total + 1) / 2);
	svga_wcrt_multi(NULL, dtpc, clamp((total + sync + 1) / 2, sync + 4, total + 1));
}

/* Programs the card for info->var and sends the whole screen. */
static void show(void)
{
	int i;

	program(&info->var, info->fix.line_length);
	if (info->var.bits_per_pixel == 8)
		for (i = 0; i < 256; i++)
			load_color(i);
	memcpy_toio(card, (void __force *)info->screen_base, screen_bytes());
	vs3d_mode_show();
}

static void send(u32 from, u32 to)
{
	to = min(to, screen_bytes());
	if (from < to)
		memcpy_toio(card + from, (void __force *)info->screen_base + from, to - from);
}

/* The worker: pages changed through mmap, and the range changed by the kernel. */
static void stream(struct fb_info *unused, struct list_head *pages)
{
	struct page *page;
	unsigned long flags;
	u32 from, to;

	mutex_lock(&card_lock);
	spin_lock_irqsave(&dirty_lock, flags);
	from = dirty_from;
	to = dirty_to;
	dirty_from = ~0u;
	dirty_to = 0;
	spin_unlock_irqrestore(&dirty_lock, flags);
	if (!paused) {		/* else show() sends everything later */
		send(from, to);
		list_for_each_entry(page, pages, lru)
			send(page->index << PAGE_SHIFT, (page->index + 1) << PAGE_SHIFT);
	}
	mutex_unlock(&card_lock);
}

static struct fb_deferred_io deferred = { .delay = HZ / 50, .deferred_io = stream };

static void changed(u32 from, u32 to)
{
	unsigned long flags;

	spin_lock_irqsave(&dirty_lock, flags);
	dirty_from = min(dirty_from, from);
	dirty_to = max(dirty_to, to);
	spin_unlock_irqrestore(&dirty_lock, flags);
	schedule_delayed_work(&info->deferred_work, deferred.delay);
}

static void changed_lines(u32 y, u32 height)
{
	changed(y * info->fix.line_length, (y + height) * info->fix.line_length);
}

static void op_fillrect(struct fb_info *i, const struct fb_fillrect *r)
{
	cfb_fillrect(i, r);
	changed_lines(r->dy, r->height);
}

static void op_copyarea(struct fb_info *i, const struct fb_copyarea *a)
{
	cfb_copyarea(i, a);
	changed_lines(a->dy, a->height);
}

static void op_imageblit(struct fb_info *i, const struct fb_image *image)
{
	cfb_imageblit(i, image);
	changed_lines(image->dy, image->height);
}

static ssize_t op_write(struct fb_info *i, const char __user *buf, size_t count, loff_t *pos)
{
	u32 at = *pos;

	if (*pos >= i->fix.smem_len)
		return -EFBIG;
	count = min_t(size_t, count, i->fix.smem_len - at);
	if (copy_from_user((void __force *)i->screen_base + at, buf, count))
		return -EFAULT;
	*pos += count;
	changed(at, at + count);
	return count;
}

static int op_check_var(struct fb_var_screeninfo *v, struct fb_info *i)
{
	u16 m, n, r;
	int f, step;

	if (v->bits_per_pixel == 15) {		/* the way SDL asks for 1:5:5:5 */
		v->bits_per_pixel = 16;
		v->red.length = v->green.length = v->blue.length = 5;
	}
	f = svga_match_format(formats, v, NULL);
	if (f < 0)
		return f;
	step = formats[f].xresstep;
	v->xres = roundup(v->xres, 8);
	v->xres_virtual = roundup(v->xres, step);
	v->yres_virtual = v->yres;	/* scrolling happens in system memory */
	v->xoffset = v->yoffset = 0;
	if (v->yres <= 300)		/* a VGA monitor needs about 400 lines or more */
		v->vmode |= FB_VMODE_DOUBLE;
	if (!v->xres || !v->yres || !v->pixclock || v->xres > 2048 || v->yres > 2048 ||
	    v->xres_virtual * v->yres * v->bits_per_pixel / 8 > VS3D_VRAM_BYTES)
		return -EINVAL;
	if (svga_check_timings(&timing_regs, v, i->node))
		return -EINVAL;
	return svga_compute_pll(&pll, PICOS2KHZ(v->pixclock), &m, &n, &r, i->node);
}

static int op_set_par(struct fb_info *i)
{
	svga_match_format(formats, &i->var, &i->fix);
	i->fix.line_length = i->var.xres_virtual * i->var.bits_per_pixel / 8;
	mutex_lock(&card_lock);
	if (!paused)
		show();
	mutex_unlock(&card_lock);
	return 0;
}

static int op_setcolreg(unsigned n, unsigned r, unsigned g, unsigned b, unsigned a,
			struct fb_info *i)
{
	const struct fb_var_screeninfo *v = &i->var;

	if (n > 255)
		return -EINVAL;
	if (v->bits_per_pixel == 8) {
		palette[n].r = r >> 10;
		palette[n].g = g >> 10;
		palette[n].b = b >> 10;
		if (!paused)
			load_color(n);
	} else if (n < 16) {
		pseudo_palette[n] = r >> (16 - v->red.length) << v->red.offset |
				    g >> (16 - v->green.length) << v->green.offset |
				    b >> (16 - v->blue.length) << v->blue.offset;
	}
	return 0;
}

static int op_blank(int blank, struct fb_info *i)
{
	static const u8 sync[] = { 0x00, 0x00, 0x04, 0x02, 0x06 };

	if (blank < 0 || blank > FB_BLANK_POWERDOWN)
		return -EINVAL;
	if (!paused) {
		svga_wcrt_mask(NULL, 0x56, sync[blank], 0x06);
		svga_wseq_mask(NULL, 0x01, blank ? 0x20 : 0x00, 0x20);
	}
	return 0;
}

static struct fb_ops ops = {
	.owner = THIS_MODULE,
	.fb_write = op_write,
	.fb_check_var = op_check_var,
	.fb_set_par = op_set_par,
	.fb_setcolreg = op_setcolreg,
	.fb_blank = op_blank,
	.fb_fillrect = op_fillrect,
	.fb_copyarea = op_copyarea,
	.fb_imageblit = op_imageblit,
};

bool vs3d_fb_active(void)
{
	return info;
}

void vs3d_fb_pause(void)
{
	mutex_lock(&card_lock);
	paused = true;
	mutex_unlock(&card_lock);
}

static int guest_var(const struct vs3d_guest *g, struct fb_var_screeninfo *v)
{
	char name[32];

	if ((g->bits != 8 && g->bits != 15 && g->bits != 16 && g->bits != 32) || g->width > 2048 ||
	    g->height > 2048 || !g->height || (g->pitch & 7) || g->pitch > 8184 ||
	    g->width * ((g->bits + 7) / 8) > g->pitch || g->start > VS3D_VRAM_BYTES ||
	    g->pitch * g->height > VS3D_VRAM_BYTES - g->start)
		return -EINVAL;
	snprintf(name, sizeof(name), "%ux%u-%u", g->width, g->height, g->bits == 15 ? 16 : g->bits);
	memset(v, 0, sizeof(*v));
	if (!fb_find_mode(v, info, name, NULL, 0, NULL, 16) || v->xres != g->width ||
	    v->yres != g->height)
		return -EINVAL;
	if (g->bits == 15 || g->bits == 16) {
		v->bits_per_pixel = 16;
		v->red.length = v->blue.length = 5;
		v->green.length = g->bits - 10;
	}
	return op_check_var(v, info);
}

int vs3d_fb_guest_check(const struct vs3d_guest *g)
{
	struct fb_var_screeninfo v;

	return info ? guest_var(g, &v) : -ENODEV;
}

void vs3d_fb_guest(const struct vs3d_guest *g)
{
	struct fb_var_screeninfo v;

	if (guest_var(g, &v))
		return;
	program(&v, g->pitch);
	svga_wcrt_mask(NULL, 0x32, 0x10, 0x10);	/* interrupts */
	vs3d_mode_flip(g->start);
}

void vs3d_fb_resume(void)
{
	mutex_lock(&card_lock);
	paused = false;
	show();
	mutex_unlock(&card_lock);
}

int vs3d_fb_init(struct pci_dev *pdev, void __iomem *vram)
{
	int ret = -ENOMEM;

	if (!fb)
		return 0;
	card = vram;
	info = framebuffer_alloc(0, &pdev->dev);
	if (!info)
		return ret;
	info->screen_base = (void __iomem *)vzalloc(VS3D_VRAM_BYTES);
	if (!info->screen_base || fb_alloc_cmap(&info->cmap, 256, 0))
		goto err;
	info->screen_size = info->fix.smem_len = VS3D_VRAM_BYTES;
	info->fix.smem_start = (unsigned long)info->screen_base;	/* not the card: see mmap */
	strcpy(info->fix.id, "vs3d");
	info->fbops = &ops;
	info->pseudo_palette = pseudo_palette;
	info->flags = FBINFO_DEFAULT | FBINFO_VIRTFB | FBINFO_READS_FAST;
	ret = -EINVAL;
	if (!fb_find_mode(&info->var, info, mode, NULL, 0, NULL, 16)) {
		dev_err(&pdev->dev, "fb: the card cannot show mode %s\n", mode);
		goto err;
	}
	if (vs3d_mode_save(&text)) {
		ret = -ENOMEM;
		goto err;
	}
	info->fbdefio = &deferred;
	fb_deferred_io_init(info);
	ret = register_framebuffer(info);
	if (ret) {
		fb_deferred_io_cleanup(info);
		vs3d_mode_restore(&text);
		goto err;
	}
	dev_info(&pdev->dev, "2D stream on fb%d, %ux%u, %u bits\n", info->node, info->var.xres,
		 info->var.yres, info->var.bits_per_pixel);
	return 0;
err:
	fb_dealloc_cmap(&info->cmap);
	vfree((void __force *)info->screen_base);
	framebuffer_release(info);
	info = NULL;
	return ret;
}

void vs3d_fb_exit(void)
{
	if (!info)
		return;
	unregister_framebuffer(info);
	fb_deferred_io_cleanup(info);
	vs3d_mode_restore(&text);
	fb_dealloc_cmap(&info->cmap);
	vfree((void __force *)info->screen_base);
	framebuffer_release(info);
	info = NULL;
}
