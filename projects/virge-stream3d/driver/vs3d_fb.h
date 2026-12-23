/* SPDX-License-Identifier: GPL-2.0 */
#ifndef VS3D_FB_H
#define VS3D_FB_H
#include <linux/pci.h>
#include "vs3d_ioctl.h"

/* 2D stream: /dev/fb0 for the console, X and everything that uses a Linux framebuffer. */
int vs3d_fb_init(struct pci_dev *pdev, void __iomem *vram);
void vs3d_fb_exit(void);
bool vs3d_fb_active(void);
void vs3d_fb_pause(void);	/* the card changes to 3D; drawing continues in system memory */
int vs3d_fb_guest_check(const struct vs3d_guest *g);
void vs3d_fb_guest(const struct vs3d_guest *g);	/* while paused: shows the guest's screen */
void vs3d_fb_resume(void);	/* back to 2D with everything drawn in between */

#endif
