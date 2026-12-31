/* SPDX-License-Identifier: GPL-2.0-or-later
 * Makes the pictures of a DOS/4GW game that runs in DOSEMU transitions of Potok: the demo of Tomb Raider
 * (PC Zone, 1996). The game runs as it is up to the point where it has a sorted list of polygons
 * on the screen. There, four places of its code in memory are changed:
 *
 *	sort the list; go to "draw"	->	sort the list; out PORT_LIST; go to "draw"
 *	call "copy to VGA"		->	out PORT_COPY; jump over it or not; call "copy to VGA"
 *	save the screen			->	out PORT_KEEP; save the screen
 *	draw the saved screen, darker	->	out PORT_BACK; draw the saved screen, darker
 *
 * DOSEMU sees the port writes. At the first one this file gives the list to Potok and sets
 * its length to 0, so the CPU has nothing to fill. The game saves the screen for the background of the
 * inventory; its own buffer is empty then, so Potok keeps its last state instead. The file of the game stays unchanged, and only
 * code that is known byte for byte is touched. Any problem gives the work back to the game.
 *
 * POTOK=virge (default) or cpu: what runs the transitions.
 * VS3D_PHD=0 switches this off, VS3D_PHD=count leaves the drawing to the game and only counts. VS3D_PHD_LOG=FILE adds a line of numbers every 5 seconds.
 * VS3D_PHD_FREE=1 is for measurements: the game normally draws at most 30 pictures per second and
 * waits in between; with this it does not wait, and its clock runs wrongly.
 * VS3D_PHD_SHOT=N: every N pictures the game draws too, and both pictures are kept in the
 * directory VS3D_PHD_DIR: phd-NNNN-potok.ppm and phd-NNNN-cpu.ppm. N below 0: the
 * game does not draw then. With VS3D_PHD=count only the pictures of the game are kept. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>
#include "emu.h"
#include "iodev.h"
#include "vgaemu.h"
#include "phd.h"
#include "vs3d_fill.h"
#include "vs3d_out.h"
#include "vs3d_phd.h"

enum { PORT_LIST = 0xea, PORT_COPY = 0xeb, PORT_KEEP = 0xec, PORT_BACK = 0xed };

/* Addresses in the program file. Code and data are moved by one distance each when it is loaded. */
enum {
  CODE_DRAW = 0x10084, CODE_COPY = 0x1004f, CODE_WAIT = 0x1002e, CODE_PRINT = 0x3ecdc,
  CODE_KEEP = 0x1a1e8, CODE_BACK = 0x1a245, DATA_SHADE = 0x71a30,
  DATA_PAGES = 0x98214, DATA_ITEMS = 0x98294, DATA_COUNT = 0xdd31c, DATA_SPRITES = 0x80694,
  DATA_LIGHT = 0xda9d4, DATA_PALETTE = 0x78bc0, DATA_SHOWN = 0x75da6, DATA_VIEW = 0xdd308,
  DATA_SCREEN = 0xdd5a4
};
static const unsigned char draw_was[12] = { 0xe8, 0x47, 0xeb, 0x02, 0, 0xe9, 0x4e, 0xec, 0x02, 0, 0x8b, 0xc0 };
static const unsigned char draw_new[12] = { 0xe8, 0x47, 0xeb, 0x02, 0, 0xe6, PORT_LIST, 0xe9, 0x4c, 0xec, 0x02, 0 };
static const unsigned char copy_was[13] = { 0xe8, 0x15, 0x66, 0x03, 0, 0x89, 0xd0, 0x5a, 0x5b, 0xc3, 0x8d, 0x40, 0 };
static const unsigned char copy_new[13] = { 0xe6, PORT_COPY, 0xeb, 0, 0xe8, 0x11, 0x66, 0x03, 0, 0x92, 0x5a, 0x5b, 0xc3 };

/* Both in the length of the old code: a test that the instruction before it had already made, and a
 * jump over a jump, make room for the port write. */
