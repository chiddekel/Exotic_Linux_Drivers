#ifndef POTOK_REDUNDANT_HW_H
#define POTOK_REDUNDANT_HW_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "redundant_plan.h"
#include "slot.h"
#include "rel_hw.h"
#define RED_SCRATCH (7u*ROP_PAGE)
#define RED_OFF_A ROP_PAGE
#define RED_OFF_B (2u*ROP_PAGE)
#define RED_OFF_D (3u*ROP_PAGE)
#define RED_OFF_C (4u*ROP_PAGE)
#define RED_OFF_X (5u*ROP_PAGE)
struct red_report {
 struct rel_report rel;
 unsigned prep_blits,plan_blits,prep_writes,plan_writes,dst_writes;
 unsigned cpu_read_bytes,cpu_write_bytes;
};
struct red_shadow { unsigned src,dst,code; };
static int red_valid_base(unsigned base)
{ return base>=ROP_PAGE&&!(base&(ROP_PAGE-1))&&base<=ROP_CAP-RED_SCRATCH; }
static RopWord red_seed(unsigned off,const RopWord *tile)
{
 if(off>=RED_OFF_C&&off<RED_OFF_X+ROP_PAGE)return 0;
 if(tile&&off>=RED_OFF_D&&off<RED_OFF_D+ROP_PAGE)return tile[(off-RED_OFF_D)/4];
 return rel_data(off);
}
static RopWord red_read(struct fifo_link *l,struct red_report *r,unsigned off)
{ r->cpu_read_bytes+=4;return l->io->read_vram(l->io->ctx,off); }
static void red_write(struct fifo_link *l,struct red_report *r,unsigned off,RopWord x)
{ r->cpu_write_bytes+=4;l->io->write_vram(l->io->ctx,off,x); }
static int red_blit(struct fifo_link *l,struct red_report *r,struct red_shadow *sh,
                    unsigned base,unsigned src,unsigned dst,unsigned code)
{
 if(sh->src!=src){rel_reg(l,&r->rel,R_SRC,base+src);r->rel.source_writes++;sh->src=src;}
 if(sh->dst!=dst){rel_reg(l,&r->rel,R_DST,base+dst);r->dst_writes++;sh->dst=dst;}
 if(sh->code!=code){
  rel_reg(l,&r->rel,R_CMD,(ROP_CMD&~(255u<<17))|(code<<17));
  r->rel.code_writes++;sh->code=code;
 }
 rel_reg(l,&r->rel,R_DXY,0);r->rel.fifo.triggers++;
 return fifo_wait(l,&r->rel.fifo,FIFO_DEPTH,1);
}
/* Diagnostic: private seven-page allocation, single owner, both
 * guards and all immutable sources checked. Optional tile is a
 * host-provided 64x32 RGB555 image packed in 1024 dwords. Any result
 * buffer must be separate from tile and backup, and is valid only on
 * success. No user MMIO ABI.
 * Fixed/library plans only; full 256-code BFS remains offline.
 * A timeout prevents restore to avoid racing a potentially busy engine. */
