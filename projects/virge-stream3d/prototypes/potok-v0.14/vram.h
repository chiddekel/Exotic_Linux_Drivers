#ifndef POTOK_VRAM_H
#define POTOK_VRAM_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "stream.h"
#define VRAM_PAGE 4096u
#define VRAM_BYTES (2u*1024u*1024u)
#define VRAM_FRAME_BYTES (WIDTH*HEIGHT*2u)
#define VRAM_FRAME_PAD ((VRAM_FRAME_BYTES+VRAM_PAGE-1)&~(VRAM_PAGE-1))
/* Example layout only; ownership must be established separately. */
#define VRAM_FRONT 0u
#define VRAM_BACK VRAM_FRAME_PAD
#define VRAM_TEX_START (2u*VRAM_FRAME_PAD)
#define VRAM_TEX_END (VRAM_BYTES-ROP_SCRATCH)
#define VRAM_TEX_PAGES ((VRAM_TEX_END-VRAM_TEX_START)/VRAM_PAGE)
#define VRAM_TEX_MAX 64u
struct vram_texture { unsigned first,pages,width,height,generation,live; };
struct vram_pool {
 unsigned char used[VRAM_TEX_PAGES];
 struct vram_texture slot[VRAM_TEX_MAX];
};
struct vram_handle { unsigned slot,generation; };
static int vram_lookup(const struct vram_pool *p,struct vram_handle h,unsigned *offset,unsigned *bytes)
{
 const struct vram_texture *t;
 if(h.slot>=VRAM_TEX_MAX)return -1;
 t=&p->slot[h.slot];if(!t->live||t->generation!=h.generation)return -1;
 *offset=VRAM_TEX_START+t->first*VRAM_PAGE;
 *bytes=t->width*t->height*2;return 0;
}
/* Allocator metadata in RAM; no MMIO or texture sampling yet.
 * Explicit release only after a fence when integrated with texturing. */
static int vram_alloc(struct vram_pool *p,unsigned width,unsigned height,struct vram_handle *h)
{
 unsigned pages,slot,i,j;
 struct vram_texture *t;
 if(!width||!height||width>256||height>256||(width&(width-1))||(height&(height-1)))return -1;
 pages=(width*height*2+VRAM_PAGE-1)/VRAM_PAGE;
 for(slot=0;slot<VRAM_TEX_MAX;slot++)if(!p->slot[slot].live&&p->slot[slot].generation!=~0u)break;
 if(slot==VRAM_TEX_MAX)return -1;
 for(i=0;i+pages<=VRAM_TEX_PAGES;i++){
  for(j=0;j<pages&&!p->used[i+j];j++);
  if(j==pages)break;
  i+=j;
 }
 if(i+pages>VRAM_TEX_PAGES)return -1;
 for(j=0;j<pages;j++)p->used[i+j]=1;
 t=&p->slot[slot];t->first=i;t->pages=pages;t->width=width;t->height=height;
 t->live=1;t->generation++;
 *h=(struct vram_handle){slot,t->generation};return 0;
}
static int vram_release(struct vram_pool *p,struct vram_handle h)
{
 unsigned i,off,bytes;struct vram_texture *t;
 if(vram_lookup(p,h,&off,&bytes))return -1;
 t=&p->slot[h.slot];for(i=0;i<t->pages;i++)p->used[t->first+i]=0;
 t->live=0;return 0;
}
/* Safe diagnostic: ONLY map this explicitly confirmed free span, with
 * 4 KiB guard before/after, including unused tail of framebuffer page. */
#define STREAM_SCRATCH (2u*VRAM_PAGE+VRAM_FRAME_PAD)
#define STREAM_TARGET VRAM_PAGE
static int stream_valid_base(unsigned base)
{ return base>=VRAM_PAGE&&!(base&(VRAM_PAGE-1))&&base<=VRAM_BYTES-STREAM_SCRATCH; }
#endif
