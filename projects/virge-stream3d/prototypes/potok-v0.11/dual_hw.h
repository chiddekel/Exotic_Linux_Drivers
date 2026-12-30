#ifndef POTOK_DUAL_HW_H
#define POTOK_DUAL_HW_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "dual.h"
#include "rel_hw.h"
#define DUAL_SCRATCH (6u*ROP_PAGE)
#define DUAL_X (3u*ROP_PAGE)
#define DUAL_Y (4u*ROP_PAGE)
struct dual_report { struct rel_report rel; unsigned dst_writes; };
static int dual_valid_base(unsigned base)
{ return base>=ROP_PAGE&&!(base&(ROP_PAGE-1))&&base<=ROP_CAP-DUAL_SCRATCH; }
static RopWord dual_seed(unsigned off)
{ return off>=DUAL_Y&&off<DUAL_Y+ROP_PAGE?0:rel_data(off); }
static int dual_experiment(struct fifo_link *l,unsigned base,const struct dual_plan *p,
                           RopWord *backup,struct dual_report *report)
{
 struct rop_io *io=l->io;
 struct rel_report *r=&report->rel;
 unsigned i,j,bit,k,c=256,s=4,d=2,bank,idx,src,dst;
 RopWord expected,a,b,x;
 int e;
 *report=(struct dual_report){0};
 if(!dual_valid_base(base)||!backup||dual_verify(p))return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<DUAL_SCRATCH;i+=4)backup[i/4]=io->read_vram(io->ctx,base+i);
 for(i=0;i<DUAL_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,dual_seed(i));
 for(i=0;i<DUAL_SCRATCH;i+=4)if(io->read_vram(io->ctx,base+i)!=dual_seed(i))rel_mismatch(r,i);
 if(r->mismatches){e=ROP_MISMATCH;goto restore;}
 rel_reg(l,r,R_CMD,ROP_NOP);
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 rel_reg(l,r,R_STRIDE,(ROP_PITCH<<16)|ROP_PITCH);
 rel_reg(l,r,R_PAT0,~0u);rel_reg(l,r,R_PAT1,~0u);
 rel_reg(l,r,R_BG,ROP_PATTERN);rel_reg(l,r,R_FG,ROP_PATTERN);
 rel_reg(l,r,R_SIZE,((ROP_WIDTH-1)<<16)|ROP_HEIGHT);
 rel_reg(l,r,R_SXY,0);
 e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 for(j=0;j<p->count;j++){
  src=p->step[j].src;dst=p->step[j].dst;
  if(s!=src){s=src;rel_reg(l,r,R_SRC,base+(s+1)*ROP_PAGE);r->source_writes++;}
  if(d!=dst){d=dst;rel_reg(l,r,R_DST,base+(d+3)*ROP_PAGE);report->dst_writes++;}
  if(c!=p->step[j].code){c=p->step[j].code;rel_reg(l,r,R_CMD,(ROP_CMD&~(255u<<17))|(c<<17));r->code_writes++;}
  rel_reg(l,r,R_DXY,0);r->fifo.triggers++;
  e=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(e)return e;
 }
 /* Readback only after final fence; compare each bank to independent
    target table, not a second execution of the compiled plan. */
 for(i=0;i<DUAL_SCRATCH;i+=4){
  expected=dual_seed(i);
  if(i>=DUAL_X&&i<DUAL_Y+ROP_PAGE){
   bank=(i-DUAL_X)/ROP_PAGE;idx=i%ROP_PAGE;
   a=dual_seed(REL_A+idx);b=dual_seed(REL_B+idx);x=dual_seed(DUAL_X+idx);
   expected=rel_reference((p->target>>(bank*16))&65535u,ROP_PATTERN,a,b,x);
   for(bit=0;bit<32;bit++){
    k=(((ROP_PATTERN>>bit)&1)<<3)|(((a>>bit)&1)<<2)|(((b>>bit)&1)<<1)|((x>>bit)&1);
    r->coverage|=1u<<k;
   }
  }
  if(io->read_vram(io->ctx,base+i)!=expected)rel_mismatch(r,i);
  r->checked++;
 }
 if(r->coverage!=0xffffu)rel_mismatch(r,DUAL_X);
 e=r->mismatches?ROP_MISMATCH:0;
 rel_reg(l,r,R_CMD,ROP_NOP);
 {int stop=fifo_wait(l,&r->fifo,FIFO_DEPTH,1);if(stop)return stop;}
 if(!e)r->verified=1;
restore:
 for(i=0;i<DUAL_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<DUAL_SCRATCH;i+=4)if(io->read_vram(io->ctx,base+i)!=backup[i/4]){
  r->verified=0;return ROP_RESTORE;
 }
 r->restored=1;return e;
}
#endif
