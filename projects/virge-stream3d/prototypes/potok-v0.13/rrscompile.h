#ifndef POTOK_RRSCOMPILE_H
#define POTOK_RRSCOMPILE_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "rrs.h"
/* Host only. Exact bounded search, preserving register history.
 * No merge by truth table alone: that would discard warm paths.
 * Positive costs allow pruning when no strictly better plan is possible. */
struct rrs_search {
 RopWord target;
 unsigned profile,limit,best,visited;
 struct rrs_phase plan;
 struct dual_step path[RRS_DEPTH];
};
static void rrs_walk(struct rrs_search *s,RopWord state,struct rrs_shadow shadow,unsigned depth,unsigned cost)
{
 unsigned i,j,k,n,c;struct dual_step a;struct rrs_shadow next;
 s->visited++;
 if(state==s->target){
  if(cost<s->best){s->best=cost;s->plan.count=depth;s->plan.target=state;
   for(i=0;i<depth;i++)s->plan.step[i]=s->path[i];}
  return;
 }
 if(depth==s->limit||cost+1>=s->best)return;
 n=s->profile==REL_FIXED?1:sizeof(rel_codes);
 for(i=0;i<n;i++)for(j=0;j<2;j++)for(k=0;k<4;k++){
  if(k==j+2)continue;
  a=(struct dual_step){rel_codes[i],k,j};next=shadow;c=cost+rrs_step_cost(&next,a);
  if(c>=s->best)continue;
  s->path[depth]=a;rrs_walk(s,dual_next(state,a),next,depth+1,c);
 }
}
static int rrs_optimize(struct rrs_search *s,unsigned profile,unsigned limit,RopWord start,RopWord target,struct rrs_shadow shadow)
{
 *s=(struct rrs_search){0};
 if(limit>RRS_DEPTH||(profile!=REL_FIXED&&profile!=REL_LIBRARY))return -1;
 s->profile=profile;s->limit=limit;s->target=target;s->best=~0u;
 rrs_walk(s,start,shadow,0,0);
 return s->best==~0u?-1:0;
}
#endif
