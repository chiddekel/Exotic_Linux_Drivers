#ifndef POTOK_STREAM_MODEL_H
#define POTOK_STREAM_MODEL_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Host-only ordered register model; not cycle-accurate or actual ViRGE. */
#include <assert.h>
#include "stream_hw.h"
#define MODEL_BASE 0x180000u
struct stream_model {
 RopWord regs[0x10000/4],vram[STREAM_SCRATCH/4];
 unsigned draws,mode;
};
static RopWord sm_read(void *ctx,unsigned reg)
{
 struct stream_model *m=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS)return 0x3000u;
 return m->regs[reg/4];
}
static RopWord sm_vread(void *ctx,unsigned addr)
{
 struct stream_model *m=ctx;
 assert(addr>=MODEL_BASE&&addr<MODEL_BASE+STREAM_SCRATCH&&!(addr&3));
 return m->vram[(addr-MODEL_BASE)/4];
}
static void sm_vwrite(void *ctx,unsigned addr,RopWord val)
{
 struct stream_model *m=ctx;
 assert(addr>=MODEL_BASE&&addr<MODEL_BASE+STREAM_SCRATCH&&!(addr&3));
 m->vram[(addr-MODEL_BASE)/4]=val;
}
static void sm_pixel(struct stream_model *m,int x,int y,RopWord c)
{
 unsigned a,shift;RopWord w;
 if(x<0||x>=WIDTH||y<0||y>=HEIGHT)return;
 a=m->regs[T_DST/4]+y*(m->regs[T_STRIDE/4]>>16)+x*2;
 shift=(a&2)*8;a&=~3u;
 w=sm_vread(m,a);sm_vwrite(m,a,(w&~(0xffffu<<shift))|(c<<shift));
}
static void sm_write(void *ctx,unsigned reg,RopWord val)
{
 struct stream_model *m=ctx;
 int major,minor,dm,ds,y,n1,n2,n,x,left,right;
 RopWord c;
 m->regs[reg/4]=val;
 if(reg!=T_COUNTS)return;
 assert(m->regs[T_CMD/4]==TRI_CMD&&m->regs[T_CLIPX/4]==WIDTH-1&&m->regs[T_CLIPY/4]==HEIGHT-1);
 assert(m->regs[T_DST/4]==MODEL_BASE+STREAM_TARGET&&m->regs[T_STRIDE/4]==((WIDTH*2u)<<16));
 m->draws++;
 if(m->mode==1)return;
 major=(int)m->regs[T_X02/4];minor=(int)m->regs[T_X01/4];
 dm=(int)m->regs[T_DX02/4];ds=(int)m->regs[T_DX01/4];
 y=m->regs[T_Y/4];n1=(val>>16)&2047;n2=val&2047;
 c=((m->regs[T_AR/4]>>10)&31)<<10;
 c|=((m->regs[T_GB/4]>>26)&31)<<5;c|=(m->regs[T_GB/4]>>10)&31;
 for(n=0;n<n1+n2;n++,y--){
  if(n==n1){minor=(int)m->regs[T_X12/4];ds=(int)m->regs[T_DX12/4];}
  left=(val>>31?major:minor)/TRI_FIXED;right=(val>>31?minor:major)/TRI_FIXED;
  for(x=left;x<right;x++)sm_pixel(m,x,y,c);
  major+=dm;minor+=ds;
 }
 if(m->mode==2&&m->draws==1)m->vram[0]^=1;
}
static int sm_idle(void *ctx){(void)ctx;return 0;}
static int sm_render(struct stream_model *m,const Scene *s,struct stream_work *w,Word sky,
                     RopWord *backup,Word *image,unsigned keep,struct stream_report *r)
{
 struct rop_io io={m,sm_read,sm_write,sm_vread,sm_vwrite,sm_idle};
 struct fifo_link fl={&io,0};
 return stream_hw_render(&fl,MODEL_BASE,s,w,sky,backup,image,keep,r);
}
#endif
