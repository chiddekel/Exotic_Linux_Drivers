#ifndef POTOK_RRS_HW_H
#define POTOK_RRS_HW_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "rrs.h"
#include "dual_hw.h"
/* Verify every logical checkpoint, then flatten a bounded epoch to one
 * hardware transaction. Existing dual executor retains SRC/DST/ROP and
 * fences each blit; it checks final banks, guards, sources and restore.
 * Intermediate states are logical guarantees, not hardware readbacks. */
static int rrs_flatten(const struct rrs_epoch *e,struct dual_plan *p)
{
 unsigned i,j;
 if(rrs_verify(e))return -1;
 *p=(struct dual_plan){0};p->profile=e->profile;
 for(i=0;i<e->count;i++){
  if(e->phase[i].count>DUAL_MAX_STEPS-p->count)return -1;
  for(j=0;j<e->phase[i].count;j++)p->step[p->count++]=e->phase[i].step[j];
  p->target=e->phase[i].target;
 }
 return dual_verify(p);
}
static int rrs_experiment(struct fifo_link *l,unsigned base,const struct rrs_epoch *e,
                          RopWord *backup,struct dual_report *report)
{
 struct dual_plan p;
 *report=(struct dual_report){0};
 if(rrs_flatten(e,&p))return ROP_BAD_RANGE;
 return dual_experiment(l,base,&p,backup,report);
}
#endif
