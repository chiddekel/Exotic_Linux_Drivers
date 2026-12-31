// SPDX-License-Identifier: GPL-2.0
/* No kernel calls here: tests/host.c compiles this file on the development machine. */
#include "vs3d_core.h"

static int fail(struct vs3d_check *c, __u32 code, __u32 dword, __u32 reg, __u32 value,
		__u32 min, __u32 max)
{
	c->code = code;
	c->dword = dword;
	c->reg = reg;
	c->value = value;
	c->min = min;
	c->max = max;
	return -1;
}

int vs3d_validate(const __u32 *cmd, __u32 n, struct vs3d_check *c)
{
	__u32 pos = 0, set = 0, tex = 0, tex_ok = 0, tys = 0, tys_ok = 0;

	c->code = VS3D_E_NONE;
	c->triangles = 0;
	c->textures = 0;
	while (pos < n) {
		__u32 h = cmd[pos], reg = PKT_REG(h), len = PKT_LEN(h), i;

		/* Two registers at least, so that vs3d_ring_fill() can always split. */
		if ((h & 0xc0000000) || len < 2 || len > VS3D_MAX_PACKET)
			return fail(c, VS3D_E_HEADER, pos, reg, h, 0, 0);
		if (len > n - pos - 1)
			return fail(c, VS3D_E_TRUNCATED, pos, reg, len, 0, n - pos - 1);
		for (i = pos + 1; i <= pos + len; i++, reg += 4) {
			__u32 v = cmd[i];

			switch (reg) {
			case TEX_BASE:
				if (v < VS3D_TEX_BASE || v > VS3D_VRAM_BYTES - VS3D_TEX_BYTES ||
				    (v & (VS3D_TEX_BYTES - 1)))
					return fail(c, VS3D_E_VALUE, i, reg, v, VS3D_TEX_BASE,
						    VS3D_VRAM_BYTES - VS3D_TEX_BYTES);
				tex = (v - VS3D_TEX_BASE) / VS3D_TEX_BYTES;
				tex_ok = 1;
				break;
			case CMD_SET:
				if (v != CMD_FLAT && v != CMD_TEX && v != CMD_LIT &&
				    v != CMD_LIT_KEY && v != CMD_MIX)
					return fail(c, VS3D_E_VALUE, i, reg, v, CMD_FLAT, CMD_TEX);
				set = v;
				break;
			case TBV:
			case TBU:
				if (v)
					return fail(c, VS3D_E_VALUE, i, reg, v, 0, 0);
				break;
			case TEX_BDR_CLR:
			case TDXDY12:
			case TDXDY01:
			case TDXDY02:
				break;
			case TXEND12:
			case TXEND01:
			case TXS:
				/* S11.20, "S must be 0" (sec. 19) */
				if (v >> 31)
					return fail(c, VS3D_E_VALUE, i, reg, v, 0, 0x7fffffff);
				break;
			case TYS:
				if (v >= VS3D_HEIGHT)
					return fail(c, VS3D_E_VALUE, i, reg, v, 0, VS3D_HEIGHT - 1);
				tys = v;
				tys_ok = 1;
				break;
			case TY01_Y12: {
				__u32 lines = (v >> 16 & 0x7ff) + (v & 0x7ff);

				if (v & 0x7800f800)
					return fail(c, VS3D_E_VALUE, i, reg, v, 0, 0x87ff07ff);
				if (!set || !tys_ok || ((set >> 27 & 15) && !tex_ok))
					return fail(c, VS3D_E_STATE, i, reg, v, 0, 0);
				/* Drawn upwards from TYS. */
				if (!lines || lines > tys + 1)
					return fail(c, VS3D_E_LINES, i, reg, lines, 1, tys + 1);
				if (set >> 27 & 15)
					c->textures |= 1ull << tex;
				c->triangles++;
				break;
			}
			default:
				if ((reg >= TDVDX && reg <= TUS) || (reg >= TDGDX_DBDX && reg <= TAS_RS))
					break;
				return fail(c, VS3D_E_REGISTER, i, reg, v, 0, 0);
			}
		}
		pos += len + 1;
	}
	return 0;
}

