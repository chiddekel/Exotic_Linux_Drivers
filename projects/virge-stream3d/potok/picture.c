/* SPDX-License-Identifier: GPL-2.0-or-later
 * The numbers go to the card as they are: DMA carries them, the 2D engine writes them into the
 * hidden buffer, and buffer and colours change together at the retrace. */
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "picture.h"
#include "../driver/vs3d_ioctl.h"
#include "../driver/vs3d_regs.h"

enum { PIECE = 60000, BLIT = 0xcc << 17 | 3 << 25 | 2 << 10 | BLT_FROM_CPU | 1 << 5 | 1 << 1 | BLT_AUTOEXEC };

struct potok_picture {
	int fd, width, height, hidden;
	struct vs3d_guest mode;
	unsigned cmd[PIECE + PIECE / 1000 + 256];
};

static int submit(struct potok_picture *p, unsigned n)
{
	struct vs3d_submit s;

	memset(&s, 0, sizeof(s));
	s.cmds = (unsigned long)p->cmd;
	s.bytes = 4 * n;
	s.flags = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ;
	s.timeout_ms = 1000;
	return ioctl(p->fd, VS3D_SUBMIT, &s);
}

static unsigned target(struct potok_picture *p, unsigned start)
{
	unsigned n = 0, *c = p->cmd;

	c[n++] = PKT(0xa4d4, 3); c[n++] = 0; c[n++] = start; c[n++] = p->mode.width - 1;
	c[n++] = PKT(0xa4e0, 2); c[n++] = p->mode.height - 1; c[n++] = p->mode.pitch << 16 | p->mode.pitch;
	return n;
}

/* Black for the part of the screen that the picture does not use. */
static int clear(struct potok_picture *p, unsigned start)
{
	unsigned n = target(p, start), *c = p->cmd;

	c[n++] = PKT(0xa4f0, 2); c[n++] = 0; c[n++] = 0;
	c[n++] = PKT(BLT_CMD_SET, 4);
	c[n++] = 2 << 27 | 0xf0 << 17 | 3 << 25 | 1 << 8 | 1 << 5 | BLT_AUTOEXEC;
	c[n++] = (p->mode.width - 1) << 16 | p->mode.height; c[n++] = 0; c[n++] = 0;
	return submit(p, n);
}

struct potok_picture *potok_picture_open(int width, int height)
{
	struct potok_picture *p;
	struct vs3d_guest *m;

	if (width < 8 || width > 640 || height < 1 || height > 480 || width & 7)
		return NULL;
	p = calloc(1, sizeof(*p));
	if (!p)
		return NULL;
	m = &p->mode;
	m->width = width <= 320 && height <= 240 ? 320 : 640;
	m->height = m->width * 3 / 4;
	m->bits = 8;
	m->pitch = m->width;
	p->width = width;
	p->height = height;
	p->hidden = 1;
	p->fd = width * 2 <= (int)m->width ? -1 : open("/dev/vs3d", O_RDWR | O_CLOEXEC);
	if (p->fd >= 0 && !ioctl(p->fd, VS3D_GUEST_MODE, m) && !clear(p, 0) && !clear(p, m->pitch * m->height))
		return p;
	potok_picture_close(p);
	return NULL;
}

void potok_picture_close(struct potok_picture *p)
{
	if (p->fd >= 0) {
		ioctl(p->fd, VS3D_RESTORE_MODE);
		close(p->fd);
	}
	free(p);
}

void potok_picture_colours(struct potok_picture *p, const unsigned char rgb[256][3])
{
	struct vs3d_palette pal;

	memset(&pal, 0, sizeof(pal));
	memcpy(pal.rgb, rgb, 256 * 3);
	ioctl(p->fd, VS3D_GUEST_PALETTE, &pal);
}

int potok_picture_commit(struct potok_picture *p, potok_line line, void *of)
{
	unsigned start = p->hidden * p->mode.pitch * p->mode.height, words = p->width / 4;
	unsigned lines = PIECE / words, per = 1024 / words;	/* whole lines in one packet */
	unsigned height = p->height, y, i, n, h, *c = p->cmd;

	for (y = 0; y < height; y += h) {
		h = height - y < lines ? height - y : lines;
		n = target(p, start);
		c[n++] = PKT(BLT_CMD_SET, 4);
		c[n++] = BLIT;
		c[n++] = (p->width - 1) << 16 | h;
		c[n++] = 0;
		c[n++] = (p->mode.width - p->width) / 2 << 16 | ((p->mode.height - height) / 2 + y);
		for (i = 0; i < h; i++, n += words) {
			if (i % per == 0) {
				c[n] = PKT_IMAGE((h - i < per ? h - i : per) * words);
				n++;
			}
			line(of, y + i, (unsigned char *)&c[n]);
		}
		c[n++] = PKT(BLT_CMD_SET, 2); c[n++] = CMD_NOP; c[n++] = 0;
		if (submit(p, n))
			return -1;
	}
	p->hidden = !p->hidden;
	return ioctl(p->fd, VS3D_GUEST_FLIP, &start);
}
