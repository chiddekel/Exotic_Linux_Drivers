#ifndef POTOK_RESIDENT_H
#define POTOK_RESIDENT_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Restricted diagnostic: 16x16 ARGB1555, unlit affine, nearest, wrap.
 * S3 DB019-B 19-25, 19-27, 19-30..32, 19-38..45.
 * 86Box v6.0 uses normalized U/V for flat texture sampling. */
#include "fifo.h"
#define TEX_SIDE 16u
#define TEX_BYTES (TEX_SIDE*TEX_SIDE*2u)
#define TEX_WORDS (TEX_BYTES/4u)
#define TEX_SLOT ROP_PAGE
#define TEX_TARGET (2u*ROP_PAGE)
#define TEX_CMD (TRI_CMD|(2u<<27)|(1u<<26)|(2u<<5)|(4u<<8)|(4u<<12)|(2u<<15))
#define TEX_DOC_SCALE (1u<<19)
#define TEX_86BOX_SCALE (1u<<23)
enum { TX_BASE=0xb4ec,TX_BORDER=0xb4f0,TX_BV=0xb504,TX_BU=0xb508,
 TX_WX=0xb50c,TX_WY=0xb510,TX_WS=0xb514,TX_DX=0xb518,TX_VX=0xb51c,
 TX_UX=0xb520,TX_DY=0xb524,TX_VY=0xb528,TX_UY=0xb52c,
 TX_DS=0xb530,TX_VS=0xb534,TX_US=0xb538 };
struct resident_texture { RopWord shadow[TEX_WORDS]; int valid; };
struct resident_stats {
 unsigned uploads,hits,upload_bytes,verify_bytes,frame_read_bytes;
 struct fifo_stats fifo;
};
struct resident_report {
 struct resident_stats full,resident;
 unsigned mismatches,compared_dwords,probes;
 int restored,verified;
};
static unsigned tex_color(unsigned x,unsigned y)
{
 /* Deliberately non-symmetric and non-black. Four vertical bands and
  * two horizontal bands. Opaque alpha avoids blending ambiguity. */
 static const unsigned palette[8]={0xfc00,0x83e0,0x801f,0xffe0,
                                   0x83ff,0xfc1f,0xffff,0xc210};
 return palette[((y&8)?4u:0u)+(x&15u)/4u];
}
static void tex_generate(RopWord *data)
{
 unsigned i;
 for(i=0;i<TEX_WORDS;i++){
  unsigned x=(i*2)%16,y=(i*2)/16;
  data[i]=tex_color(x,y)|(tex_color(x+1,y)<<16);
 }
}
/* A hit compares exact content, not a hash. Only this exclusive epoch
 * can write the texture slot. Never overwrite while a draw is pending.
 * Initial upload is verified by reading the same bounded range. */
static int resident_upload(struct fifo_link *l,struct resident_texture *t,
                           unsigned base,const RopWord *data,struct resident_stats *r)
{
 unsigned i;
 int e;
 if(!rop_valid_base(base)||!data)return ROP_BAD_RANGE;
 if(t->valid){
  for(i=0;i<TEX_WORDS;i++)if(t->shadow[i]!=data[i])break;
  if(i==TEX_WORDS){r->hits++;return 0;}
 }
 t->valid=0;
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<TEX_WORDS;i++)l->io->write_vram(l->io->ctx,base+TEX_SLOT+i*4,data[i]);
 r->uploads++;r->upload_bytes+=TEX_BYTES;
 for(i=0;i<TEX_WORDS;i++){
  r->verify_bytes+=4;
  if(l->io->read_vram(l->io->ctx,base+TEX_SLOT+i*4)!=data[i])return ROP_MISMATCH;
  t->shadow[i]=data[i];
 }
 t->valid=1;return 0;
}
static void tex_reg(struct fifo_link *l,struct resident_stats *r,unsigned off,RopWord val)
{ l->io->write_reg(l->io->ctx,off,val);r->fifo.writes++; }
static int tex_setup(struct fifo_link *l,unsigned base,struct resident_stats *r)
{
 int e;
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 tex_reg(l,r,T_CMD,TRI_NOP);
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 /* 12 writes, fit in empty FIFO. No trigger until geometry packet. */
 tex_reg(l,r,T_DST,base+TEX_TARGET);
 tex_reg(l,r,T_CLIPX,63);tex_reg(l,r,T_CLIPY,31);
 tex_reg(l,r,T_STRIDE,(128u<<16)|32u);
 tex_reg(l,r,TX_BASE,base+TEX_SLOT);tex_reg(l,r,TX_BORDER,0);
 tex_reg(l,r,TX_WX,0);tex_reg(l,r,TX_WY,0);tex_reg(l,r,TX_WS,0);
 tex_reg(l,r,TX_DX,0);tex_reg(l,r,TX_DY,0);tex_reg(l,r,TX_DS,0);
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 tex_reg(l,r,T_CMD,TEX_CMD);
 return fifo_wait(l,&r->fifo,FIFO_DEPTH,1);
}
/* Diagnostic triangles with a vertical left major edge. This makes
 * the Y increment independent of X slope. U advances half a texel per
 * pixel; V decreases half a texel per scanline (bottom to top).
 * The two profiles intentionally distinguish the manual's integer
 * interpretation and 86Box v6.0's normalized coordinates. */
