#ifndef POTOK_DUAL_H
#define POTOK_DUAL_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "relation.h"
/* Same four inputs as v0.9. Y starts at zero, no fifth independent bit.
 * Source 0=A, 1=B, 2=X, 3=Y. Destination 0=X, 1=Y.
 * Reading own destination as source is deliberately forbidden. */
#define DUAL_MAX_STEPS 16u
#define DUAL_INITIAL REL_D
struct dual_step { unsigned char code,src,dst; };
struct dual_plan { unsigned profile,count; RopWord target; struct dual_step step[DUAL_MAX_STEPS]; };
static int dual_allowed(unsigned profile,struct dual_step a)
{
 return (profile==REL_FIXED||profile==REL_LIBRARY)&&a.dst<2&&a.src<4&&
        a.src!=a.dst+2&&rel_allowed(profile,(struct rel_step){a.code,0});
}
static RopWord dual_next(RopWord state,struct dual_step a)
{
 RopWord v[4],d,t;
 v[0]=REL_S0;v[1]=REL_S1;v[2]=state&65535u;v[3]=state>>16;
 d=v[2+a.dst];t=rel_apply(a.code,REL_P,v[a.src],d)&65535u;
 return a.dst?((state&65535u)|(t<<16)):((state&0xffff0000u)|t);
}
/* Independent scalar verifier, checks BOTH final banks. */
static int dual_verify(const struct dual_plan *p)
{
 unsigned i,j,k,x,y,v[4],d;
 RopWord result=0;
 if(!p||p->count>DUAL_MAX_STEPS||(p->profile!=REL_FIXED&&p->profile!=REL_LIBRARY))return -1;
 for(j=0;j<p->count;j++)if(!dual_allowed(p->profile,p->step[j]))return -1;
 for(i=0;i<16;i++){
  v[0]=(i>>2)&1;v[1]=(i>>1)&1;v[2]=i&1;v[3]=0;
  for(j=0;j<p->count;j++){
   d=p->step[j].dst+2;k=(((i>>3)&1)<<2)|(v[p->step[j].src]<<1)|v[d];
   v[d]=(p->step[j].code>>k)&1;
  }
  x=v[2];y=v[3];result|=(RopWord)x<<i;result|=(RopWord)y<<(i+16);
 }
 return result==p->target?0:-1;
}
static unsigned dual_writes(const struct dual_plan *p)
{
 unsigned i,n=9,c=256,s=4,d=2;
 for(i=0;i<p->count;i++){
  n++;
  if(c!=p->step[i].code){c=p->step[i].code;n++;}
  if(s!=p->step[i].src){s=p->step[i].src;n++;}
  if(d!=p->step[i].dst){d=p->step[i].dst;n++;}
 }
 return n;
}
#endif
