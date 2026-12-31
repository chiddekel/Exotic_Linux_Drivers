/* SPDX-License-Identifier: GPL-2.0-or-later
 * Whiplash (Gremlin, 1995; also known as Fatal Racing) fills its polygons itself, and that is more than
 * half of its time. It has one function for textures and one for textures with holes; both are only
 * replaced if the places checked here are as expected. The game calls the links of Potok that the processor
 * carries out (potok/spans.c) instead, with the same corners, so the picture stays a picture of
 * the game and everything else that it draws fits. The file of the game stays unchanged.
 *
 * It draws in a buffer of its own and copies the finished picture to the VGA memory. The copy tells DOSEMU
 * by a write to PORT_READY where the picture is, so each picture becomes a state exactly once
 * and without the detour, unless vs3d_out.c wants it to be copied as before.
 *
 * The new code runs as a part of the game, with its segments: they start at 0 and have no limit.
 * VS3D_FILL=0 switches this off. */
#include <stdlib.h>
#include <string.h>
#include "emu.h"
#include "dpmi.h"
#include "iodev.h"
#include "vgaemu.h"
#include "spans.h"
#include "vs3d_fill.h"
#include "vs3d_out.h"

enum { PORT_READY = 0xee };

static const int *width, *height, *u, *v;	/* variables of the game */
static unsigned char *const *picture;

/* Watcom C gives the arguments in registers: corners, their number, texture (its address, or
 * its selector). It expects all others to be unchanged. */
static void __attribute__((regparm(3), used)) fill(const int (*at)[2], int n, unsigned form, int holes)
{
  struct spans_state s;

  s.to = *picture;
  s.width = *width;
  s.height = *height;
  spans_polygon(&s, at, (short)n, u, v, holes ? (unsigned char *)form : (unsigned char *)Segments[(form & 0xffff) >> 3].base_addr, holes);
}

#define ENTRY(name, holes) \
void name(void); \
__asm__(".text\n\t.p2align 4\n\t.hidden " #name "\n\t.globl " #name "\n" #name ":\n\t" \
	"pushal\n\tcld\n\t" \
	"pushl $" #holes "\n\t" \
	"movl %ebx, %ecx\n\t"			/* regparm: eax, edx, ecx */ \
	"call fill\n\t" \
	"addl $4, %esp\n\tpopal\n\tret\n")
ENTRY(vs3d_fill_all, 0);
ENTRY(vs3d_fill_holes, 1);

static const unsigned char *ready;
static volatile int shown;

/* In the game: the whole picture `from` is finished, `to` is where the VGA shows it. */
static void __attribute__((regparm(3), used)) finished(const unsigned *from, unsigned *to, unsigned size)
{
  shown = 0;
  if ((unsigned)to == 0xa0000 && size == *width * *height) {
    ready = (const unsigned char *)from;
    __asm__ __volatile__ ("outb %%al, %0" : : "N" (PORT_READY) : "memory");
  }
  if (!shown)
    __asm__ __volatile__ ("rep; movsl" : "+S" (from), "+D" (to), "+c" (size) : : "memory");
}

void vs3d_fill_finished(void);
__asm__(".text\n\t.p2align 4\n\t.hidden vs3d_fill_finished\n\t.globl vs3d_fill_finished\nvs3d_fill_finished:\n\t"
	"pushal\n\tcld\n\t"
	"movl %esi, %eax\n\tmovl %edi, %edx\n\t"		/* ecx: size */
	"call finished\n\t"
	"popal\n\tret\n");

static void out(ioport_t port, Bit8u value)
{
  if (ready) shown = vs3d_out_picture(ready, *width, *height);
  ready = NULL;
}

static Bit8u in(ioport_t port) { return 0xff; }

/* Is the port ours? */
static int listen(void)
{
  static int asked;
  emu_iodev_t io;

  if (asked) return asked > 0;
  memset(&io, 0, sizeof(io));
  io.read_portb = in;
  io.write_portb = out;
  io.handler_name = "vs3d picture";
  io.start_addr = io.end_addr = PORT_READY;
  io.irq = EMU_NO_IRQ;
  io.fd = -1;
  asked = port_register_handler(io, 0) ? -1 : 1;
  return asked > 0;
}

static void replace(char *at, void (*by)(void))
{
  *at = (char)0xe9;
  *(int *)(at + 1) = (char *)by - (at + 5);
}

static int flat(const void *code)
{
  int i;

  for (i = 0; i < MAX_SELECTORS; i++)
    if (Segments[i].used && (Segments[i].type & MODIFY_LDT_CONTENTS_CODE) && Segments[i].is_32 && !Segments[i].base_addr &&
        (Segments[i].is_big ? Segments[i].limit >= (unsigned)code >> 12 : Segments[i].limit > (unsigned)code))
      return 1;
  return 0;
}

static int is(const char *at, int where, const char *code, int size) { return !memcmp(at + where, code, size); }
#define IS(where, code) is(at, where, code, sizeof(code) - 1)

void vs3d_fill_look(char *at, const char *from, const char *to)
{
  static const char loop[] = "\x8a\x62\x06\x8a\x42\x02\x8a\x04\x06\x84\xc0\x74\x02\x88\x07\x47\x01\x1a\x01\x4a\x04\x4d\x75\xe8";
  const char *s = getenv("VS3D_FILL");
  static const char copy[] = "\x57\x89\xc8\xc1\xe9\x02\xf2\xa5\x8a\xc8\x80\xe1\x03\xf2\xa4\x5f";
  char *all = at - 0x2970, *show = at - 0x5c63c;	/* the other function; the copy of the picture */

  if (to - at < 0x1470 || !IS(4, "\x89\xe5\x83\xec\x68\x89\x45\xc8\x89\x55\xf4\x89") ||
      !IS(0x7b, "\x3b\x15") || !IS(0x87, "\x3b\x0d") || !IS(0xe5, "\x8b\x0c\x95") || !IS(0xf2, "\x8b\x14\x95") ||
      !IS(0x856, "\xa1") || !IS(0x8a1, loop) || !IS(0xbc6, loop) || !IS(0xee7, loop) || !IS(0x1211, loop))
    return;
  if ((s && *s == '0') || memcmp(all, "\x51\x56\x57\x55\x89\xe5\x83\xec\x5c\x89\x45\xb8\x89\x55\xe8\x89\x5d\xfc", 18) ||
      memcmp(all + 0x9c3, at + 0x7d, 4) ||			/* both use the same variables */
      memcmp(all + 0xa4f, at + 0x857, 4) || memcmp(all + 0x2a2, at + 0xe8, 4) || memcmp(all + 0x2a9, at + 0xf5, 4))
    return;
  if (!flat((void *)vs3d_fill_all)) {
    error("vs3d: the segments of the game do not reach the polygon functions of Potok\n");
    return;
  }
  width = *(int **)(at + 0x7d);
  height = *(int **)(at + 0x89);
  u = *(int **)(at + 0xe8);
  v = *(int **)(at + 0xf5);
  picture = *(unsigned char ***)(at + 0x857);
  replace(at, vs3d_fill_holes);
  replace(all, vs3d_fill_all);
  if (show > from && !memcmp(show, copy, sizeof(copy) - 1) && listen()) {
    show[5] = (char)0xeb;	/* over the rest of the old copy */
    show[6] = sizeof(copy) - 1 - 7;
    *show = (char)0xe8;
    *(int *)(show + 1) = (char *)vs3d_fill_finished - (show + 5);
  }
  error("vs3d: Potok fills the polygons of the game at %p\n", at);
}