/* Dwords of picture that a blit from the CPU takes, or -1 if this one is not supported. */
static int image_dwords(__u32 cmd, __u32 size)
{
	__u32 width = (size >> 16 & 0x7ff) + 1, height = size & 0x7ff;
	__u32 bytes = (cmd >> 2 & 7) + 1, align = 1u << (cmd >> 10 & 3);

	if ((cmd >> 27 & 15) || bytes > 3 || align > 4 || (cmd >> 12 & 3))
		return -1;
	bytes = cmd & BLT_MONO ? (width + 7) / 8 : width * bytes;
	return (((bytes + align - 1) & ~(align - 1)) * height + 3) / 4;
}

int vs3d_validate_guest(const __u32 *cmd, __u32 n, struct vs3d_check *c)
{
	__u32 pos = 0, blt = 0, size = 0, image = 0;
	int have_size = 0;

	c->code = VS3D_E_NONE;
	c->triangles = 0;
	c->textures = 0;
	while (pos < n) {
		__u32 h = cmd[pos], reg = PKT_REG(h), len = PKT_LEN(h), i;

		if (h & PKT_IMAGE_BIT) {
			if (h != PKT_IMAGE(len) || !len || len > VS3D_MAX_IMAGE_PACKET || len > image)
				return fail(c, VS3D_E_HEADER, pos, 0, h, 1, image);
			if (len > n - pos - 1)
				return fail(c, VS3D_E_TRUNCATED, pos, 0, len, 0, n - pos - 1);
			image -= len;
			pos += len + 1;
			continue;
		}
		if (image || (h & 0xc0000000) || len < 2 || len > VS3D_MAX_PACKET)
			return fail(c, VS3D_E_HEADER, pos, reg, h, 0, 0);
		if (len > n - pos - 1)
			return fail(c, VS3D_E_TRUNCATED, pos, reg, len, 0, n - pos - 1);
		for (i = pos + 1; i <= pos + len; i++, reg += 4) {
			if (image)		/* a register write between the blit and its picture */
				return fail(c, VS3D_E_VALUE, i, reg, cmd[i], 0, 0);
			if (reg < ENGINE_FIRST || reg > ENGINE_LAST)
				return fail(c, VS3D_E_REGISTER, i, reg, cmd[i], 0, 0);
			/* the 2D line and polygon commands share their register with the blit */
			if ((reg == LINE_CMD_SET || reg == POLY_CMD_SET) && (cmd[i] & BLT_FROM_CPU))
				return fail(c, VS3D_E_VALUE, i, reg, cmd[i], 0, 0);
			c->triangles += reg == TY01_Y12;
			if (reg == BLT_SIZE) {
				size = cmd[i];
				have_size = 1;
			}
			if (reg == BLT_CMD_SET)
				blt = cmd[i];
			if ((blt & BLT_FROM_CPU) &&
			    reg == (blt & BLT_AUTOEXEC ? BLT_DEST_XY : BLT_CMD_SET)) {
				int dwords = have_size ? image_dwords(blt, size) : -1;

				if (dwords < 0)
					return fail(c, VS3D_E_VALUE, i, reg, cmd[i], 0, 0);
				image = dwords;
			}
		}
		pos += len + 1;
	}
	if (image)
		return fail(c, VS3D_E_TRUNCATED, n, 0, image, 0, 0);
	/* The next buffer could start this blit again, without a picture. */
	if ((blt & BLT_FROM_CPU) && (blt & BLT_AUTOEXEC))
		return fail(c, VS3D_E_VALUE, n, BLT_CMD_SET, blt, 0, 0);
	return 0;
}

/* Equal indices mean empty, so one dword always stays free. A packet never crosses the end:
 * it is split there, which costs one more header. The space before the end is never left at
 * one dword, because a header alone is not a packet. */
