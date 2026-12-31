#ifndef POTOK_RELATION_H
#define POTOK_RELATION_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Symbolic semantics, shared by offline compiler and bounded executor.
 * Bit index = P:S0:S1:D(initial). Only D changes; P/S0/S1 are immutable. */
#include "rop.h"
#define REL_STATES 65536u
#define REL_MAX_STEPS 32u
#define REL_FIXED 1u
#define REL_LIBRARY 2u
#define REL_FULL 3u
#define REL_P 0xff00u
#define REL_S0 0xf0f0u
#define REL_S1 0xccccu
#define REL_D 0xaaaau
struct rel_step { unsigned char code,source; };
struct rel_plan { unsigned profile,target,count;struct rel_step step[REL_MAX_STEPS]; };
static const unsigned char rel_codes[]={0x6a,0x66,0x5a,0x88,0xa0,0xee,0xfa,0x55,0xcc,0xf0,0x00,0xff};
/* Bit-parallel transition on a truth table (or 32 physical bits). */
static RopWord rel_apply(unsigned code,RopWord p,RopWord s,RopWord d)
{
 RopWord out=0;unsigned i;
 for(i=0;i<8;i++)if(code&(1u<<i))
  out|=(i&4?p:~p)&(i&2?s:~s)&(i&1?d:~d);
 return out;
}
static unsigned rel_transition(unsigned state,struct rel_step a)
{ return rel_apply(a.code,REL_P,a.source?REL_S1:REL_S0,state)&65535u; }
static int rel_allowed(unsigned profile,struct rel_step a)
{
 unsigned i;
 if(a.source>1)return 0;
 if(profile==REL_FIXED)return a.code==0x6a;
 if(profile==REL_FULL)return 1;
 if(profile!=REL_LIBRARY)return 0;
 for(i=0;i<sizeof(rel_codes);i++)if(a.code==rel_codes[i])return 1;
 return 0;
}
/* Independent scalar verification for all 16 inputs. No compiler
 * data structures are trusted by the target executor. */
static int rel_verify(const struct rel_plan *p)
{
 unsigned i,j,pat,s0,s1,d,src,k,result=0;
 if(!p||p->count>REL_MAX_STEPS||p->target>=REL_STATES||
    (p->profile!=REL_FIXED&&p->profile!=REL_LIBRARY&&p->profile!=REL_FULL))return -1;
 for(j=0;j<p->count;j++)if(!rel_allowed(p->profile,p->step[j]))return -1;
 for(i=0;i<16;i++){
  pat=(i>>3)&1;s0=(i>>2)&1;s1=(i>>1)&1;d=i&1;
  for(j=0;j<p->count;j++){
   src=p->step[j].source?s1:s0;k=(pat<<2)|(src<<1)|d;
   d=(p->step[j].code>>k)&1;
  }
  result|=d<<i;
 }
 return result==p->target?0:-1;
}
/* MMIO estimate for current bounded executor, excluding status reads:
 * 10 setup/teardown writes, one trigger per step, change code/source. */
static unsigned rel_plan_writes(const struct rel_plan *p)
{
 unsigned i,c=256,s=2,n=10;
 for(i=0;i<p->count;i++){
  n++;
  if(c!=p->step[i].code){c=p->step[i].code;n++;}
  if(s!=p->step[i].source){s=p->step[i].source;n++;}
 }
 return n;
}
static RopWord rel_reference(unsigned table,RopWord p,RopWord a,RopWord b,RopWord d)
{
 unsigned bit,k;RopWord result=0;
 for(bit=0;bit<32;bit++){
  k=(((p>>bit)&1)<<3)|(((a>>bit)&1)<<2)|(((b>>bit)&1)<<1)|((d>>bit)&1);
  result|=((table>>k)&1u)<<bit;
 }
 return result;
}
#endif
