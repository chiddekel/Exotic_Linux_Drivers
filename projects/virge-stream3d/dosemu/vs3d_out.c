/* SPDX-License-Identifier: GPL-2.0-or-later
 * Picture output of DOSEMU through Potok. A game in a 256 colour mode writes into the VGA memory
 * that DOSEMU emulates; the finished picture becomes the next state as one form. Text and all
 * other modes stay with SDL.
 *
 * VS3D_OUT=0 switches this off. VS3D_OUT_LOG=FILE adds a line of numbers every 5 seconds, and
 * VS3D_OUT_DIR=DIRECTORY then also writes the picture there, as out-SECOND.ppm. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "emu.h"
#include "vgaemu.h"
#include "picture.h"
#include "vs3d_out.h"
#include "vs3d_phd.h"

enum { LINES = 16 };

static int width, height, off, asked;	/* off: switched off, or refused a picture */
static struct potok_picture *state;
static unsigned char colours[256][3];
static FILE *logfile;
static double since, spent, last, done;	/* last, done: begin and end of the last picture */
static unsigned pictures, count[LINES], hash[LINES];
static const unsigned char *direct;	/* the last picture, if the VGA memory does not have it */

static double now(void)
{
  struct timeval t;

  gettimeofday(&t, NULL);
  return t.tv_sec + t.tv_usec / 1e6;
}

static void leave(void)
{
  direct = NULL;
  if (!state) return;
  potok_picture_close(state);
  state = NULL;
  /* what SDL shows is old by now */
  vga.reconfig.mem = vga.reconfig.display = 1;
  dirty_all_video_pages();
  dirty_all_vga_colors();
}

static int enter(void)
{
  if (!asked) {
    const char *s = getenv("VS3D_OUT");

    asked = 1;
    off = s && *s == '0';
    s = getenv("VS3D_OUT_LOG");
    if (s) logfile = fopen(s, "a");
  }
  if (off) return 0;
  width = vga.width;
  height = vga.height;
  state = potok_picture_open(width, height);
  if (!state) return 0;
  potok_picture_colours(state, (const unsigned char (*)[3])colours);
  dirty_all_video_pages();
  dirty_all_vga_colors();
  since = now();
  spent = 0;
  pictures = 0;
  memset(count, 0, sizeof(count));
  return 1;
}

static void copy_line(unsigned char *to, unsigned y)
{
  unsigned at = vga.display_start + y * vga.scan_len, x;
  const unsigned char *p = vga.mem.base + at;

  if (direct) {
    memcpy(to, direct + y * width, width);
    return;
  }
  if (vga.mem.planes != 4) {
    memcpy(to, p, width);
    return;
  }
  for (x = 0; x < width / 4; x++) {	/* mode X: every fourth pixel in the same plane */
    ((unsigned *)to)[x] = p[x] | p[x + 0x10000] << 8 | p[x + 0x20000] << 16 | (unsigned)p[x + 0x30000] << 24;
  }
}

static void line(void *of, unsigned y, unsigned char *to)
{
  (void)of;
  copy_line(to, y);
  if (logfile && y % (height / LINES) == height / LINES / 2 && y / (height / LINES) < LINES) {
    unsigned l = y / (height / LINES), v = 0, k;

    for (k = 0; k < width / 4; k++) v = (v << 5 | v >> 27) ^ ((unsigned *)to)[k];
    count[l] += v != hash[l];
    hash[l] = v;
  }
}

/* The picture as it was sent. Slow: only to see what a game shows. */
static void shot(void)
{
  static double first;
  const char *dir = getenv("VS3D_OUT_DIR");
  unsigned char row[640];
  char name[200];
  FILE *f;
  int x, y, step = width > 400 ? 2 : 1;	/* a large picture at half its size */

  if (!first) first = now();
  if (!dir) return;
  snprintf(name, sizeof(name), "%s/out-%03d.ppm", dir, (int)(now() - first));
  f = fopen(name, "wb");
  if (!f) return;
  fprintf(f, "P6\n%d %d\n255\n", width / step, height / step);
  for (y = 0; y < height; y += step) {
    copy_line(row, y);
    for (x = 0; x < width; x += step) {
      const unsigned char *c = colours[row[x]];

      fputc(c[0] << 2, f); fputc(c[1] << 2, f); fputc(c[2] << 2, f);
    }
  }
  fclose(f);
}

