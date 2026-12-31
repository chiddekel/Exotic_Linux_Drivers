/* SPDX-License-Identifier: GPL-2.0-or-later
 * Picture output of DOSEMU for vs3d.ko. A game in a 256 colour mode writes into the VGA memory
 * that DOSEMU emulates. The 8 bit pixels go to the card as they are: DMA carries them, the card
 * writes them into the hidden buffer, and buffer and colours change together at the retrace.
 * Text and all other modes stay with SDL.
 *
 * VS3D_OUT=0 switches this off. VS3D_OUT_LOG=FILE adds a line of numbers every 5 seconds. */
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <unistd.h>
#include "emu.h"
#include "vgaemu.h"
#include "vs3d_ioctl.h"
#include "vs3d_regs.h"
#include "vs3d_out.h"
#include "vs3d_phd.h"

enum { PIECE = 60000, LINES = 16, BLIT = 0xcc << 17 | 3 << 25 | 2 << 10 | BLT_FROM_CPU | 1 << 5 | 1 << 1 | BLT_AUTOEXEC };

static int fd = -2, active, width, height, hidden;
static struct vs3d_guest mode;
static struct vs3d_palette pal;
static unsigned cmd[PIECE + PIECE / 1000 + 256];
static FILE *logfile;
static double since, spent, last;
static unsigned pictures, count[LINES], hash[LINES];

static double now(void)
{
  struct timeval t;

  gettimeofday(&t, NULL);
  return t.tv_sec + t.tv_usec / 1e6;
}

static void leave(void)
{
  if (!active) return;
  active = 0;
  ioctl(fd, VS3D_RESTORE_MODE);
  /* what SDL shows is old by now */
  vga.reconfig.mem = vga.reconfig.display = 1;
  dirty_all_video_pages();
  dirty_all_vga_colors();
}

static int submit(unsigned n)
{
  struct vs3d_submit s;

  memset(&s, 0, sizeof(s));
  s.cmds = (unsigned long)cmd;
  s.bytes = 4 * n;
  s.flags = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ;
  s.timeout_ms = 1000;
  return ioctl(fd, VS3D_SUBMIT, &s);
}

static unsigned target(unsigned *c, unsigned start)
{
  unsigned n = 0;

  c[n++] = PKT(0xa4d4, 3); c[n++] = 0; c[n++] = start; c[n++] = mode.width - 1;
  c[n++] = PKT(0xa4e0, 2); c[n++] = mode.height - 1; c[n++] = mode.pitch << 16 | mode.pitch;
  return n;
}

/* black for the part of the screen that the game does not use */
static int clear(unsigned start)
{
  unsigned n = target(cmd, start);

  cmd[n++] = PKT(0xa4f0, 2); cmd[n++] = 0; cmd[n++] = 0;
  cmd[n++] = PKT(BLT_CMD_SET, 4);
  cmd[n++] = 2 << 27 | 0xf0 << 17 | 3 << 25 | 1 << 8 | 1 << 5 | BLT_AUTOEXEC;
  cmd[n++] = (mode.width - 1) << 16 | mode.height; cmd[n++] = 0; cmd[n++] = 0;
  return submit(n);
}

static int enter(void)
{
  if (fd == -2) {
    const char *s = getenv("VS3D_OUT");

    fd = s && *s == '0' ? -1 : open("/dev/vs3d", O_RDWR | O_CLOEXEC);
    s = getenv("VS3D_OUT_LOG");
    if (s) logfile = fopen(s, "a");
  }
  if (fd < 0) return 0;
  memset(&mode, 0, sizeof(mode));
  mode.width = vga.width <= 320 && vga.height <= 240 ? 320 : 640;
  mode.height = mode.width * 3 / 4;
  mode.bits = 8;
  mode.pitch = mode.width;
  if (vga.width > mode.width || vga.height > mode.height || vga.width * 2 <= mode.width || (vga.width & 7) ||
      ioctl(fd, VS3D_GUEST_MODE, &mode))
    return 0;
  active = 1;
  width = vga.width;
  height = vga.height;
  hidden = 1;
  dirty_all_video_pages();
  dirty_all_vga_colors();
  since = now();
  spent = 0;
  pictures = 0;
  memset(count, 0, sizeof(count));
  return !clear(0) && !clear(mode.pitch * mode.height);
}

