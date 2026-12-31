/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <assert.h>
#include "dualcompile.h"
#include "relcompile.h"
#include "dual_hw.h"
#include "dual_plans.h"
#include "test_dual_model.h"
static struct rel_search single;
int main(void)
{
 struct dual_search s;struct dual_plan p,invalid;struct dual_report r;
 static RopWord backup[DUAL_SCRATCH/4],orig[DUAL_SCRATCH/4];
 struct rop_io io={&m,rd,wr,vr,vw,idle};struct fifo_link l={&io,0};
 unsigned i,j,k,h,n,one,novel,depth,profile,next;
 struct dual_step a;
 for(profile=REL_FIXED;profile<=REL_LIBRARY;profile++){
  depth=profile==REL_FIXED?16:5;
  assert(!dual_search_run(&s,profile,depth,DUAL_CAP)&&s.complete);
  assert(!rel_search_all(&single,profile));one=novel=0;
  for(i=0;i<REL_STATES;i++){
   if(single.distance[i]!=REL_UNREACHABLE&&single.distance[i]<=depth){
    one++;assert(s.first_x[i]!=DUAL_NONE&&s.node[s.first_x[i]].depth<=single.distance[i]);
   }
   if(s.first_x[i]!=DUAL_NONE&&single.distance[i]==REL_UNREACHABLE)novel++;
  }
  n=profile==REL_FIXED?1:sizeof(rel_codes);
  for(i=0;i<s.count;i++){
   assert(!dual_plan_at(&s,i,&p)&&p.target==s.node[i].state&&p.count==s.node[i].depth);
   assert(s.node[s.first_x[p.target&65535u]].depth<=p.count);
   if(p.count==depth)continue;
   for(j=0;j<n;j++)for(k=0;k<2;k++)for(h=0;h<4;h++){
    if(h==k+2)continue;
    a=(struct dual_step){rel_codes[j],h,k};next=dual_next(p.target,a);
    next=s.slot[dual_slot(&s,next)];assert(next&&s.node[next-1].depth<=p.count+1);
   }
  }
  printf("Dual profile %u depth %u: pairs=%u distinct X=%u, single X=%u, novel vs single unlimited=%u\n",profile,depth,s.count,s.distinct,one,novel);
  if(profile==REL_FIXED)assert(s.count==48&&s.distinct==8);
  else {
   assert(s.count==306830&&s.distinct==9884);
   assert(single.distance[0xeca0]==REL_UNREACHABLE);
   assert(!dual_plan_at(&s,s.first_x[0xeca0],&p)&&p.count==3&&p.target==dual_demo_plan.target);
  }
  dual_free(&s);
 }
 assert(!dual_search_run(&s,REL_LIBRARY,5,10)&&!s.complete&&s.count==10);dual_free(&s);
 assert(!dual_verify(&dual_demo_plan));
 reset(0);memcpy(orig,m.vram,sizeof(orig));
 assert(!dual_experiment(&l,BASE,&dual_demo_plan,backup,&r));
 assert(r.rel.verified&&r.rel.restored&&r.rel.coverage==65535&&r.rel.checked==DUAL_SCRATCH/4);
 assert(r.rel.fifo.triggers==3&&r.rel.fifo.writes==dual_writes(&dual_demo_plan)&&r.rel.fifo.writes==20);
 assert(r.dst_writes==2&&!memcmp(orig,m.vram,sizeof(orig)));
 printf("Dual plan: %u blits, %u MMIO writes, %u destinations, %u words checked; no intermediate CPU VRAM access\n",r.rel.fifo.triggers,r.rel.fifo.writes,r.dst_writes,r.rel.checked);
 for(i=1;i<=6;i++){
  reset(i);assert(dual_experiment(&l,BASE,&dual_demo_plan,backup,&r)==(i==3?ROP_TIMEOUT:i==6?FIFO_STATUS_ERROR:ROP_MISMATCH));
  assert(!r.rel.verified&&r.rel.restored==(i!=3&&i!=6));
  if(r.rel.restored)assert(!memcmp(orig,m.vram,sizeof(orig)));
  else assert(m.cpu_writes==DUAL_SCRATCH/4);
 }
 reset(0);invalid=dual_demo_plan;invalid.step[0].src=3;
 assert(dual_experiment(&l,BASE,&invalid,backup,&r)==ROP_BAD_RANGE&&!m.writes&&!m.cpu_writes);
 invalid=dual_demo_plan;invalid.step[0].dst=2;assert(dual_verify(&invalid));
 invalid=dual_demo_plan;invalid.target^=1;assert(dual_verify(&invalid));
 invalid=dual_demo_plan;invalid.count=DUAL_MAX_STEPS+1;assert(dual_verify(&invalid));
 invalid=dual_demo_plan;invalid.profile=REL_FULL;assert(dual_verify(&invalid));
 assert(dual_experiment(&l,ROP_CAP-REL_SCRATCH,&dual_demo_plan,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 puts("Dual plan proof, BFS closure through budget, faults, both banks, immutable sources, guards and restore PASS");
 return 0;
}