/* The links of the game follow: only one of the two can hold the executor. */
void vs3d_out_release(void) { leave(); }

static int new_colours(void)
{
  DAC_entry col[256];
  int i = changed_vga_colors(col), down = vga.dac.bits > 6 ? vga.dac.bits - 6 : 0;

  if (!i) return 0;
  while (i--) {
    colours[col[i].index][0] = col[i].r >> down;
    colours[col[i].index][1] = col[i].g >> down;
    colours[col[i].index][2] = col[i].b >> down;
  }
  potok_picture_colours(state, (const unsigned char (*)[3])colours);
  return 1;
}

static int commit(double t)
{
  int i;

  if (potok_picture_commit(state, line, NULL)) {
    error("vs3d: picture refused, back to SDL\n");
    leave();
    off = 1;
    return -1;
  }
  last = t;
  pictures++;
  t = done = now();
  spent += t - last;
  if (t - since >= 5) {
    unsigned most = 0;

    for (i = 0; i < LINES; i++) most = count[i] > most ? count[i] : most;
    if (logfile) {
      fprintf(logfile, "OUT %dx%d planes %d: %.1f sent/s, %.1f different/s, %.2f ms each%s\n", width, height,
              vga.mem.planes, pictures / (t - since), most / (t - since), spent * 1e3 / pictures, direct ? ", direct" : "");
      fflush(logfile);
      shot();
    }
    since = now();
    spent = 0;
    pictures = 0;
    memset(count, 0, sizeof(count));
  }
  return 0;	/* 1 would make DOSEMU wait for X_updatefreq ticks more */
}

int vs3d_out_picture(const unsigned char *picture, int w, int h)
{
  if (!state || w != width || h != height || vga.width != width || vga.height != height || vga.mode_class != GRAPH ||
      vga.mode_type != P8 || vga.mem.planes == 4 || vga.config.video_off || vga.display_start || vga.scan_len != width)
    return 0;
  direct = picture;
  new_colours();
  return !commit(now());
}

int vs3d_out_update(vga_emu_update_type *veut)
{
  static unsigned display_start, scan_len;
  int changed;
  double t;

  if (vs3d_phd_update(vga.mode_class == GRAPH && vga.mode_type == P8)) return 0;
  if (vga.mode_class != GRAPH || vga.mode_type != P8 || off) {
    leave();
    return -1;
  }
  if (!state || vga.width != width || vga.height != height) {
    leave();
    if (!enter()) {
      leave();
      return -1;
    }
  }
  if (vga.config.video_off) return 0;
  t = now();
  if (t > last && t - last < 0.014) return 0;	/* the monitor shows no more */
  if (direct) {
    if (t > last && t - last < 0.3 && !new_colours()) return 0;
    /* The game goes on in another way: from here on, the VGA memory counts again. */
    memcpy(vga.mem.base, direct, width * height);
    direct = NULL;
    dirty_all_video_pages();
  }
  /* The game gets at least as much time as its pictures. Without this, a picture that waits for the
   * card is followed by the next one at once, and the game can stand still. */
  if (t > done && t - done < done - last) return 0;

  veut->base = vga.mem.base;
  veut->display_start = vga.display_start;
  veut->display_end = vga.display_start + vga.scan_len * vga.height;
  veut->max_len = veut->max_max_len = 0;
  veut->update_gran = 0;
  changed = display_start != vga.display_start || scan_len != vga.scan_len;
  display_start = vga.display_start;
  scan_len = vga.scan_len;
  while (vga_emu_update(veut) > 0) changed = 1;

  if (new_colours()) changed = 1;
  return changed ? commit(t) : 0;
}