static void copy_line(unsigned char *to, unsigned y)
{
  unsigned at = vga.display_start + y * vga.scan_len, x;
  const unsigned char *p = vga.mem.base + at;

  if (vga.mem.planes != 4) {
    memcpy(to, p, width);
    return;
  }
  for (x = 0; x < width / 4; x++) {	/* mode X: every fourth pixel in the same plane */
    ((unsigned *)to)[x] = p[x] | p[x + 0x10000] << 8 | p[x + 0x20000] << 16 | (unsigned)p[x + 0x30000] << 24;
  }
}

static int send_picture(void)
{
  unsigned start = hidden * mode.pitch * mode.height;
  unsigned lines = PIECE / (width / 4), y, i, k, n, h;

  if (lines > height) lines = height;
  for (y = 0; y < height; y += h) {
    unsigned per = 1024 / (width / 4);	/* whole lines in one packet */

    h = height - y < lines ? height - y : lines;
    n = target(cmd, start);
    cmd[n++] = PKT(BLT_CMD_SET, 4);
    cmd[n++] = BLIT;
    cmd[n++] = (width - 1) << 16 | h;
    cmd[n++] = 0;
    cmd[n++] = (mode.width - width) / 2 << 16 | ((mode.height - height) / 2 + y);
    for (i = 0; i < h; i++) {
      if (i % per == 0) {
        cmd[n] = PKT_IMAGE((h - i < per ? h - i : per) * (width / 4));
        n++;
      }
      copy_line((unsigned char *)&cmd[n], y + i);
      if (logfile && (y + i) % (height / LINES) == height / LINES / 2 && (y + i) / (height / LINES) < LINES) {
        unsigned l = (y + i) / (height / LINES), v = 0;

        for (k = 0; k < width / 4; k++) v = (v << 5 | v >> 27) ^ cmd[n + k];
        count[l] += v != hash[l];
        hash[l] = v;
      }
      n += width / 4;
    }
    cmd[n++] = PKT(BLT_CMD_SET, 2); cmd[n++] = CMD_NOP; cmd[n++] = 0;
    if (submit(n)) return -1;
  }
  hidden = !hidden;
  return ioctl(fd, VS3D_GUEST_FLIP, &start);
}

/* The card is needed for the 3D pictures of the game: only one of the two can hold it. */
void vs3d_out_release(void)
{
  if (fd < 0) return;
  leave();
  close(fd);
  fd = -2;
}

int vs3d_out_update(vga_emu_update_type *veut)
{
  static unsigned display_start, scan_len;
  DAC_entry col[256];
  int changed, i;
  double t;

  if (vs3d_phd_update(vga.mode_class == GRAPH && vga.mode_type == P8)) return 0;
  if (vga.mode_class != GRAPH || vga.mode_type != P8 || fd == -1) {
    leave();
    return -1;
  }
  if (!active || vga.width != width || vga.height != height) {
    leave();
    if (!enter()) {
      leave();
      return -1;
    }
  }
  if (vga.config.video_off) return 0;
  t = now();
  if (t > last && t - last < 0.014) return 0;	/* the monitor shows no more */

  veut->base = vga.mem.base;
  veut->display_start = vga.display_start;
  veut->display_end = vga.display_start + vga.scan_len * vga.height;
  veut->max_len = veut->max_max_len = 0;
  veut->update_gran = 0;
  changed = display_start != vga.display_start || scan_len != vga.scan_len;
  display_start = vga.display_start;
  scan_len = vga.scan_len;
  while (vga_emu_update(veut) > 0) changed = 1;

  i = changed_vga_colors(col);
  if (i) {
    int down = vga.dac.bits > 6 ? vga.dac.bits - 6 : 0;

    changed = 1;
    while (i--) {
      pal.rgb[col[i].index][0] = col[i].r >> down;
      pal.rgb[col[i].index][1] = col[i].g >> down;
      pal.rgb[col[i].index][2] = col[i].b >> down;
    }
    ioctl(fd, VS3D_GUEST_PALETTE, &pal);
  }
  if (!changed) return 0;
  if (send_picture()) {
    error("vs3d: picture refused, back to SDL\n");
    leave();
    fd = -1;
    return -1;
  }
  last = t;
  pictures++;
  t = now();
  spent += t - last;
  if (t - since >= 5) {
    unsigned most = 0;

    for (i = 0; i < LINES; i++) most = count[i] > most ? count[i] : most;
    if (logfile) {
      fprintf(logfile, "OUT %dx%d planes %d: %.1f sent/s, %.1f different/s, %.2f ms each\n", width, height,
              vga.mem.planes, pictures / (t - since), most / (t - since), spent * 1e3 / pictures);
      fflush(logfile);
    }
    since = t;
    spent = 0;
    pictures = 0;
    memset(count, 0, sizeof(count));
  }
  return 1;
}