__u32 vs3d_ring_fill(struct vs3d_ring *r, __u32 rd, const __u32 *cmd, __u32 pos, __u32 n,
		     __u32 max)
{
	__u32 free = (rd - r->wr - 1) & (r->size - 1), used = 0;

	while (pos < n) {
		__u32 h = cmd[pos], len = PKT_LEN(h), tail = r->size - r->wr;
		__u32 image = h & PKT_IMAGE_BIT;
		__u32 first = len, need = len + 1, i;

		if (len + 1 > tail)
			first = tail - 1;
		else if (len + 1 == tail - 1)
			first = len - 1;
		if (first != len)
			need++;
		if (need > free - used || used + need > max)
			break;
		r->mem[r->wr++] = image | PKT(PKT_REG(h), first);
		for (i = 0; i < first; i++)
			r->mem[r->wr++] = cmd[pos + 1 + i];
		r->wr &= r->size - 1;
		if (first != len) {
			r->mem[r->wr++] = image | PKT(image ? 0 : PKT_REG(h) + 4 * first, len - first);
			for (; i < len; i++)
				r->mem[r->wr++] = cmd[pos + 1 + i];
			r->wr &= r->size - 1;
		}
		used += need;
		pos += len + 1;
	}
	return pos;
}

static int op_inside(__u32 surface, __u32 x, __u32 y, const struct vs3d_op *o, __u32 width, __u32 lines,
		     __u64 *textures)
{
	if (surface >= VS3D_SLOT(0) && surface < VS3D_SLOT(VS3D_TEX_SLOTS)) {
		*textures |= 1ull << (surface - VS3D_SLOT(0));
		width = lines = 1 << VS3D_TEX_LOG2;
	} else if (surface != VS3D_PREVIOUS && surface != VS3D_CURRENT) {
		return 0;
	}
	return x + o->w <= width && y + o->h <= lines;
}

int vs3d_op_check(const struct vs3d_op *o, __u32 width, __u32 lines, __u64 *textures)
{
	if ((o->flags & ~VS3D_OP_AFTER) || !o->w || !o->h || o->dst == VS3D_PREVIOUS ||
	    ((o->fg | o->bg) >> 16) ||
	    !op_inside(o->dst, o->dx, o->dy, o, width, lines, textures) ||
	    !op_inside(o->src, o->sx, o->sy, o, width, lines, textures))
		return -1;
	/* The order of the pixels must not matter. */
	if (o->src == o->dst && (o->sx != o->dx || o->sy != o->dy) &&
	    o->sx < o->dx + o->w && o->dx < o->sx + o->w && o->sy < o->dy + o->h && o->dy < o->sy + o->h)
		return -1;
	return 0;
}

static __u32 op_base(__u32 surface, __u32 shown, __u32 drawn)
{
	return surface == VS3D_PREVIOUS ? shown : surface == VS3D_CURRENT ? drawn :
	       VS3D_TEX_BASE + (surface - VS3D_SLOT(0)) * VS3D_TEX_BYTES;
}

__u32 *vs3d_op_write(__u32 *p, const struct vs3d_op *o, __u32 shown, __u32 drawn, __u32 pitch)
{
	*p++ = PKT(BLT_SRC_BASE, BLT_REGS);
	*p++ = op_base(o->src, shown, drawn);
	*p++ = op_base(o->dst, shown, drawn);
	*p++ = (__u32)o->dx << 16 | (o->dx + o->w - 1);
	*p++ = (__u32)o->dy << 16 | (o->dy + o->h - 1);
	*p++ = (o->dst < VS3D_SLOT(0) ? pitch : 2 << VS3D_TEX_LOG2) << 16 |
	       (o->src < VS3D_SLOT(0) ? pitch : 2 << VS3D_TEX_LOG2);
	*p++ = o->pattern[0];
	*p++ = o->pattern[1];
	*p++ = o->bg;
	*p++ = o->fg;
	*p++ = 0;
	*p++ = 0;
	*p++ = BLT_CMD(o->rop);
	*p++ = (__u32)(o->w - 1) << 16 | o->h;
	*p++ = (__u32)o->sx << 16 | o->sy;
	*p++ = (__u32)o->dx << 16 | o->dy;
	return p;
}

