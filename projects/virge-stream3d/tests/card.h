/* SPDX-License-Identifier: MIT */
#ifndef CARD_H
#define CARD_H
#include "../driver/vs3d_ioctl.h"
extern unsigned char card_vram[VS3D_VRAM_BYTES];
extern unsigned card_frames, card_rejected;
int card_open(const char *name, int flags, ...);
int card_ioctl(int fd, unsigned long cmd, ...);
#endif