static int tex_submit(struct fifo_link *l,struct resident_stats *r,unsigned n,unsigned scale)
{
 struct tri_vertex v[3];
 struct tri_packet p;
 unsigned i,x;
 int e;
 if(n>=3||(scale!=TEX_DOC_SCALE&&scale!=TEX_86BOX_SCALE))return ROP_BAD_RANGE;
 x=2+20*n;
 v[0]=(struct tri_vertex){x,23};v[1]=(struct tri_vertex){x+12,13};v[2]=(struct tri_vertex){x,3};
 if(tri_pack(v,255,255,255,&p))return ROP_BAD_RANGE;
 e=fifo_wait(l,&r->fifo,8,0);if(e)return e;
 tex_reg(l,r,TX_BV,0);tex_reg(l,r,TX_BU,0);
 tex_reg(l,r,TX_VX,0);tex_reg(l,r,TX_UX,scale/2);
 tex_reg(l,r,TX_VY,0u-scale/2);tex_reg(l,r,TX_UY,0);
 tex_reg(l,r,TX_VS,12u*scale);tex_reg(l,r,TX_US,(1u+4u*n)*scale);
 e=fifo_wait(l,&r->fifo,14,0);if(e)return e; /* no trigger if reservation fails */
 for(i=0;i<TRI_PARAMS;i++)tex_reg(l,r,tri_offsets[i],p.values[i]);
 tex_reg(l,r,T_COUNTS,p.trigger);r->fifo.triggers++;
 return 0;
}
static int tex_check_image(struct fifo_link *l,unsigned base,RopWord *reference,
                           unsigned pass,struct resident_report *r,struct resident_stats *stats)
{
 unsigned i,k,p,x,y,n,dx,u,v,expected,old=r->mismatches,count[3]={0};
 RopWord w;
 for(i=0;i<ROP_PAGE;i+=4){
  w=l->io->read_vram(l->io->ctx,base+TEX_TARGET+i);stats->frame_read_bytes+=4;
  if(pass){r->compared_dwords++;if(w!=reference[i/4])r->mismatches++;}
  else reference[i/4]=w;
  y=i/128;x=(i%128)/2;
  for(k=0;k<2;k++,x++){
   p=(w>>(16*k))&0x7fff;
   n=x/20;
   if(n>=3||x<2+20*n||x>14+20*n||y<3||y>23){
    if(p)r->mismatches++;
    continue;
   }
   dx=x-(2+20*n);
   if(p)count[n]++;
   /* Deep interior, away from nearest filter band boundaries.
    * Accept no variation here: both neighboring samples have same color. */
   u=(1+4*n+dx/2)&15;v=(12-(23-y)/2-((23-y)&1))&15;
   expected=tex_color(u,v)&0x7fff;
   if(dx>=2&&dx<=6&&y>=11&&y<=15 &&
      (tex_color(u+1,v)&0x7fff)==expected &&
      (tex_color(u,v+1)&0x7fff)==expected &&
      (tex_color(u+1,v+1)&0x7fff)==expected){
    r->probes++;if(p!=expected)r->mismatches++;
   }
  }
 }
 for(n=0;n<3;n++)if(count[n]<60||count[n]>180)r->mismatches++;
 return old==r->mismatches?0:ROP_MISMATCH;
}
/* Baseline reuploads the exact texture for each draw, resident pass
 * uses one upload and leaves the target and texture local until fence.
 * Backup/restore and readback are diagnostics, counted separately.
 * All writes confined to explicitly reserved 16 KiB scratch.
 */