static const unsigned char keep_was[16] = { 0x85, 0xc9, 0x7e, 0x0c, 0x43, 0x8a, 0x08, 0x40, 0x4a, 0x88, 0x4b, 0xff, 0x85, 0xd2, 0x7f, 0xf4 };
static const unsigned char keep_new[16] = { 0x85, 0xc9, 0x7e, 0x0c, 0xe6, PORT_KEEP, 0x43, 0x8a, 0x08, 0x40, 0x4a, 0x88, 0x4b, 0xff, 0x7f, 0xf6 };
static const unsigned char back_was[7] = { 0x83, 0xfa, 0x10, 0x75, 0x02, 0xeb, 0x1a };
static const unsigned char back_new[7] = { 0xe6, PORT_BACK, 0x83, 0xfa, 0x10, 0x74, 0x1a };

static char *code, *data;	/* add an address of the file */
static int saved, drawn, kept = -1;	/* the game has saved the screen; drew it; what Potok keeps */
static int ports, off = -1, shot, shot_every;
static struct potok *potok;
static const struct potok_executor *how;
static struct phd *phd;
static double last_list, last_search, since, spent, setup_time;
static int count_only;
static unsigned counted, counted_items;
static FILE *logfile;
static unsigned number;

static double now(void)
{
  struct timeval t;

  gettimeofday(&t, NULL);
  return t.tv_sec + t.tv_usec / 1e6;
}

static int is_game(char *c)
{
  return !memcmp(c + CODE_COPY, copy_was, sizeof(copy_was)) &&
         !memcmp(c + CODE_PRINT, "\x53\x51\x52\x8b\x15", 5) && c[CODE_PRINT + 9] == (char)0xbb;
}

/* The program is somewhere in the protected mode memory of DOS/4GW. A look through all of it takes
 * a Pentium half a second, so in another game it happens once: `again` or new memory repeats it. */
static int search(int again)
{
  static unsigned looked;	/* at which memory */
  unsigned memory = 0;
  FILE *f = fopen("/proc/self/maps", "r");
  unsigned long from, to, p;
  char line[300], prot[5], *found = NULL;
  unsigned first;

  memcpy(&first, draw_was, 4);
  while (f && fgets(line, sizeof(line), f))
    if (sscanf(line, "%lx-%lx %4s", &from, &to, prot) == 3 && from >= 0x100000 && to - from >= 0x50000)
      memory = (memory << 5 | memory >> 27) ^ from ^ to << 1;
  if (!again && memory == looked) {
    if (f) fclose(f);
    return 0;
  }
  looked = memory;
  if (f) rewind(f);
  while (f && !found && fgets(line, sizeof(line), f)) {
    if (sscanf(line, "%lx-%lx %4s", &from, &to, prot) != 3 || prot[0] != 'r' || prot[1] != 'w' ||
        from < 0x100000 || to - from < 0x50000 || strstr(line, ".so") || strstr(line, "/dev/fb") || strstr(line, "/dev/mem"))
      continue;
    for (p = from; p + 0x40000 < to; p += 4)
      if (*(unsigned *)p == VS3D_FILL_FIRST && p >= from + 0x10000)
        vs3d_fill_look((char *)p, (char *)from, (char *)to);
      else if (*(unsigned *)p == first && !memcmp((char *)p, draw_was, sizeof(draw_was)) && p >= from + CODE_DRAW - CODE_COPY &&
          p - CODE_DRAW + CODE_PRINT + 64 < to && is_game((char *)p - CODE_DRAW)) {
        found = (char *)p - CODE_DRAW;
        break;
      }
  }
  if (f) fclose(f);
  if (!found) return 0;
  code = found;
  data = (char *)(*(unsigned *)(code + CODE_PRINT + 5) - DATA_COUNT);
  if (data + DATA_ITEMS != (char *)*(unsigned *)(code + CODE_PRINT + 10)) return 0;
  return 1;
}

static void give_up(const char *why)
{
  error("vs3d: %s; the game draws by itself\n", why);
  if (logfile) {
    fprintf(logfile, "PHD %s (%s); the game draws by itself\n", why, strerror(errno));
    fflush(logfile);
  }
  memcpy(code + CODE_DRAW, draw_was, sizeof(draw_was));
  code[CODE_COPY + 3] = 0;
  if (potok) potok_close(potok);
  potok = NULL;
  kept = -1;
  off = 1;
}

