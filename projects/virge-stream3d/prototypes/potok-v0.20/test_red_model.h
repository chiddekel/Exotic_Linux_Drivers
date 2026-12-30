#ifndef POTOK_TEST_RED_MODEL_H
#define POTOK_TEST_RED_MODEL_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <string.h>
#include "redundant_hw.h"
#define RB 0x180000u
struct red_model {
 RopWord vram[RED_SCRATCH/4],regs[0x10000/4];
 unsigned writes,blits,batch,reads,uploads,read0,write0,skip,fault,allow_gaps,drop_upload;
};
static struct red_model m;
static RopWord read_reg(void *ctx,unsigned reg)
{
 struct red_model *p=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){
  p->batch=0;
  if(p->blits&&p->fault==1)return 0;
  if(p->blits&&p->fault==2)return ~0u;
  return 0x3000u;
 }
 return p->regs[reg/4];
}
static RopWord read_vram(void *ctx,unsigned off)
{
 struct red_model *p=ctx;assert(off>=RB&&off<RB+RED_SCRATCH&&!(off&3));
 p->reads++;return p->vram[(off-RB)/4];
}
static void write_vram(void *ctx,unsigned off,RopWord val)
{
 struct red_model *p=ctx;assert(off>=RB&&off<RB+RED_SCRATCH&&!(off&3));
 p->uploads++;if(p->drop_upload==p->uploads)return;p->vram[(off-RB)/4]=val;
}
static void write_reg(void *ctx,unsigned off,RopWord val)
{
 struct red_model *p=ctx;unsigned src,dst,i,bit,k,c;RopWord a,d,w,pat;
 p->regs[off/4]=val;p->writes++;assert(++p->batch<=16);
 if(off!=R_DXY)return;
 src=p->regs[R_SRC/4];dst=p->regs[R_DST/4];
 assert(val==0&&p->regs[R_SXY/4]==0&&src!=dst);
 assert(src>=RB+RED_OFF_A&&src<=RB+RED_OFF_C&&!(src%ROP_PAGE));
 assert(dst==RB+RED_OFF_C||dst==RB+RED_OFF_X);
 assert(p->regs[R_SIZE/4]==((63u<<16)|32u)&&p->regs[R_STRIDE/4]==((128u<<16)|128u));
 assert((p->regs[R_CMD/4]&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 if(!p->blits){p->read0=p->reads;p->write0=p->uploads;}
 else if(!p->allow_gaps)assert(p->read0==p->reads&&p->write0==p->uploads);
 p->blits++;if(p->skip==p->blits)return;
 c=(p->regs[R_CMD/4]>>17)&255;pat=p->regs[R_FG/4];
 for(i=0;i<ROP_PAGE;i+=4){
  a=p->vram[(src-RB+i)/4];d=p->vram[(dst-RB+i)/4];w=0;
  for(bit=0;bit<32;bit++){
   k=(((pat>>bit)&1)<<2)|(((a>>bit)&1)<<1)|((d>>bit)&1);
   w|=((c>>k)&1u)<<bit;
  }
  p->vram[(dst-RB+i)/4]=w;
 }
 if(p->blits==1&&p->fault==3)p->vram[0]^=1;
 if(p->blits==1&&p->fault==4)p->vram[RED_OFF_D/4]^=1;
}
static int idle(void *ctx){(void)ctx;return 0;}
static void reset(void)
{
 unsigned i;memset(&m,0,sizeof(m));
 for(i=0;i<RED_SCRATCH/4;i++)m.vram[i]=i*79u+333u;
}
static struct rop_io io={&m,read_reg,write_reg,read_vram,write_vram,idle};
static struct fifo_link link={&io,0};
static RopWord backup[RED_SCRATCH/4],orig[RED_SCRATCH/4];
#endif
