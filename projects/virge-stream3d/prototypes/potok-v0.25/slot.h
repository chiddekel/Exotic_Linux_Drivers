#ifndef POTOK_SLOT_H
#define POTOK_SLOT_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "redundant_plan.h"
/* Private diagnostic, one derived source per program. */
static int slot_verify(const struct red_plan *p,unsigned build)
{
 unsigned i,j,a,b,v[4],acc,table=0;
 if(build==0x66)return red_verify(p);
 if((build!=0x88&&build!=0xee)||!p||p->profile!=RED_ISA||
    p->mask!=15||!p->count||p->count>ISA_MAX)return -1;
 for(j=0;j<p->count;j++)
  if(p->step[j].source>=4||p->step[j].code!=p->step[0].code||
     !red_allowed(RED_ISA,p->step[j].code))return -1;
 for(i=0;i<16;i++){
  v[0]=a=i>>2&1;v[1]=b=i>>1&1;v[2]=acc=i&1;
  v[3]=build==0x88?(a&b):(a|b);
  for(j=0;j<p->count;j++)
   acc=(p->step[j].code>>((i>>3)*4+2*v[p->step[j].source]+acc))&1;
  table|=acc<<i;
 }
 return table==p->target?0:-1;
}
static const struct red_plan slot_and={RED_ISA,15,0x6a6a,1,{{0x66,RED_C}}};
static const struct red_plan slot_or={RED_ISA,15,0x5656,1,{{0x66,RED_C}}};
#endif