int vs3d_wide_check(const struct vs3d_wide *w)
{
	return w->margin > VS3D_MAX_MARGIN || (w->margin & 3) || w->hud > VS3D_MAX_HUD ||
	       w->zoom > 1 || w->pad ? -1 : 0;
}

static __s32 limit(__s32 v, __s32 lo, __s32 hi) { return v < lo ? lo : v > hi ? hi : v; }

void vs3d_scan(const struct vs3d_wide *w, __s32 pan, __s32 zoom, struct vs3d_scan *s)
{
	__s32 margin = w->margin * 256, w0, h0, left, top, column, lines = 2 * (VS3D_HEIGHT - w->hud);

	s->x = 0;
	s->width = VS3D_WIDTH;
	s->lines = lines;
	if (!w->zoom) {		/* the CRTC counts in units of 4 bytes, 2 pixels */
		pan = limit(pan, -margin, margin);
		s->start = (margin + pan + 256) >> 9 << 2;
		s->acc_x = s->k1_x = s->k2_x = s->acc_y = s->k1_y = s->k2_y = 0;
		return;
	}
	/* w0 of the buffer's columns fill the screen, h0 / 512 of its lines each screen line. */
	zoom = limit(zoom, 0, VS3D_MAX_ZOOM * 256);
	w0 = VS3D_WIDTH - ((zoom + 128) >> 8);
	left = margin + (VS3D_WIDTH - w0) * 128 + pan;
	left = limit(left, 0, 2 * margin + (VS3D_WIDTH - w0) * 256);
	/* The address must be a multiple of 8 bytes, 4 pixels. What is missing on the left shows
	 * the primary stream: the same picture, not moved. */
	column = (left + 3 * 256 + 255) >> 10 << 2;
	s->x = (column * 256 - left + 128) >> 8;
	if (s->x > 3) {		/* between two pixels: 4 is the next address */
		s->x -= 4;
		column -= 4;
	}
	left -= column * 256 - (__s32)s->x * 256;	/* the rest, -128 to 128 */
	s->width -= s->x;

	/* Source pixel of screen pixel n: floor((n + 0.5) * k1 / (k1 - k2) + rest). */
	s->k1_x = w0;
	s->k2_x = w0 - VS3D_WIDTH;
	s->acc_x = 3 * w0 - 2 * VS3D_WIDTH + (w0 == VS3D_WIDTH ? 0 : 2 * VS3D_WIDTH * left / 256);
	if (s->acc_x < 2 * w0 - 2 * VS3D_WIDTH)
		s->acc_x = 2 * w0 - 2 * VS3D_WIDTH;

	/* The middle line, where the horizon is, stays in place. */
	h0 = w0 * 3 / 4;
	top = (VS3D_HEIGHT - h0) * 128;		/* 1/256 lines */
	s->start = (top >> 8) * (VS3D_PITCH + 4 * w->margin) + 2 * column;
	s->k1_y = h0;
	s->k2_y = h0 - 2 * VS3D_HEIGHT;
	s->acc_y = h0 - 4 * VS3D_HEIGHT + 4 * VS3D_HEIGHT * (top & 255) / 256;
}

int vs3d_shadow_write(struct vs3d_shadow *s, __u32 reg, __u32 value)
{
	__u32 i = (reg - TEX_BASE) / 4;

	if (reg < TEX_BASE || reg > TYS)
		return 1;
	if ((s->known >> i & 1) && s->last[i] == value)
		return 0;
	s->known |= 1ull << i;
	s->last[i] = value;
	return 1;
}
