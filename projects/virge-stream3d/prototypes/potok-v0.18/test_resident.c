/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "resident.h"
#define BASE 0x180000u
struct model {
 RopWord regs[0x10000/4],vram[ROP_SCRATCH/4];
 unsigned scale,mode,triggers,writes,reads,slots,peak,texture_writes;
};
static RopWord rd(void *ctx,unsigned reg)
{
 struct model *m=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){
  if(m->mode==3&&m->triggers)return 0;
  m->slots=0;return 0x3000u;
 }
 return m->regs[reg/4];
}
static RopWord vr(void *ctx,unsigned a)
{
 struct model *m=ctx;assert(a>=BASE&&a<BASE+ROP_SCRATCH&&!(a&3));
 m->reads++;return m->vram[(a-BASE)/4];
}
static void vw(void *ctx,unsigned a,RopWord v)
{
 struct model *m=ctx;assert(a>=BASE&&a<BASE+ROP_SCRATCH&&!(a&3));
 m->writes++;if(a>=BASE+TEX_SLOT&&a<BASE+TEX_SLOT+TEX_BYTES)m->texture_writes++;
 m->vram[(a-BASE)/4]=v;
}
static void pixel(struct model *m,unsigned x,unsigned y,unsigned u,unsigned v)
{
 unsigned a,shift,w,p,tex;
 assert(x<64&&y<32);
 tex=m->regs[TX_BASE/4]+((v&15)*16+(u&15))*2;
 assert(tex>=BASE+TEX_SLOT&&tex<BASE+TEX_SLOT+TEX_BYTES);
 p=(m->vram[(tex-BASE)/4]>>((tex&2)*8))&0x7fff;
 a=m->regs[T_DST/4]+y*(m->regs[T_STRIDE/4]>>16)+x*2;
 assert(a>=BASE+TEX_TARGET&&a<BASE+TEX_TARGET+ROP_PAGE);
 shift=(a&2)*8;w=m->vram[(a-BASE)/4];
 m->vram[(a-BASE)/4]=(w&~(0xffffu<<shift))|(p<<shift);
}
static void wr(void *ctx,unsigned reg,RopWord val)
{
 struct model *m=ctx;
 int major,minor,dm,ds,y,n1,n2,n,x,left,right;
 unsigned u,v,bu,bv;
 m->regs[reg/4]=val;assert(++m->slots<=16);
 if(m->slots>m->peak)m->peak=m->slots;
 if(reg!=T_COUNTS)return;
 assert(m->regs[T_CMD/4]==TEX_CMD&&m->regs[T_STRIDE/4]==((128u<<16)|32u));
 assert(m->regs[TX_BASE/4]==BASE+TEX_SLOT&&m->regs[TX_BU/4]==0&&m->regs[TX_BV/4]==0);
 assert(val>>31);m->triggers++;
 if(m->mode==1)return;
 major=(int)m->regs[T_X02/4];minor=(int)m->regs[T_X01/4];
 dm=(int)m->regs[T_DX02/4];ds=(int)m->regs[T_DX01/4];
 y=m->regs[T_Y/4];n1=(val>>16)&2047;n2=val&2047;
 bu=m->regs[TX_US/4];bv=m->regs[TX_VS/4];
 for(n=0;n<n1+n2;n++,y--){
  if(n==n1){minor=(int)m->regs[T_X12/4];ds=(int)m->regs[T_DX12/4];}
  left=(major+TRI_FIXED-1)/TRI_FIXED;right=(minor+TRI_FIXED-1)/TRI_FIXED;
  for(x=left;x<right;x++){
   u=(bu+(unsigned)(x-left)*m->regs[TX_UX/4])/m->scale;
   v=(bv+(unsigned)(x-left)*m->regs[TX_VX/4])/m->scale;
   pixel(m,x,y,u,v);
  }
  major+=dm;minor+=ds;bu+=m->regs[TX_UY/4];bv+=m->regs[TX_VY/4];
 }
 if(m->mode==2&&m->triggers==1)m->vram[0]^=1;
 if(m->mode==4&&m->triggers==4)m->vram[TEX_SLOT/4]^=1;
}
static int idle(void *ctx){(void)ctx;return 0;}
static void reset(struct model *m,unsigned scale,unsigned mode)
{
 unsigned i;memset(m,0,sizeof(*m));m->scale=scale;m->mode=mode;
 for(i=0;i<ROP_SCRATCH/4;i++)m->vram[i]=i*123+17;
}
int main(void)
{
 static struct model m;
 static RopWord backup[ROP_SCRATCH/4],orig[ROP_SCRATCH/4],reference[ROP_PAGE/4];
 struct resident_report r;
 struct rop_io io={&m,rd,wr,vr,vw,idle};
 struct fifo_link l={&io,0};
 struct resident_texture t;
 struct resident_stats s={0};
 RopWord data[TEX_WORDS];
 unsigned i,w;
 static const unsigned scales[]={TEX_DOC_SCALE,TEX_86BOX_SCALE};
 for(i=0;i<2;i++){
  reset(&m,scales[i],0);memcpy(orig,m.vram,sizeof(orig));
  assert(!resident_experiment(&l,BASE,backup,reference,scales[i],&r));
  assert(r.restored&&r.verified&&!r.mismatches&&r.compared_dwords==1024&&r.probes>=12);
  assert(r.full.uploads==3&&r.resident.uploads==1&&r.resident.hits==2);
  assert(r.full.upload_bytes==1536&&r.resident.upload_bytes==512);
  assert(r.full.fifo.triggers==3&&r.resident.fifo.triggers==3&&m.peak<=16);
  assert(!memcmp(orig,m.vram,sizeof(orig)));
  printf("Texture profile %u: upload %u -> %u B, %u hits, %u probes, %u compared dwords, FIFO peak %u\n",
   i+1,r.full.upload_bytes,r.resident.upload_bytes,r.resident.hits,r.probes,r.compared_dwords,m.peak);
 }
 for(i=1;i<=4;i++){
  reset(&m,TEX_86BOX_SCALE,i);
  assert(resident_experiment(&l,BASE,backup,reference,TEX_86BOX_SCALE,&r)==(i==3?ROP_TIMEOUT:ROP_MISMATCH));
  assert(!r.verified&&r.restored==(i!=3));
 }
 reset(&m,TEX_86BOX_SCALE,0);
 assert(resident_experiment(&l,0,backup,reference,TEX_86BOX_SCALE,&r)==ROP_BAD_RANGE&&!m.writes);
 assert(resident_experiment(&l,BASE,backup,reference,7,&r)==ROP_BAD_RANGE&&!m.writes);
 /* Exact cache key: modified same-size data must cause upload. */
 t.valid=0;tex_generate(data);
 assert(!resident_upload(&l,&t,BASE,data,&s)&&s.uploads==1);w=m.writes;
 assert(!resident_upload(&l,&t,BASE,data,&s)&&s.hits==1&&m.writes==w);
 data[127]^=1;assert(!resident_upload(&l,&t,BASE,data,&s)&&s.uploads==2&&m.writes==w+TEX_WORDS);
 puts("Resident texture identity, bounds, guards, missing draw, corruption and timeout PASS");
 return 0;
}