static int resident_experiment(struct fifo_link *l,unsigned base,RopWord *backup,
                               RopWord *reference,unsigned scale,struct resident_report *r)
{
 struct resident_texture t;
 struct resident_stats *stats;
 RopWord data[TEX_WORDS],expected;
 unsigned pass,i,n,old;
 int e;
 *r=(struct resident_report){0};
 if(!rop_valid_base(base)||!backup||!reference||
    (scale!=TEX_DOC_SCALE&&scale!=TEX_86BOX_SCALE))return ROP_BAD_RANGE;
 if((l->io->read_reg(l->io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 tex_generate(data);
 e=fifo_wait(l,&r->full.fifo,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<ROP_SCRATCH;i+=4)backup[i/4]=l->io->read_vram(l->io->ctx,base+i);
 for(i=0;i<ROP_SCRATCH;i+=4)l->io->write_vram(l->io->ctx,base+i,rop_seed(i));
 for(i=0;i<ROP_SCRATCH;i+=4)if(l->io->read_vram(l->io->ctx,base+i)!=rop_seed(i))r->mismatches++;
 if(r->mismatches){e=ROP_MISMATCH;goto restore;}
 for(pass=0;pass<2;pass++){
  stats=pass?&r->resident:&r->full;t.valid=0;
  for(i=0;i<ROP_PAGE;i+=4)l->io->write_vram(l->io->ctx,base+TEX_TARGET+i,0);
  old=r->mismatches;
  for(i=0;i<ROP_PAGE;i+=4)if(l->io->read_vram(l->io->ctx,base+TEX_TARGET+i))r->mismatches++;
  if(old!=r->mismatches){e=ROP_MISMATCH;goto restore;}
  e=tex_setup(l,base,stats);if(e)return e;
  for(n=0;n<3;n++){
   if(!pass)t.valid=0; /* force baseline reupload, no silent shortcut */
   e=resident_upload(l,&t,base,data,stats);
   if(e==ROP_MISMATCH){r->mismatches++;goto stop;}
   if(e)return e;
   e=tex_submit(l,stats,n,scale);if(e)return e;
   if(!pass){e=fifo_wait(l,&stats->fifo,FIFO_DEPTH,1);if(e)return e;}
  }
  e=fifo_wait(l,&stats->fifo,FIFO_DEPTH,1);if(e)return e;
  /* Texture and all non-target guard bytes must survive each pass. */
  old=r->mismatches;
  for(i=0;i<ROP_SCRATCH;i+=4){
   if(i>=TEX_TARGET&&i<TEX_TARGET+ROP_PAGE)continue;
   expected=i>=TEX_SLOT&&i<TEX_SLOT+TEX_BYTES?data[(i-TEX_SLOT)/4]:rop_seed(i);
   if(l->io->read_vram(l->io->ctx,base+i)!=expected)r->mismatches++;
  }
  if(old!=r->mismatches){e=ROP_MISMATCH;goto stop;}
  e=tex_check_image(l,base,reference,pass,r,stats);if(e)goto stop;
  tex_reg(l,stats,T_CMD,TRI_NOP);
  e=fifo_wait(l,&stats->fifo,FIFO_DEPTH,1);if(e)return e;
 }
 r->verified=1;e=0;goto restore;
stop:
 /* A mismatch occurred after a completed fence/upload; stop safely. */
 tex_reg(l,stats,T_CMD,TRI_NOP);
 {int stop_error=fifo_wait(l,&stats->fifo,FIFO_DEPTH,1);if(stop_error)return stop_error;}
restore:
 for(i=0;i<ROP_SCRATCH;i+=4)l->io->write_vram(l->io->ctx,base+i,backup[i/4]);
 for(i=0;i<ROP_SCRATCH;i+=4)if(l->io->read_vram(l->io->ctx,base+i)!=backup[i/4]){
  r->verified=0;return ROP_RESTORE;
 }
 r->restored=1;return e;
}
#endif
