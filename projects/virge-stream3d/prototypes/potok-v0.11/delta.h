#ifndef POTOK_DELTA_H
#define POTOK_DELTA_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "tri.h"
#define DELTA_GRADIENTS 0x000fu
#define DELTA_ALL ((1u<<TRI_PARAMS)-1u)
#define DELTA_STEPS 5u
#define DELTA_REF_BYTES (DELTA_STEPS*ROP_PAGE)
#define DELTA_FAULT -6
struct delta_shadow {
 RopWord last[TRI_PARAMS];
 unsigned valid,keep;
 int faulted;
};
struct delta_report {
 unsigned full_writes,delta_writes,skipped,full_triggers,delta_triggers;
 unsigned full_batch[DELTA_STEPS],delta_batch[DELTA_STEPS];
 unsigned compared_dwords,mismatches,failed_step;
 int restored,verified;
};
static void delta_begin(struct delta_shadow *s,unsigned keep)
{
 *s=(struct delta_shadow){0};s->keep=keep&DELTA_ALL;
}
/* Only a known clean engine and explicit reconfiguration may begin an
 * epoch. A lost synchronization poisons the current epoch. */
static void delta_fault(struct delta_shadow *s)
{ s->valid=0;s->faulted=1; }
static int delta_submit(struct rop_io *io,struct tri_report *r,
                        struct delta_shadow *s,const struct tri_vertex *v,
                        unsigned red,unsigned green,unsigned blue)
{
 struct tri_packet p;
 unsigned i,bit;
 if(s->faulted)return DELTA_FAULT;
 if(tri_pack(v,red,green,blue,&p))return ROP_BAD_RANGE;
 if(io->wait_idle(io->ctx)){delta_fault(s);return ROP_TIMEOUT;}
 for(i=0;i<TRI_PARAMS;i++){
  bit=1u<<i;
  if((s->keep&s->valid&bit)&&s->last[i]==p.values[i])continue;
  tri_write(io,r,tri_offsets[i],p.values[i]);
 }
 /* Trigger always, even for an identical packet. */
 tri_write(io,r,T_COUNTS,p.trigger);r->triggers++;
 if(io->wait_idle(io->ctx)){delta_fault(s);return ROP_TIMEOUT;}
 for(i=0;i<TRI_PARAMS;i++)s->last[i]=p.values[i];
 s->valid=DELTA_ALL;
 return 0;
}
/* Establish shared configuration with the engine idle. */
static int delta_setup(struct rop_io *io,unsigned base,struct tri_report *t)
{
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 tri_write(io,t,T_CMD,TRI_NOP);
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 tri_write(io,t,T_DST,base+ROP_PAGE);
 tri_write(io,t,T_CLIPX,63);
 tri_write(io,t,T_CLIPY,31);
 tri_write(io,t,T_STRIDE,128u<<16);
 tri_write(io,t,T_CMD,TRI_CMD);
 return io->wait_idle(io->ctx)?ROP_TIMEOUT:0;
}
static int delta_check_guards(struct rop_io *io,unsigned base,struct delta_report *r)
{
 unsigned i,before=r->mismatches;
 for(i=0;i<ROP_SCRATCH;i+=4)
  if((i<ROP_PAGE||i>=2*ROP_PAGE)&&
     io->read_vram(io->ctx,base+i)!=rop_seed(i))r->mismatches++;
 return r->mismatches!=before?ROP_MISMATCH:0;
}
/* Independent coarse check of the full-mode reference, before using that
 * reference for bit-for-bit comparison (includes the unused high bit). */
static int delta_reference(struct rop_io *io,unsigned base,RopWord *dst,
                           unsigned side,unsigned color,struct delta_report *r)
{
 unsigned i,k,p,x,y,count=0,before=r->mismatches;
 for(i=0;i<ROP_PAGE;i+=4){
  dst[i/4]=io->read_vram(io->ctx,base+ROP_PAGE+i);
  x=(i%128)/2;y=i/128;
  for(k=0;k<2;k++,x++){
   p=(dst[i/4]>>(k*16))&0x7fff;
   if(p==color)count++;else if(p)r->mismatches++;
   if((y<4||y>26||
      (!side&&(x<8||x>27))||(side&&(x<36||x>55)))&&p)r->mismatches++;
   if(y>=12&&y<=16&&
      ((!side&&x>=11&&x<=16)||(side&&x>=47&&x<=52))&&p!=color)r->mismatches++;
  }
 }
 if(count<100||count>300)r->mismatches++;
 return before==r->mismatches?0:ROP_MISMATCH;
}
/* Full then delta; clear surface between every draw, so identical
 * packets must actually execute again and omissions cannot be hidden
 * by an earlier image. Ref holds 5*4096 B, backup 16384 B, both RAM.
 * On timeout: no VRAM writes, no more submits, no attempted reset. */
