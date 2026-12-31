#ifndef POTOK_REDUNDANT_COMPILE_H
#define POTOK_REDUNDANT_COMPILE_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include <string.h>
#include "redundant_plan.h"
struct red_search {
 unsigned short queue[REL_STATES],parent[REL_STATES];
 unsigned char dist[REL_STATES],code[REL_STATES],source[REL_STATES];
 unsigned count,profile,mask;
};
static int red_search_run(struct red_search *q,unsigned profile,unsigned mask)
{
 unsigned h=0,t=1,f,s,c,n,j,ncodes;
 if(!q||!mask||mask>15||(profile!=REL_FIXED&&profile!=REL_LIBRARY&&profile!=REL_FULL))return -1;
 q->profile=profile;q->mask=mask;
 memset(q->dist,255,sizeof(q->dist));q->queue[0]=REL_D;q->dist[REL_D]=0;
 ncodes=profile==REL_FULL?256:profile==REL_FIXED?1:sizeof(rel_codes);
 while(h<t){
  f=q->queue[h++];if(q->dist[f]==RED_MAX)continue;
  for(s=0;s<4;s++)if(mask&(1u<<s))for(j=0;j<ncodes;j++){
   c=profile==REL_FULL?j:rel_codes[j];
   n=rel_apply(c,REL_P,red_sources[s],f)&65535u;
   if(q->dist[n]!=255)continue;
   q->dist[n]=q->dist[f]+1;q->parent[n]=f;q->code[n]=c;q->source[n]=s;
   q->queue[t++]=n;
  }
 }
 q->count=t;return 0;
}
static int red_plan_at(const struct red_search *q,unsigned n,struct red_plan *p)
{
 unsigned i,f=n;
 if(!q||!p||n>=REL_STATES||q->dist[n]>RED_MAX)return -1;
 *p=(struct red_plan){0};p->profile=q->profile;p->mask=q->mask;p->target=n;p->count=q->dist[n];
 for(i=p->count;i;i--){
  p->step[i-1]=(struct red_step){q->code[f],q->source[f]};f=q->parent[f];
 }
 return f==REL_D?red_verify(p):-1;
}
#endif
