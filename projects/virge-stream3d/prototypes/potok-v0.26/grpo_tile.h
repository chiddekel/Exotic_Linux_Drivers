/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef POTOK_GRPO_TILE_H
#define POTOK_GRPO_TILE_H
#include "rrs_hw.h"
/* Host reference for a 64x32 tile of packed 16-bit pixels. Inputs
 * are separate, contiguous 1024-word pages. Y starts clear. */
static int gp_tile(const struct rrs_epoch *e,const RopWord *a,const RopWord *b,
                   RopWord *x,RopWord *y)
{
 struct dual_plan p;unsigned i,j;RopWord v[4];struct dual_step s;
 if(!a||!b||!x||!y||x==y||a==x||a==y||b==x||b==y||rrs_flatten(e,&p))return -1;
 for(i=0;i<ROP_PAGE/4;i++){
  v[0]=a[i];v[1]=b[i];v[2]=x[i];v[3]=0;
  for(j=0;j<p.count;j++){
   s=p.step[j];v[2+s.dst]=rel_apply(s.code,ROP_PATTERN,v[s.src],v[2+s.dst]);
  }
  x[i]=v[2];y[i]=v[3];
 }
 return 0;
}
#endif