static void report(double t)
{
  struct potok_stats c;
  struct phd_stats n;

  if (t - since < 5) return;
  potok_stats(potok, &c);
  phd_stats(phd, &n);
  if (logfile && n.frames) {
    fprintf(logfile, "POTOK on %s: %.1f pictures/s, %.2f ms each (%.2f setup, %.2f upload, %.2f submit, %.2f wait): %u polygons, %u triangles, %.2f screens, %u tiles, %u uploads, "
            "%u unknown, %u with picture, %u%% too bright, %u recalled, %u of %u late\n", how->name, n.frames / (t - since),
            spent * 1e3 / n.frames, setup_time * 1e3 / n.frames, c.load_ns / 1e6 / n.frames,
            c.give_ns / 1e6 / n.frames, c.wait_ns / 1e6 / n.frames, n.polygons / n.frames, n.triangles / n.frames, c.area / n.frames / 76800,
            n.tiles, c.loads, n.unknown, n.pictures, n.corners ? 100 * n.bright / n.corners : 0, n.recalled, c.late, c.shown);
    fflush(logfile);
  }
  since = t;
  spent = setup_time = 0;
}

static void ppm(const char *who, const unsigned char *pixels, int width, int height, const unsigned char *pal)
{
  const char *dir = getenv("VS3D_PHD_DIR");
  char name[300];
  FILE *f;
  int i;

  snprintf(name, sizeof(name), "%s/phd-%04u-%s.ppm", dir ? dir : ".", number, who);
  f = fopen(name, "wb");
  if (!f) return;
  fprintf(f, "P6 %d %d 255\n", width, height);
  for (i = 0; i < width * height; i++) {
    unsigned v = pal ? 0 : ((const unsigned short *)pixels)[i];
    const unsigned char *c = pal ? pal + 3 * pixels[i] : NULL;

    fputc(c ? (c[0] & 63) << 2 : (v >> 10 & 31) << 3, f);
    fputc(c ? (c[1] & 63) << 2 : (v >> 5 & 31) << 3, f);
    fputc(c ? (c[2] & 63) << 2 : (v & 31) << 3, f);
  }
  fclose(f);
}

static int transition(struct phd_scene *s, double *t1)
{
  s->below = drawn ? kept : -1;
  return potok_begin(potok) || phd_draw(phd, potok, s) || (*t1 = now(), potok_commit(potok));
}

static void list(void)
{
  static unsigned short image[POTOK_WIDTH * POTOK_HEIGHT];
  const unsigned char *screen = *(unsigned char **)(data + DATA_SCREEN);
  struct phd_scene s;
  double t = now();
  double t1;
  int at;

  if (count_only) {
    counted++;
    shot = shot_every && ++number % abs(shot_every) == 0;
    counted_items += *(int *)(data + DATA_COUNT);
    if (t - since >= 5) {
      if (logfile) {
        fprintf(logfile, "CPU %.1f pictures/s: %u polygons\n", counted / (t - since), counted_items / counted);
        fflush(logfile);
      }
      since = t;
      counted = counted_items = 0;
    }
    return;
  }
  memset(&s, 0, sizeof(s));
  s.item = (void *)(data + DATA_ITEMS);
  s.items = *(int *)(data + DATA_COUNT);
  s.page = (void *)(data + DATA_PAGES);
  s.sprite = (void *)(data + DATA_SPRITES);
  s.light = (void *)(data + DATA_LIGHT);
  s.palette = (void *)(data + DATA_PALETTE);
  s.shown = (void *)(data + DATA_SHOWN);
  s.width = *(unsigned short *)screen;
  s.height = *(unsigned short *)(screen + 2);
  s.picture = *(unsigned char **)(screen + 10);
  at = *(char **)(data + DATA_VIEW) - (char *)s.picture;
  if (!s.width || at < 0 || at >= s.width * s.height) {
    give_up("unknown screen");
    return;
  }
  s.left = at % s.width;
  s.top = at / s.width;

  if (!potok) {
    struct potok_options o = { 0 };

    vs3d_out_release();
    o.forms = 48;
    o.screen = "/dev/fb0";
    potok = potok_open(how, &o);
    if (!potok) {
      give_up("Potok does not start");
      return;
    }
    if (phd) phd_close(phd);
    phd = phd_open();
    since = t;
  }
  /* Kept from the saving on as long as the game draws it in every picture. */
  if (kept >= 0 && (saved || !drawn)) {
    potok_forget(potok, kept);
    kept = -1;
  }
  if (saved) kept = potok_keep(potok);
  s.shade = *(int *)(data + DATA_SHADE) >> 16;
  if (phd && kept >= 0 && transition(&s, &t1)) {	/* there may be too little room for both */
    potok_forget(potok, kept);
    kept = -1;
  } else if (phd && kept >= 0) {
    goto done;
  }
  if (!phd || transition(&s, &t1)) {
    give_up("this transition is not possible");
    return;
  }
done:
  saved = drawn = 0;
  setup_time += t1 - t;
  shot = shot_every && ++number % abs(shot_every) == 0;
  if (shot && !potok_observe(potok, image)) ppm("potok", (unsigned char *)image, POTOK_WIDTH, POTOK_HEIGHT, NULL);
  if (shot_every < 0) shot = 0;
  if (!shot) *(int *)(data + DATA_COUNT) = 0;
  code[CODE_COPY + 3] = 5;	/* nothing to copy to the VGA memory */
  last_list = now();
  spent += last_list - t;
  report(last_list);
}

