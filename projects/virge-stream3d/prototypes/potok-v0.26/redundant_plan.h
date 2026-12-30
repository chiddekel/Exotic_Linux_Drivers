#ifndef POTOK_REDUNDANT_PLAN_H
#define POTOK_REDUNDANT_PLAN_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "relation.h"
#define RED_MAX 5u
#define RED_ISA 4u
#define ISA_MAX 9u
enum { RED_A,RED_B,RED_D,RED_C };
struct red_step { unsigned char code,source; };
struct red_plan { unsigned profile,mask,target,count; struct red_step step[ISA_MAX]; };
static const unsigned red_sources[]={REL_S0,REL_S1,REL_D,REL_S0^REL_S1};
static int red_allowed(unsigned profile,unsigned code)
{ return profile==RED_ISA?(code==0x16||code==0x61||code==0x66):profile==REL_FULL||rel_allowed(profile,(struct rel_step){code,0}); }
/* Independent scalar verification over four independent bits. C is
 * derived, D is frozen even while the accumulator X changes. */
static int red_verify(const struct red_plan *p)
{
 unsigned i,j,k,v[4],x,r=0;
 if(!p||!p->mask||p->mask>15||p->target>=REL_STATES||p->count>(p->profile==RED_ISA?ISA_MAX:RED_MAX)||
    (p->profile!=REL_FIXED&&p->profile!=REL_LIBRARY&&p->profile!=REL_FULL&&p->profile!=RED_ISA))return -1;
 for(j=0;j<p->count;j++)if(p->step[j].source>=4||
    !(p->mask&(1u<<p->step[j].source))||!red_allowed(p->profile,p->step[j].code))return -1;
 for(i=0;i<16;i++){
  v[0]=(i>>2)&1;v[1]=(i>>1)&1;v[2]=i&1;v[3]=v[0]^v[1];x=v[2];
  for(j=0;j<p->count;j++){
   k=(((i>>3)&1)<<2)|(v[p->step[j].source]<<1)|x;
   x=(p->step[j].code>>k)&1;
  }
  r|=x<<i;
 }
 return r==p->target?0:-1;
}
#endif
