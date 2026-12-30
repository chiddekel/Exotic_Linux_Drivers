#ifndef POTOK_DIRECT_PLAN_H
#define POTOK_DIRECT_PLAN_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "redundant_plan.h"
/* The first full-frame operation must ignore OLD destination.
 * 0x0C (S AND NOT P) is a narrowly added fused initialization,
 * not authorization for the whole 256-code profile on target. */
struct direct_plan { unsigned target,init,count; struct red_step step[RED_MAX]; };
static int direct_verify(const struct direct_plan *p)
{
 unsigned i,j,k,old,x,v[4],pat;
 if(!p||p->target>=REL_STATES||p->count>RED_MAX||(p->init!=0xcc&&p->init!=0x0c))return -1;
 for(j=0;j<p->count;j++)if(p->step[j].source>=4||!red_allowed(REL_LIBRARY,p->step[j].code))return -1;
 for(old=0;old<2;old++)for(i=0;i<16;i++){
  pat=(i>>3)&1;v[0]=(i>>2)&1;v[1]=(i>>1)&1;v[2]=i&1;v[3]=v[0]^v[1];
  k=(pat<<2)|(v[2]<<1)|old;x=(p->init>>k)&1;
  for(j=0;j<p->count;j++){
   k=(pat<<2)|(v[p->step[j].source]<<1)|x;x=(p->step[j].code>>k)&1;
  }
  if(x!=((p->target>>i)&1))return -1;
 }
 return 0;
}
static unsigned direct_blits(const struct direct_plan *p,unsigned tiles)
{
 unsigned i,n=1;
 for(i=0;i<p->count;i++)n+=p->step[i].source==RED_D?1:tiles;
 return n;
}
#endif
