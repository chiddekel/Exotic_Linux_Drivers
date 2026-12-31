#ifndef POTOK_TEST_DUAL_MODEL_H
#define POTOK_TEST_DUAL_MODEL_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <string.h>
#include "dual_hw.h"
#define BASE 0x180000u
struct model { RopWord regs[0x10000/4],vram[DUAL_SCRATCH/4];
 unsigned writes,blits,batch,mode,cpu_reads,cpu_writes,read_at_first,write_at_first; };
static struct model m;
static RopWord rd(void *ctx,unsigned reg)
{
 struct model *q=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){q->batch=0;if(q->mode==3&&q->blits)return 0;if(q->mode==6&&q->blits)return ~0u;return 0x3000u;}
 return q->regs[reg/4];
}
static RopWord vr(void *ctx,unsigned off)
{ struct model *q=ctx;assert(off>=BASE&&off<BASE+DUAL_SCRATCH&&!(off&3));q->cpu_reads++;return q->vram[(off-BASE)/4]; }
static void vw(void *ctx,unsigned off,RopWord val)
{ struct model *q=ctx;assert(off>=BASE&&off<BASE+DUAL_SCRATCH&&!(off&3));q->cpu_writes++;q->vram[(off-BASE)/4]=val; }
static void wr(void *ctx,unsigned off,RopWord val)
{
 struct model *q=ctx;unsigned i,bit,k,src,dst,code;RopWord p,a,d,out;
 q->regs[off/4]=val;q->writes++;assert(++q->batch<=16);
 if(off!=R_DXY)return;
 src=q->regs[R_SRC/4];dst=q->regs[R_DST/4];
 assert(val==0&&q->regs[R_SXY/4]==0&&src!=dst);
 assert(src>=BASE+ROP_PAGE&&src<=BASE+DUAL_Y&&!(src%ROP_PAGE));
 assert(dst==BASE+DUAL_X||dst==BASE+DUAL_Y);
 assert(q->regs[R_SIZE/4]==((63u<<16)|32u)&&q->regs[R_STRIDE/4]==((128u<<16)|128u));
 assert((q->regs[R_CMD/4]&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 if(!q->blits){q->read_at_first=q->cpu_reads;q->write_at_first=q->cpu_writes;}
 else assert(q->cpu_reads==q->read_at_first&&q->cpu_writes==q->write_at_first);
 code=(q->regs[R_CMD/4]>>17)&255;p=q->regs[R_FG/4];q->blits++;
 if(q->mode==1&&q->blits==1)return;
 for(i=0;i<ROP_PAGE;i+=4){
  a=q->vram[(src-BASE+i)/4];d=q->vram[(dst-BASE+i)/4];out=0;
  for(bit=0;bit<32;bit++){
   k=(((p>>bit)&1)<<2)|(((a>>bit)&1)<<1)|((d>>bit)&1);
   out|=((code>>k)&1u)<<bit;
  }
  q->vram[(dst-BASE+i)/4]=out;
 }
 if(q->blits==1&&q->mode==2)q->vram[0]^=1;
 if(q->blits==1&&q->mode==4)q->vram[REL_A/4]^=1;
 if(q->blits==1&&q->mode==5)q->vram[DUAL_Y/4]^=1;
}
static int idle(void *ctx){(void)ctx;return 0;}
static void reset(unsigned mode)
{ unsigned i;memset(&m,0,sizeof(m));m.mode=mode;for(i=0;i<DUAL_SCRATCH/4;i++)m.vram[i]=i*79+333; }
#endif