static void out(ioport_t port, Bit8u value)
{
  /* The program that wrote there may be another one by now. */
  if (!code || off) return;
  if (port == PORT_LIST) {
    static const unsigned short control = 0x27f;	/* rounding of the game may differ; 53 bits */

    __asm__ __volatile__ ("fninit; fldcw %0" : : "m" (control));
    list();
  } else if (port == PORT_KEEP) {
    saved = 1;
  } else if (port == PORT_BACK) {
    drawn = 1;
  } else if (shot) {
    const unsigned char *screen = *(unsigned char **)(data + DATA_SCREEN);

    ppm("cpu", *(unsigned char **)(screen + 10), *(unsigned short *)screen, *(unsigned short *)(screen + 2),
        (unsigned char *)data + DATA_SHOWN);
  }
}

static Bit8u in(ioport_t port) { return 0xff; }

static void hook(void)
{
  emu_iodev_t io;

  if (!ports) {
    memset(&io, 0, sizeof(io));
    io.read_portb = in;
    io.write_portb = out;
    io.handler_name = "vs3d polygon list";
    io.start_addr = PORT_LIST;
    io.end_addr = PORT_BACK;
    io.irq = EMU_NO_IRQ;
    io.fd = -1;
    ports = port_register_handler(io, 0) ? -1 : 1;
  }
  if (ports < 0) {
    error("vs3d: ports %#x to %#x are in use\n", PORT_LIST, PORT_BACK);
    off = 1;
    return;
  }
  memcpy(code + CODE_COPY, copy_new, sizeof(copy_new));
  memcpy(code + CODE_DRAW, draw_new, sizeof(draw_new));
  if (!memcmp(code + CODE_KEEP, keep_was, sizeof(keep_was)) && !memcmp(code + CODE_BACK, back_was, sizeof(back_was))) {
    memcpy(code + CODE_KEEP, keep_new, sizeof(keep_new));
    memcpy(code + CODE_BACK, back_new, sizeof(back_new));
  }
  if (getenv("VS3D_PHD_FREE") && !memcmp(code + CODE_WAIT, "\x83\xf8\x02", 3)) code[CODE_WAIT + 2] = 0;
  if (logfile) {
    fprintf(logfile, "PHD game found, code %p, data %p\n", code + CODE_PRINT, data + DATA_COUNT);
    fflush(logfile);
  }
}

int vs3d_phd_update(int graphics)
{
  static int entered;	/* graphics since the last search */
  const char *s;
  double t;

  if (off < 0) {
    s = getenv("VS3D_PHD");
    off = s && *s == '0';
    count_only = s && *s == 'c';
    how = potok_find(getenv("POTOK"));
    if (!how) {
      error("vs3d: POTOK must be virge or cpu\n");
      off = 1;
    }
    s = getenv("VS3D_PHD_LOG");
    if (s) logfile = fopen(s, "a");
    s = getenv("VS3D_PHD_SHOT");
    if (s) shot_every = atoi(s);
  }
  if (off) return 0;
  t = now();
  if (!code && graphics && t - last_search > 1) {
    last_search = t;
    if (search(!entered)) hook();
    else code = NULL;
    entered = 1;
  }
  if (!graphics) entered = 0;
  if (!potok) return 0;
  if (graphics && t - last_list < 0.5) return 1;
  /* The game shows something else: a loading picture, or its end. */
  potok_close(potok);
  potok = NULL;
  kept = -1;
  if (!graphics) code = NULL;	/* the next program may be another one */
  return 0;
}
