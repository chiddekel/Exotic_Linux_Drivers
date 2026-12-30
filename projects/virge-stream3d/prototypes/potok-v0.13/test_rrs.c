/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "rrscompile.h"
#include "rrs_hw.h"
#include "rrs_plans.h"
#include "dualcompile.h"
#include "test_dual_model.h"
static unsigned phase,at,checkpoints;
static void check_wr(void *ctx,unsigned off,RopWord val)
{
 unsigned i;RopWord a,b,x,expected;
 wr(ctx,off,val);
 if(off!=R_DXY||m.mode)return;
 at++;if(at!=rrs_demo.phase[phase].count)return;
 for(i=0;i<ROP_PAGE;i+=4){
  a=dual_seed(REL_A+i);b=dual_seed(REL_B+i);x=dual_seed(DUAL_X+i);
  expected=rel_reference(rrs_demo.phase[phase].target&65535u,ROP_PATTERN,a,b,x);
  assert(m.vram[(DUAL_X+i)/4]==expected);
  expected=rel_reference(rrs_demo.phase[phase].target>>16,ROP_PATTERN,a,b,x);
  assert(m.vram[(DUAL_Y+i)/4]==expected);
 }
 phase++;at=0;checkpoints++;
}
/* Independent exhaustive enumeration with no pruning, depth 3; verify
 * optimizer on several starting states, warm and cold register shadows. */
static unsigned brute(RopWord state,RopWord target,unsigned depth,unsigned profile,struct rrs_shadow sh)
{
 unsigned i,j,k,n,best=~0u,c,v;struct dual_step a;struct rrs_shadow next;
 if(state==target)return 0;
 if(!depth)return ~0u;
 n=profile==REL_FIXED?1:sizeof(rel_codes);
 for(i=0;i<n;i++)for(j=0;j<2;j++)for(k=0;k<4;k++){
  if(k==j+2)continue;
  a=(struct dual_step){rel_codes[i],k,j};next=sh;
  c=1+(sh.code!=a.code)+(sh.src!=a.src)+(sh.dst!=a.dst);
  next.code=a.code;next.src=a.src;next.dst=a.dst;
  v=brute(dual_next(state,a),target,depth-1,profile,next);
  if(v!=~0u&&v+c<best)best=v+c;
 }
 return best;
}
int main(void)
{
 struct dual_search ds;struct dual_plan p;struct rrs_search q;struct rrs_epoch bad;
 struct dual_report r;struct rrs_shadow sh=rrs_cold();RopWord state=DUAL_INITIAL;
 static RopWord backup[DUAL_SCRATCH/4],orig[DUAL_SCRATCH/4];
 struct rop_io io={&m,rd,check_wr,vr,vw,idle};struct fifo_link l={&io,0};
 unsigned i,j,n,baseline;int c;
 assert(!rrs_verify(&rrs_demo)&&!rrs_flatten(&rrs_demo,&p));
 assert(p.count==5&&dual_writes(&p)==20);
 assert(rrs_epoch_cost(&rrs_demo,0)==20&&rrs_epoch_cost(&rrs_demo,1)==43);
 assert(!dual_search_run(&ds,REL_LIBRARY,3,DUAL_CAP)&&ds.complete);
 n=ds.slot[dual_slot(&ds,rrs_demo.phase[0].target)];assert(n&&!dual_plan_at(&ds,n-1,&p));
 baseline=dual_writes(&p)-RRS_SETUP;assert(baseline==9&&p.count==3);dual_free(&ds);
 for(i=0;i<rrs_demo.count;i++){
  assert(!rrs_optimize(&q,REL_LIBRARY,RRS_DEPTH,state,rrs_demo.phase[i].target,sh));
  assert(q.best==brute(state,rrs_demo.phase[i].target,3,REL_LIBRARY,sh));
  assert(q.best==rrs_phase_cost(&rrs_demo.phase[i],&sh));
  state=rrs_demo.phase[i].target;
 }
 assert(!rrs_optimize(&q,REL_FIXED,0,state,state,sh)&&q.best==0);
 assert(rrs_optimize(&q,REL_FIXED,0,state,DUAL_INITIAL,sh));
 assert(rrs_optimize(&q,REL_FULL,3,state,DUAL_INITIAL,sh));
 printf("Scheduler first phase: BFS %u -> %u variable writes; epoch cold 43 -> warm 20\n",baseline,8u);
 reset(0);phase=at=checkpoints=0;memcpy(orig,m.vram,sizeof(orig));
 assert(!rrs_experiment(&l,BASE,&rrs_demo,backup,&r));
 assert(r.rel.fifo.writes==20&&r.rel.fifo.triggers==5&&r.rel.code_writes==1);
 assert(r.rel.verified&&r.rel.restored&&checkpoints==3&&!memcmp(orig,m.vram,sizeof(orig)));
 for(i=1;i<=6;i++){
  reset(i);phase=at=checkpoints=0;
  /* Each single fault tested; source/guard and Y faults survive final verification. */
  c=rrs_experiment(&l,BASE,&rrs_demo,backup,&r);
  assert(c==(i==3?ROP_TIMEOUT:i==6?FIFO_STATUS_ERROR:ROP_MISMATCH));
  assert(!r.rel.verified&&r.rel.restored==(i!=3&&i!=6));
 }
 reset(0);bad=rrs_demo;bad.phase[0].target^=1;
 assert(rrs_experiment(&l,BASE,&bad,backup,&r)==ROP_BAD_RANGE&&!m.writes&&!m.cpu_writes);
 bad=rrs_demo;bad.phase[0].count=RRS_DEPTH+1;assert(rrs_verify(&bad));
 bad=rrs_demo;bad.count=RRS_PHASES+1;assert(rrs_verify(&bad));
 bad=rrs_demo;bad.phase[0].step[0].src=2;assert(rrs_verify(&bad));
 /* Valid checkpoints can still exceed flattened executor budget. */
 bad=(struct rrs_epoch){0};bad.profile=REL_FIXED;bad.count=RRS_PHASES;
 for(i=0;i<bad.count;i++){bad.phase[i].target=DUAL_INITIAL;bad.phase[i].count=4;for(j=0;j<4;j++)bad.phase[i].step[j]=(struct dual_step){0x6a,0,0};}
 assert(!rrs_verify(&bad)&&rrs_flatten(&bad,&p));
 puts("RRS proof, warm register shadow, three model checkpoints, guarded final state, faults and bounds PASS");
 return 0;
}
