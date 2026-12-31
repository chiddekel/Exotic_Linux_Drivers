#ifndef POTOK_DUALCOMPILE_H
#define POTOK_DUALCOMPILE_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdlib.h>
#include <string.h>
#include "dual.h"
#define DUAL_CAP (1u<<20)
#define DUAL_HASH (2u*DUAL_CAP)
#define DUAL_NONE (~0u)
struct dual_node { RopWord state; unsigned parent; struct dual_step step; unsigned char depth; };
struct dual_search {
 struct dual_node *node;
 unsigned *slot,*first_x;
 unsigned count,depth,profile,limit,complete,distinct;
};
static unsigned dual_hash(RopWord x)
{
 x^=x>>16;x*=0x7feb352du;x^=x>>15;x*=0x846ca68bu;x^=x>>16;
 return x&(DUAL_HASH-1);
}
static unsigned dual_slot(const struct dual_search *s,RopWord key)
{
 unsigned h=dual_hash(key);
 while(s->slot[h]&&s->node[s->slot[h]-1].state!=key)h=(h+1)&(DUAL_HASH-1);
 return h;
}
static void dual_free(struct dual_search *s)
{ free(s->node);free(s->slot);free(s->first_x);memset(s,0,sizeof(*s)); }
static int dual_search_run(struct dual_search *s,unsigned profile,unsigned depth,unsigned limit)
{
 unsigned i,j,k,h,n,head,code,next,x;
 struct dual_step a;
 memset(s,0,sizeof(*s));
 if((profile!=REL_FIXED&&profile!=REL_LIBRARY)||depth>DUAL_MAX_STEPS||!limit||limit>DUAL_CAP)return -1;
 s->node=malloc(limit*sizeof(*s->node));s->slot=calloc(DUAL_HASH,sizeof(*s->slot));
 s->first_x=malloc(REL_STATES*sizeof(*s->first_x));
 if(!s->node||!s->slot||!s->first_x){dual_free(s);return -1;}
 for(i=0;i<REL_STATES;i++)s->first_x[i]=DUAL_NONE;
 s->profile=profile;s->depth=depth;s->limit=limit;s->complete=1;
 s->node[0]=(struct dual_node){DUAL_INITIAL,DUAL_NONE,{0,0,0},0};
 s->count=1;s->slot[dual_slot(s,DUAL_INITIAL)]=1;s->first_x[REL_D]=0;s->distinct=1;
 n=profile==REL_FIXED?1:sizeof(rel_codes);
 for(head=0;head<s->count;head++){
  if(s->node[head].depth>=depth)break;
  for(i=0;i<n;i++)for(j=0;j<2;j++)for(k=0;k<4;k++){
   if(k==j+2)continue;
   code=rel_codes[i];a=(struct dual_step){code,k,j};
   next=dual_next(s->node[head].state,a);h=dual_slot(s,next);
   if(s->slot[h])continue;
   if(s->count==limit){s->complete=0;return 0;}
   x=next&65535u;
   if(s->first_x[x]==DUAL_NONE){s->first_x[x]=s->count;s->distinct++;}
   s->node[s->count]=(struct dual_node){next,head,a,s->node[head].depth+1};
   s->slot[h]=++s->count;
  }
 }
 return 0;
}
static int dual_plan_at(const struct dual_search *s,unsigned node,struct dual_plan *p)
{
 unsigned i;
 if(node>=s->count)return -1;
 *p=(struct dual_plan){0};p->profile=s->profile;p->target=s->node[node].state;p->count=s->node[node].depth;
 for(i=p->count;i;i--){p->step[i-1]=s->node[node].step;node=s->node[node].parent;}
 return node==0?dual_verify(p):-1;
}
#endif
