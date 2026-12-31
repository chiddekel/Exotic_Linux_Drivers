#ifndef POTOK_RELCOMPILE_H
#define POTOK_RELCOMPILE_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Host only. Breadth-first search over ALL 65536 symbolic states for
 * a finite primitive set. A state is exactly the current D function.
 * No 86Box or hardware measurements are involved. */
#include "relation.h"
#define REL_UNREACHABLE 65535u
struct rel_search {
 unsigned short prev[REL_STATES],distance[REL_STATES],queue[REL_STATES];
 unsigned char opcode[REL_STATES],src[REL_STATES];
 unsigned reached,maxdepth,profile;
};
static int rel_search_all(struct rel_search *s,unsigned profile)
{
 unsigned i,head=0,tail=0,state,next,n,j,code;
 struct rel_step a;
 if(profile!=REL_FIXED&&profile!=REL_LIBRARY&&profile!=REL_FULL)return -1;
 s->profile=profile;s->maxdepth=0;s->reached=0;
 for(i=0;i<REL_STATES;i++)s->distance[i]=REL_UNREACHABLE;
 s->distance[REL_D]=0;s->prev[REL_D]=REL_D;s->queue[tail++]=REL_D;
 n=profile==REL_FIXED?1:profile==REL_FULL?256:sizeof(rel_codes);
 while(head<tail){
  state=s->queue[head++];
  for(i=0;i<n;i++){
   code=profile==REL_FULL?i:rel_codes[i];
   for(j=0;j<2;j++){
    a=(struct rel_step){code,j};next=rel_transition(state,a);
    if(s->distance[next]!=REL_UNREACHABLE)continue;
    s->distance[next]=(unsigned short)(s->distance[state]+1);
    s->prev[next]=(unsigned short)state;s->opcode[next]=(unsigned char)code;s->src[next]=(unsigned char)j;
    s->queue[tail++]=(unsigned short)next;
    if(s->distance[next]>s->maxdepth)s->maxdepth=s->distance[next];
   }
  }
 }
 s->reached=tail;return 0;
}
static int rel_make_plan(const struct rel_search *s,unsigned target,struct rel_plan *p)
{
 unsigned i,state;
 if(target>=REL_STATES||s->distance[target]==REL_UNREACHABLE||
    s->distance[target]>REL_MAX_STEPS)return -1;
 *p=(struct rel_plan){0};p->profile=s->profile;p->target=target;p->count=s->distance[target];
 state=target;
 for(i=p->count;i>0;i--){
  p->step[i-1]=(struct rel_step){s->opcode[state],(unsigned)s->src[state]};
  state=s->prev[state];
 }
 return state==REL_D?rel_verify(p):-1;
}
#endif