static int delta_experiment(struct rop_io *io,unsigned base,RopWord *backup,
                            RopWord *ref,unsigned keep,struct delta_report *r)
{
 static const struct tri_vertex a[3]={{8,26},{27,13},{8,4}};
 static const struct tri_vertex b[3]={{55,26},{36,13},{55,4}};
 static const unsigned side[DELTA_STEPS]={0,1,1,1,0};
 static const unsigned color[DELTA_STEPS]={0x7c00,0x03e0,0x03e0,0x001f,0x7c00};
 struct delta_shadow s;
 struct tri_report t;
 unsigned i,j,pass,before,start,red,green,blue;
 RopWord expect,v;
 int result=0;
 *r=(struct delta_report){0};r->failed_step=DELTA_STEPS;
 if(!rop_valid_base(base)||!backup||!ref||
    (keep!=DELTA_GRADIENTS&&keep!=DELTA_ALL))return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 for(i=0;i<ROP_SCRATCH;i+=4)backup[i/4]=io->read_vram(io->ctx,base+i);
 for(i=0;i<ROP_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,rop_seed(i));
 for(i=0;i<ROP_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=rop_seed(i))r->mismatches++;
 if(r->mismatches){result=ROP_MISMATCH;goto restore;}
 for(pass=0;pass<2;pass++){
  t=(struct tri_report){0};
  if(delta_setup(io,base,&t))return ROP_TIMEOUT;
  delta_begin(&s,pass?keep:0);
  for(j=0;j<DELTA_STEPS;j++){
   r->failed_step=j;
   /* Previous submit drained before CPU touches the target. */
   for(i=0;i<ROP_PAGE;i+=4)io->write_vram(io->ctx,base+ROP_PAGE+i,0);
   before=r->mismatches;
   for(i=0;i<ROP_PAGE;i+=4)
    if(io->read_vram(io->ctx,base+ROP_PAGE+i))r->mismatches++;
   if(r->mismatches!=before){result=ROP_MISMATCH;goto stop;}
   red=color[j]==0x7c00?255:0;
   green=color[j]==0x03e0?255:0;
   blue=color[j]==0x001f?255:0;
   start=t.writes;
   result=delta_submit(io,&t,&s,side[j]?b:a,red,green,blue);
   if(pass){r->delta_batch[j]=t.writes-start;r->delta_triggers=t.triggers;r->delta_writes=t.writes;}
   else {r->full_batch[j]=t.writes-start;r->full_triggers=t.triggers;r->full_writes=t.writes;}
   if(result==ROP_TIMEOUT)return result;
   if(result)goto stop;
   if(delta_check_guards(io,base,r)){result=ROP_MISMATCH;goto stop;}
   if(!pass){
    result=delta_reference(io,base,ref+j*(ROP_PAGE/4),side[j],color[j],r);
    if(result)goto stop;
   }else{
    before=r->mismatches;
    for(i=0;i<ROP_PAGE;i+=4){
     expect=ref[j*(ROP_PAGE/4)+i/4];
     v=io->read_vram(io->ctx,base+ROP_PAGE+i);r->compared_dwords++;
     if(v!=expect)r->mismatches++;
    }
    if(r->mismatches!=before){result=ROP_MISMATCH;goto stop;}
   }
  }
  tri_write(io,&t,T_CMD,TRI_NOP);
  if(pass)r->delta_writes=t.writes;else r->full_writes=t.writes;
  if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
  delta_fault(&s);
 }
 r->failed_step=DELTA_STEPS;
 r->skipped=r->full_writes-r->delta_writes;
 r->verified=1;
 goto restore;
stop:
 delta_fault(&s);
 tri_write(io,&t,T_CMD,TRI_NOP);
 if(pass)r->delta_writes=t.writes;else r->full_writes=t.writes;
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
restore:
 for(i=0;i<ROP_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<ROP_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=backup[i/4]){r->verified=0;return ROP_RESTORE;}
 r->restored=1;
 return result;
}
#endif
