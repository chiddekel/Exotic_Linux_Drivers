#ifndef POTOK_REDUNDANT_RESIDENT_H
#define POTOK_REDUNDANT_RESIDENT_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "redundant_hw.h"
#define RED_WORDS (ROP_PAGE/4u)
struct red_epoch {
 struct red_report report;
 struct red_shadow shadow;
 RopWord *backup;
 RopWord a[RED_WORDS],b[RED_WORDS],d[RED_WORDS];
 unsigned base,target,runs,reuses,c_builds,x_resets,snapshots,changed_words,updates;
 unsigned bank;
 int active,faulted,c_valid,ready;
};
static int re_fault(struct red_epoch *s,int rc)
{ s->faulted=1;s->ready=0;s->c_valid=0;return rc; }
static int re_wait(struct fifo_link *l,struct red_epoch *s)
{ int e=fifo_wait(l,&s->report.rel.fifo,FIFO_DEPTH,1);return e?re_fault(s,e):0; }
/* Caller owns one exclusive 28 KiB aperture span and the backup until
 * successful close. Allocate session in RAM (not kernel stack).
 * Fresh session starts zeroed. No other MMIO producer during lifetime. */
static int re_open(struct fifo_link *l,struct red_epoch *s,unsigned base,RopWord *backup)
{
 unsigned i;struct red_report *r=&s->report;int e;
 if(s->active||s->faulted||!red_valid_base(base)||!backup)return ROP_BAD_RANGE;
 if((l->io->read_reg(l->io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 *r=(struct red_report){0};s->base=base;s->backup=backup;
 s->shadow=(struct red_shadow){~0u,~0u,256};
 s->target=0;s->runs=s->reuses=s->c_builds=s->x_resets=s->snapshots=s->changed_words=s->updates=0;
 s->ready=s->c_valid=0;
 e=re_wait(l,s);if(e)return e;
 for(i=0;i<RED_WORDS;i++){
  s->a[i]=rel_data(RED_OFF_A+4*i);s->b[i]=rel_data(RED_OFF_B+4*i);s->d[i]=rel_data(RED_OFF_D+4*i);
 }
 for(i=0;i<RED_SCRATCH;i+=4)backup[i/4]=red_read(l,r,base+i);
 for(i=0;i<RED_SCRATCH;i+=4)red_write(l,r,base+i,red_seed(i,0));
 s->active=1;
 for(i=0;i<RED_SCRATCH;i+=4)if(red_read(l,r,base+i)!=red_seed(i,0)){
  rel_mismatch(&r->rel,i);return re_fault(s,ROP_MISMATCH);
 }
 rel_reg(l,&r->rel,R_CMD,ROP_NOP);e=re_wait(l,s);if(e)return e;
 rel_reg(l,&r->rel,R_STRIDE,(ROP_PITCH<<16)|ROP_PITCH);
 rel_reg(l,&r->rel,R_PAT0,~0u);rel_reg(l,&r->rel,R_PAT1,~0u);
 rel_reg(l,&r->rel,R_BG,ROP_PATTERN);rel_reg(l,&r->rel,R_FG,ROP_PATTERN);
 rel_reg(l,&r->rel,R_SIZE,((ROP_WIDTH-1)<<16)|ROP_HEIGHT);
 rel_reg(l,&r->rel,R_SXY,0);
 return re_wait(l,s);
}
/* NULL means keep the bank. Compare exact dwords using RAM shadow,
 * no readback or hash collision on the unchanged path. A/B changes
 * invalidate C; any change invalidates cached X. */
static int re_update(struct fifo_link *l,struct red_epoch *s,const RopWord *a,
                     const RopWord *b,const RopWord *d)
{
 const RopWord *in[3]={a,b,d};RopWord *shadow[3]={s->a,s->b,s->d};
 unsigned bank,i,off=0,changed=0;RopWord last=0;int e;
 if(!s->active||s->faulted)return ROP_BAD_RANGE;
 e=re_wait(l,s);if(e)return e;
 for(bank=0;bank<3;bank++){
  if(!in[bank])continue;
  for(i=0;i<RED_WORDS;i++)if(in[bank][i]!=shadow[bank][i]){
   off=(bank+1u)*ROP_PAGE+i*4;last=in[bank][i];shadow[bank][i]=last;
   red_write(l,&s->report,s->base+off,last);changed++;
   if(bank<2)s->c_valid=0;
   s->ready=0;
  }
 }
 if(changed&&red_read(l,&s->report,s->base+off)!=last){
  rel_mismatch(&s->report.rel,off);return re_fault(s,ROP_MISMATCH);
 }
 s->changed_words+=changed;s->updates++;return 0;
}
static int re_blit(struct fifo_link *l,struct red_epoch *s,unsigned src,unsigned dst,unsigned code)
{
 int e=red_blit(l,&s->report,&s->shadow,s->base,src,dst,code);
 return e?re_fault(s,e):0;
}
/* Each plan is defined relative to frozen D, not previous X. Reuse
 * only when exact inputs and target match. C is regenerated only after
 * A or B changes. No CPU aperture traffic during the execution path. */
static int re_slot(unsigned bank,int evolve,struct fifo_link *l,struct red_epoch *s,const struct red_plan *p)
{
 unsigned j,before;int e;struct red_report *r=&s->report;
 if(!s->active||s->faulted||slot_verify(p,bank)||p->profile==REL_FULL)return ROP_BAD_RANGE;
 e=re_wait(l,s);if(e)return e;
 if(s->ready&&s->target==p->target){s->runs++;s->reuses++;return 0;}
 s->ready=0;before=r->rel.fifo.writes;
 if(evolve&&s->c_valid&&s->bank==0x66&&bank!=0x66){
  /* A & ~C or A | C. Only valid while C holds A XOR B. */
  e=re_blit(l,s,RED_OFF_A,RED_OFF_C,bank==0x88?0x44:0xee);if(e)return e;
  s->bank=bank;r->prep_blits++;
 }else if(!s->c_valid||s->bank!=bank){
  e=re_blit(l,s,RED_OFF_A,RED_OFF_C,0xcc);if(e)return e;
  e=re_blit(l,s,RED_OFF_B,RED_OFF_C,bank);if(e)return e;
  s->bank=bank;s->c_valid=1;s->c_builds++;r->prep_blits+=2;
 }
 e=re_blit(l,s,RED_OFF_D,RED_OFF_X,0xcc);if(e)return e;
 s->x_resets++;r->prep_blits++;r->prep_writes+=r->rel.fifo.writes-before;
 before=r->rel.fifo.writes;
 for(j=0;j<p->count;j++){
  e=re_blit(l,s,(p->step[j].source+1u)*ROP_PAGE,RED_OFF_X,p->step[j].code);
  if(e)return e;
  r->plan_blits++;
 }
 r->plan_writes+=r->rel.fifo.writes-before;
 s->target=p->target;s->runs++;s->ready=1;return 0;
}
static int re_run(struct fifo_link *l,struct red_epoch *s,const struct red_plan *p)
{ return re_slot(0x66,0,l,s,p); }
/* Only a requested snapshot reads X. All words are independently
 * checked against the truth table; output invalid on any error. */
static int re_snapshot(struct fifo_link *l,struct red_epoch *s,RopWord *out)
{
 unsigned i;RopWord actual;int e;
 if(!s->active||s->faulted||!s->ready)return ROP_BAD_RANGE;
 e=re_wait(l,s);if(e)return e;
 for(i=0;i<RED_WORDS;i++){
  actual=red_read(l,&s->report,s->base+RED_OFF_X+4*i);s->report.rel.checked++;
  if(actual!=rel_reference(s->target,ROP_PATTERN,s->a[i],s->b[i],s->d[i])){
   rel_mismatch(&s->report.rel,RED_OFF_X+4*i);return re_fault(s,ROP_MISMATCH);
  }
  if(out)out[i]=actual;
 }
 s->snapshots++;return 0;
}
/* End-of-session verification. Always inspect guards and inputs;
 * C/X may be stale if updated without a new run, and are then skipped. */
static RopWord hub_value(unsigned h,RopWord a,RopWord b)
{
 return ((h&1)?~a&~b:0)|((h&2)?~a&b:0)|((h&4)?a&~b:0)|((h&8)?a&b:0);
}
static int re_verify(struct fifo_link *l,struct red_epoch *s)
{
 unsigned i,idx;RopWord expected;int e;
 if(!s->active||s->faulted)return ROP_BAD_RANGE;
 e=re_wait(l,s);if(e)return e;
 for(i=0;i<RED_SCRATCH;i+=4){
  idx=(i%ROP_PAGE)/4;
  if(i>=RED_OFF_X&&i<RED_OFF_X+ROP_PAGE){
   if(!s->ready)continue;
   expected=rel_reference(s->target,ROP_PATTERN,s->a[idx],s->b[idx],s->d[idx]);
  }else if(i>=RED_OFF_C&&i<RED_OFF_C+ROP_PAGE){
   if(!s->c_valid)continue;
   expected=hub_value(s->bank/17,s->a[idx],s->b[idx]);
  }else if(i>=RED_OFF_D&&i<RED_OFF_D+ROP_PAGE)expected=s->d[idx];
  else if(i>=RED_OFF_B&&i<RED_OFF_B+ROP_PAGE)expected=s->b[idx];
  else if(i>=RED_OFF_A&&i<RED_OFF_A+ROP_PAGE)expected=s->a[idx];
  else expected=red_seed(i,0);
  s->report.rel.checked++;
  if(red_read(l,&s->report,s->base+i)!=expected){
   rel_mismatch(&s->report.rel,i);return re_fault(s,ROP_MISMATCH);
  }
 }
 return 0;
}
static int re_close(struct fifo_link *l,struct red_epoch *s)
{
 unsigned i;struct red_report *r=&s->report;int e;
 if(!s->active)return ROP_BAD_RANGE;
 if(s->faulted)return DELTA_FAULT;
 e=re_verify(l,s);if(e)return e;
 rel_reg(l,&r->rel,R_CMD,ROP_NOP);e=re_wait(l,s);if(e)return e;
 for(i=0;i<RED_SCRATCH;i+=4)red_write(l,r,s->base+i,s->backup[i/4]);
 for(i=0;i<RED_SCRATCH;i+=4)if(red_read(l,r,s->base+i)!=s->backup[i/4])
  return re_fault(s,ROP_RESTORE);
 r->rel.restored=1;r->rel.verified=1;
 s->active=s->ready=s->c_valid=0;s->backup=0;return 0;
}
#endif