static int slot_experiment(unsigned build,struct fifo_link *l,unsigned base,const struct red_plan *p,
                          RopWord *backup,const RopWord *tile,RopWord *result,struct red_report *r)
{
 struct red_shadow sh={~0u,~0u,256};
 unsigned i,j,bit,k,before;RopWord a,b,d,expected,actual;int e;
 *r=(struct red_report){0};
 if(!red_valid_base(base)||!backup||slot_verify(p,build)||p->profile==REL_FULL||
    (result&&(result==tile||result==backup))||(tile&&tile==backup))return ROP_BAD_RANGE;
 if((l->io->read_reg(l->io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 e=fifo_wait(l,&r->rel.fifo,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<RED_SCRATCH;i+=4)backup[i/4]=red_read(l,r,base+i);
 for(i=0;i<RED_SCRATCH;i+=4)red_write(l,r,base+i,red_seed(i,tile));
 for(i=0;i<RED_SCRATCH;i+=4)if(red_read(l,r,base+i)!=red_seed(i,tile))rel_mismatch(&r->rel,i);
 if(r->rel.mismatches){e=ROP_MISMATCH;goto restore;}
 rel_reg(l,&r->rel,R_CMD,ROP_NOP);
 e=fifo_wait(l,&r->rel.fifo,FIFO_DEPTH,1);if(e)return e;
 rel_reg(l,&r->rel,R_STRIDE,(ROP_PITCH<<16)|ROP_PITCH);
 rel_reg(l,&r->rel,R_PAT0,~0u);rel_reg(l,&r->rel,R_PAT1,~0u);
 rel_reg(l,&r->rel,R_BG,ROP_PATTERN);rel_reg(l,&r->rel,R_FG,ROP_PATTERN);
 rel_reg(l,&r->rel,R_SIZE,((ROP_WIDTH-1)<<16)|ROP_HEIGHT);
 rel_reg(l,&r->rel,R_SXY,0);
 e=fifo_wait(l,&r->rel.fifo,FIFO_DEPTH,1);if(e)return e;
 before=r->rel.fifo.writes;
 /* Local materialization: C <- A; C ^= B; X <- D. Neither
  * intermediate buffer passes through the CPU. */
 e=red_blit(l,r,&sh,base,RED_OFF_A,RED_OFF_C,0xcc);if(e)return e;
 e=red_blit(l,r,&sh,base,RED_OFF_B,RED_OFF_C,build);if(e)return e;
 e=red_blit(l,r,&sh,base,RED_OFF_D,RED_OFF_X,0xcc);if(e)return e;
 r->prep_blits=3;r->prep_writes=r->rel.fifo.writes-before;
 before=r->rel.fifo.writes;
 for(j=0;j<p->count;j++){
  e=red_blit(l,r,&sh,base,(p->step[j].source+1u)*ROP_PAGE,RED_OFF_X,p->step[j].code);
  if(e)return e;
  r->plan_blits++;
 }
 r->plan_writes=r->rel.fifo.writes-before;
 for(i=0;i<RED_SCRATCH;i+=4){
  expected=red_seed(i,tile);
  if(i>=RED_OFF_C&&i<RED_OFF_X+ROP_PAGE){
   j=i%ROP_PAGE;a=red_seed(RED_OFF_A+j,tile);b=red_seed(RED_OFF_B+j,tile);d=red_seed(RED_OFF_D+j,tile);
   if(i<RED_OFF_X)expected=build==0x88?(a&b):build==0xee?(a|b):(a^b);
   else{
    expected=rel_reference(p->target,ROP_PATTERN,a,b,d);
    for(bit=0;bit<32;bit++){
     k=(((ROP_PATTERN>>bit)&1)<<3)|(((a>>bit)&1)<<2)|(((b>>bit)&1)<<1)|((d>>bit)&1);
     r->rel.coverage|=1u<<k;
    }
   }
  }
  actual=red_read(l,r,base+i);r->rel.checked++;
  if(result&&i>=RED_OFF_X&&i<RED_OFF_X+ROP_PAGE)result[(i-RED_OFF_X)/4]=actual;
  if(actual!=expected)rel_mismatch(&r->rel,i);
 }
 if(!tile&&r->rel.coverage!=0xffffu)rel_mismatch(&r->rel,RED_OFF_X);
 e=r->rel.mismatches?ROP_MISMATCH:0;
 rel_reg(l,&r->rel,R_CMD,ROP_NOP);
 {int stop=fifo_wait(l,&r->rel.fifo,FIFO_DEPTH,1);if(stop)return stop;}
restore:
 for(i=0;i<RED_SCRATCH;i+=4)red_write(l,r,base+i,backup[i/4]);
 for(i=0;i<RED_SCRATCH;i+=4)if(red_read(l,r,base+i)!=backup[i/4])return ROP_RESTORE;
 r->rel.restored=1;r->rel.verified=!e;return e;
}
static int red_experiment(struct fifo_link *l,unsigned base,const struct red_plan *p,
 RopWord *backup,const RopWord *tile,RopWord *result,struct red_report *r)
{ return slot_experiment(0x66,l,base,p,backup,tile,result,r); }
#endif
