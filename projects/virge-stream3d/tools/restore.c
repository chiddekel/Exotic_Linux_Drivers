/* SPDX-License-Identifier: MIT
 * vs3d-restore: back to a readable text console by hand. */
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include "../driver/vs3d_ioctl.h"

int main(void)
{
	int fd = open("/dev/vs3d", O_RDWR), tty = open("/dev/tty0", O_RDWR | O_NOCTTY);

	/* Closing the device restores the registers, text and fonts saved by SET_MODE. */
	if (fd >= 0) {
		if (ioctl(fd, VS3D_RESTORE_MODE))
			perror("RESTORE_MODE");
		close(fd);
	} else if (errno == EBUSY) {
		fprintf(stderr, "a program still uses the card; stop it first (fuser /dev/vs3d)\n");
		return 1;
	}
	/* A killed SDL program (DOSBox) also leaves switching between consoles locked. */
	if (tty >= 0)
		ioctl(tty, VT_UNLOCKSWITCH, 1);
	/* Leaving graphics mode makes the console draw its contents again. */
	if (tty < 0 || ioctl(tty, KDSETMODE, KD_TEXT)) {
		fprintf(stderr, "console: %s\n", strerror(errno));
		return 1;
	}
	return 0;
}
