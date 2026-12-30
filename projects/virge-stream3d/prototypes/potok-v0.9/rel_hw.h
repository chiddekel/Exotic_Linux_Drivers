#ifndef POTOK_REL_HW_H
#define POTOK_REL_HW_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "relation.h"
#include "fifo.h"
#define REL_SCRATCH (5u*ROP_PAGE)
#define REL_A ROP_PAGE
#define REL_B (2u*ROP_PAGE)
#define REL_OUT (3u*ROP_PAGE)
struct rel_report {
 struct fifo_stats fifo;
 unsigned code_writes,source_writes,checked,coverage,mismatches;
 unsigned first_offset;
 int restored,verified;
};
static int rel_valid_base(unsigned base)
{ return base>=ROP_PAGE&&!(base&(ROP_PAGE-1))&&base<=ROP_CAP-REL_SCRATCH; }
static RopWord rel_data(unsigned offset)
{
 /* distinct deterministic data per page; unsigned arithmetic */
 unsigned page=offset/ROP_PAGE,index=(offset%ROP_PAGE)/4;
 RopWord x=0x9e3779b9u*(index+1u)^(0x85ebca6bu*(page+1u));
 x^=x>>16;x*=0x7feb352du;x^=x>>15;
 return x;
}
static void rel_reg(struct fifo_link *l,struct rel_report *r,unsigned off,RopWord val)
{ l->io->write_reg(l->io->ctx,off,val);r->fifo.writes++; }
static void rel_mismatch(struct rel_report *r,unsigned off)
{ if(!r->mismatches)r->first_offset=off;r->mismatches++; }
/* Restricted, fully validated plans. No raw device address, arbitrary
 * command bits, overlapping buffers or unbounded loops from input.
 * Only one owner; synchronous fence between blits. */
static int rel_experiment(struct fifo_link *l,unsigned base,const struct rel_plan *p,
                          RopWord *backup,struct rel_report *r)
{
 struct rop_io *io=l->io;
 unsigned i,j,bit,k,lastcode=256,lastsrc=2;
 RopWord actual,expected,a,b,d;
 int e;
 *r=(struct rel_report){0};
 if(!rel_valid_base(base)||!backup||rel_verify(p)||p->profile==REL_FULL)return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<REL_SCRATCH;i+=4)backup[i/4]=io->read_vram(io->ctx,base+i);
 for(i=0;i<REL_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,rel_data(i));
 for(i=0;i<REL_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=rel_data(i))rel_mismatch(r,i);
 if(r->mismatches){e=ROP_MISMATCH;goto restore;}
 rel_reg(l,r,R_CMD,ROP_NOP);
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 rel_reg(l,r,R_DST,base+REL_OUT);
 rel_reg(l,r,R_STRIDE,(ROP_PITCH<<16)|ROP_PITCH);
 rel_reg(l,r,R_PAT0,~0u);rel_reg(l,r,R_PAT1,~0u);
 rel_reg(l,r,R_BG,ROP_PATTERN);rel_reg(l,r,R_FG,ROP_PATTERN);
 rel_reg(l,r,R_SIZE,((ROP_WIDTH-1)<<16)|ROP_HEIGHT);
 rel_reg(l,r,R_SXY,0);
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 for(j=0;j<p->count;j++){
  /* At most 3 writes; preceding fence confirms all FIFO slots free. */
  if(lastsrc!=p->step[j].source){
   lastsrc=p->step[j].source;
   rel_reg(l,r,R_SRC,base+(lastsrc?REL_B:REL_A));r->source_writes++;
  }
  if(lastcode!=p->step[j].code){
   lastcode=p->step[j].code;
   rel_reg(l,r,R_CMD,(ROP_CMD&~(255u<<17))|(lastcode<<17));r->code_writes++;
  }
  rel_reg(l,r,R_DXY,0);r->fifo.triggers++;
  e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 }
 /* No intermediate VRAM materialization or upload between blits. */
 for(i=0;i<REL_SCRATCH;i+=4){
  expected=rel_data(i);
  if(i>=REL_OUT&&i<REL_OUT+ROP_PAGE){
   j=i-REL_OUT;a=rel_data(REL_A+j);b=rel_data(REL_B+j);d=expected;
   expected=rel_reference(p->target,ROP_PATTERN,a,b,d);
   for(bit=0;bit<32;bit++){
    k=(((ROP_PATTERN>>bit)&1)<<3)|(((a>>bit)&1)<<2)|(((b>>bit)&1)<<1)|((d>>bit)&1);
    r->coverage|=1u<<k;
   }
  }
  actual=io->read_vram(io->ctx,base+i);r->checked++;
  if(actual!=expected)rel_mismatch(r,i);
 }
 if(r->coverage!=0xffffu)rel_mismatch(r,REL_OUT);
 e=r->mismatches?ROP_MISMATCH:0;
 rel_reg(l,r,R_CMD,ROP_NOP);
 {int stop=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(stop)return stop;}
 if(!e)r->verified=1;
restore:
 for(i=0;i<REL_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<REL_SCRATCH;i+=4)if(io->read_vram(io->ctx,base+i)!=backup[i/4]){
  r->verified=0;return ROP_RESTORE;
 }
 r->restored=1;return e;
}
#endif
