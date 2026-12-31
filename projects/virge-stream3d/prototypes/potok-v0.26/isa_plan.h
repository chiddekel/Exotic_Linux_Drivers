#ifndef POTOK_ISA_PLAN_H
#define POTOK_ISA_PLAN_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "redundant_plan.h"
/* The catalog calls A^B X. The physical backend calls it C and
 * reserves X for the mutable accumulator. */
static int isa_decode(unsigned target,const unsigned char bytes[5],struct red_plan *out)
{
 static const unsigned char code[]={0x16,0x61,0x66};
 static const unsigned char source[]={RED_A,RED_B,RED_C,RED_D};
 struct red_plan p={0};
 unsigned i,t;
 if(!bytes||!out||target>=REL_STATES)return ROP_BAD_RANGE;
 p.profile=RED_ISA;p.mask=15;p.target=target;
 for(i=0;i<10;i++){
  t=(bytes[i/2]>>(4*(i%2)))&15;
  if(!t)continue;
  if(t>12||p.count!=i||i>=ISA_MAX)return ROP_BAD_RANGE;
  p.step[i].code=code[(t-1)/4];p.step[i].source=source[(t-1)%4];p.count++;
 }
 if(red_verify(&p))return ROP_BAD_RANGE;
 *out=p;return 0;
}
#endif
