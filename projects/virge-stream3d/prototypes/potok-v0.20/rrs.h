#ifndef POTOK_RRS_H
#define POTOK_RRS_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "dual.h"
#define RRS_DEPTH 4u
#define RRS_PHASES 8u
#define RRS_SETUP 9u
struct rrs_shadow { unsigned code,src,dst; };
struct rrs_phase { RopWord target; unsigned count; struct dual_step step[RRS_DEPTH]; };
struct rrs_epoch { unsigned profile,count; struct rrs_phase phase[RRS_PHASES]; };
static struct rrs_shadow rrs_cold(void)
{ return (struct rrs_shadow){256,4,2}; }
static unsigned rrs_step_cost(struct rrs_shadow *s,struct dual_step a)
{
 unsigned n=1+(s->code!=a.code)+(s->src!=a.src)+(s->dst!=a.dst);
 *s=(struct rrs_shadow){a.code,a.src,a.dst};return n;
}
static unsigned rrs_phase_cost(const struct rrs_phase *p,struct rrs_shadow *s)
{ unsigned j,n=0;for(j=0;j<p->count;j++)n+=rrs_step_cost(s,p->step[j]);return n; }
static unsigned rrs_epoch_cost(const struct rrs_epoch *e,int cold)
{
 struct rrs_shadow s=rrs_cold();unsigned i,n=cold?0:RRS_SETUP;
 for(i=0;i<e->count;i++){if(cold){s=rrs_cold();n+=RRS_SETUP;}n+=rrs_phase_cost(&e->phase[i],&s);}
 return n;
}
/* Independent scalar verification of every phase from the initial
 * symbolic state. Intermediate checkpoints must match both banks. */
static int rrs_verify(const struct rrs_epoch *e)
{
 unsigned i,j,k,d,bit,v[4];RopWord result[RRS_PHASES]={0};struct dual_step a;
 if(!e||!e->count||e->count>RRS_PHASES||(e->profile!=REL_FIXED&&e->profile!=REL_LIBRARY))return -1;
 for(i=0;i<e->count;i++){
  if(e->phase[i].count>RRS_DEPTH)return -1;
  for(j=0;j<e->phase[i].count;j++)if(!dual_allowed(e->profile,e->phase[i].step[j]))return -1;
 }
 for(bit=0;bit<16;bit++){
  v[0]=(bit>>2)&1;v[1]=(bit>>1)&1;v[2]=bit&1;v[3]=0;
  for(i=0;i<e->count;i++){
   for(j=0;j<e->phase[i].count;j++){
    a=e->phase[i].step[j];d=a.dst+2;k=(((bit>>3)&1)<<2)|(v[a.src]<<1)|v[d];v[d]=(a.code>>k)&1;
   }
   result[i]|=(RopWord)v[2]<<bit;result[i]|=(RopWord)v[3]<<(bit+16);
  }
 }
 for(i=0;i<e->count;i++)if(result[i]!=e->phase[i].target)return -1;
 return 0;
}
#endif
