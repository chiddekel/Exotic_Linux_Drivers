/* SPDX-License-Identifier: MIT
 * /dev/vs3d in software, for host tests of everything above the kernel: lib/vs3d.c is compiled
 * with open and ioctl renamed to these two. Checks like the driver, draws with tests/model.c. */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include "card.h"
#include "model.h"

unsigned char card_vram[VS3D_VRAM_BYTES];
unsigned card_frames, card_rejected;
static unsigned fence, front;
static const unsigned buffer[2] = { VS3D_BUF0, VS3D_BUF1 };

int card_open(const char *name, int flags, ...)
{
	if (strcmp(name, "/dev/vs3d")) {
		errno = 0;		/* no console: nothing to guard */
		return -1;
	}
	return open("/dev/null", flags);
}

static int submit(struct vs3d_submit *s)
{
	const unsigned *cmd = (const unsigned *)(unsigned long)s->cmds;
	struct vs3d_check c;

	if (vs3d_validate(cmd, s->bytes / 4, &c)) {
		s->err_code = c.code, s->err_dword = c.dword, s->err_reg = c.reg;
		s->err_value = c.value, s->err_min = c.min, s->err_max = c.max;
		card_rejected++;
		errno = EINVAL;
		return -1;
	}
	model_run(card_vram, buffer[!front], cmd, s->bytes / 4);
	front = !front;
	s->fence = ++fence;
	card_frames++;
	return 0;
}

int card_ioctl(int fd, unsigned long cmd, ...)
{
	va_list ap;
	void *arg;

	(void)fd;
	va_start(ap, cmd);
	arg = va_arg(ap, void *);
	va_end(ap);
	switch (cmd) {
	case VS3D_GET_INFO:
		((struct vs3d_info *)arg)->version = VS3D_VERSION;
		return 0;
	case VS3D_SUBMIT:
		return submit(arg);
	case VS3D_UPLOAD: {
		struct vs3d_upload *u = arg;

		memcpy(card_vram + VS3D_TEX_BASE + u->slot * VS3D_TEX_BYTES,
		       (const void *)(unsigned long)u->data, VS3D_TEX_BYTES);
		return 0;
	}
	case VS3D_READBACK:
		memcpy((void *)(unsigned long)((struct vs3d_readback *)arg)->data, card_vram + buffer[front],
		       VS3D_PITCH * VS3D_HEIGHT);
		return 0;
	default:
		return 0;
	}
}
