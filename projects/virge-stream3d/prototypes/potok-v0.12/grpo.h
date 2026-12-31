/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef POTOK_GRPO_H
#define POTOK_GRPO_H
#include <stdlib.h>
#include <string.h>
#include "rrs.h"
/* Host only. Checkpoints fix both banks. A prefix is distinguished by
 * its last command (including SRC/DST) and the number of blits used. */
#define GP_OPS (6u*sizeof(rel_codes))
#define GP_COLD GP_OPS
#define GP_INF 999u
struct gp_cell { unsigned cost; struct rrs_epoch epoch; };
struct gp_layer { struct gp_cell cell[DUAL_MAX_STEPS+1][GP_OPS+1]; };
struct gp_entry { unsigned cost,last; };
struct gp_work {
 struct gp_layer layer[2],*prev,*next;
 struct gp_entry entry[DUAL_MAX_STEPS+1][GP_OPS];
 struct dual_step op[GP_OPS];
 struct rrs_phase path;
 unsigned phase,n,depth,budget;
};
static unsigned gp_delta(struct gp_work *w,unsigned a,unsigned b)
{
 struct dual_step x,y;
 if(a==GP_COLD)return 4;
 x=w->op[a];y=w->op[b];
 return 1+(x.src!=y.src)+(x.dst!=y.dst)+(x.code!=y.code);
}
/* Fold incoming histories once per possible first operation. */
static void gp_prepare(struct gp_work *w)
{
 unsigned b,i,j,c;
 for(b=0;b<=w->budget;b++){
  for(i=0;i<=GP_OPS;i++)w->next->cell[b][i].cost=GP_INF;
  for(j=0;j<w->n;j++){
   struct gp_entry *e=&w->entry[b][j];
   e->cost=GP_INF;
   for(i=0;i<=GP_OPS;i++){
    c=w->prev->cell[b][i].cost+gp_delta(w,i,j);
    if(c<e->cost){e->cost=c;e->last=i;}
   }
  }
 }
}
static void gp_walk(struct gp_work *w,RopWord state,unsigned len,unsigned first,unsigned last,unsigned internal)
{
 unsigned i,b,c;RopWord next;
 if(state==w->path.target){
  /* A cycle after reaching the checkpoint only adds triggers. Direct
   * register changes to the next command cost at most the detour. */
  w->path.count=len;
  for(b=0;b+len<=w->budget;b++){
   struct gp_entry *e=&w->entry[b][first];
   struct gp_cell *out=&w->next->cell[b+len][last];
   c=e->cost+internal;
   if(c>=out->cost)continue;
   out->cost=c;out->epoch=w->prev->cell[b][e->last].epoch;
   out->epoch.phase[w->phase]=w->path;
  }
  return;
 }
 if(len>=w->depth||len>=w->budget)return;
 for(i=0;i<w->n;i++){
  next=dual_next(state,w->op[i]);
  if(next==state)continue;
  w->path.step[len]=w->op[i];
  gp_walk(w,next,len+1,len?first:i,i,internal+(len?gp_delta(w,last,i):0));
 }
}
static int gp_build(struct rrs_epoch *out,unsigned profile,const RopWord *targets,
                    unsigned count,unsigned depth,unsigned budget)
{
 struct gp_work *w;struct gp_cell *cell;struct gp_layer *tmp;
 unsigned i,j,k,b,best=GP_INF;RopWord state=DUAL_INITIAL;
 if(!out||!targets||!count||count>RRS_PHASES||depth>RRS_DEPTH||budget>DUAL_MAX_STEPS||
    (profile!=REL_FIXED&&profile!=REL_LIBRARY))return -1;
 w=calloc(1,sizeof(*w));if(!w)return -2;
 w->prev=&w->layer[0];w->next=&w->layer[1];w->depth=depth;w->budget=budget;
 for(i=0;i<(profile==REL_FIXED?1:sizeof(rel_codes));i++)
  for(j=0;j<2;j++)for(k=0;k<4;k++)if(k!=j+2)
   w->op[w->n++]=(struct dual_step){rel_codes[i],k,j};
 for(b=0;b<=budget;b++)for(i=0;i<=GP_OPS;i++)w->prev->cell[b][i].cost=GP_INF;
 cell=&w->prev->cell[0][GP_COLD];cell->cost=RRS_SETUP;
 cell->epoch.profile=profile;cell->epoch.count=count;
 for(j=0;j<count;j++){
  if(state==targets[j]){
   for(b=0;b<=budget;b++)for(i=0;i<=GP_OPS;i++)
    w->prev->cell[b][i].epoch.phase[j]=(struct rrs_phase){.target=state};
   continue;
  }
  w->phase=j;w->path.target=targets[j];gp_prepare(w);
  gp_walk(w,state,0,0,0,0);state=targets[j];
  tmp=w->prev;w->prev=w->next;w->next=tmp;
 }
 for(b=0;b<=budget;b++)for(i=0;i<=GP_OPS;i++){
  cell=&w->prev->cell[b][i];
  if(cell->cost<best){best=cell->cost;*out=cell->epoch;}
 }
 free(w);
 if(best==GP_INF)return -1;
 return rrs_verify(out)||rrs_epoch_cost(out,0)!=best?-3:0;
}
#endif
