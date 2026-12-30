/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "relcompile.h"
#include "rel_hw.h"
#include "rel_plans.h"
#define BASE 0x180000u
struct model { RopWord regs[0x10000/4],vram[REL_SCRATCH/4];
 unsigned writes,blits,batch,mode; };
static struct model m;
static struct rel_search search;
static RopWord rd(void *ctx,unsigned reg)
{
 struct model *q=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){q->batch=0;if(q->mode==3&&q->blits)return 0;return 0x3000u;}
 return q->regs[reg/4];
}
static RopWord vr(void *ctx,unsigned off)
{ struct model *q=ctx;assert(off>=BASE&&off<BASE+REL_SCRATCH&&!(off&3));return q->vram[(off-BASE)/4]; }
static void vw(void *ctx,unsigned off,RopWord val)
{ struct model *q=ctx;assert(off>=BASE&&off<BASE+REL_SCRATCH&&!(off&3));q->vram[(off-BASE)/4]=val; }
static void wr(void *ctx,unsigned off,RopWord val)
{
 struct model *q=ctx;unsigned i,bit,k,src,code;RopWord p,a,d,out;
 q->regs[off/4]=val;q->writes++;assert(++q->batch<=16);
 if(off!=R_DXY)return;
 assert(val==0&&q->regs[R_DST/4]==BASE+REL_OUT&&q->regs[R_SXY/4]==0);
 assert(q->regs[R_SIZE/4]==((63u<<16)|32u)&&q->regs[R_STRIDE/4]==((128u<<16)|128u));
 assert((q->regs[R_CMD/4]&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 src=q->regs[R_SRC/4];assert(src==BASE+REL_A||src==BASE+REL_B);
 code=(q->regs[R_CMD/4]>>17)&255;p=q->regs[R_FG/4];
 q->blits++;
 if(q->mode==1)return;
 for(i=0;i<ROP_PAGE;i+=4){
  a=vr(q,src+i);d=vr(q,BASE+REL_OUT+i);out=0;
  for(bit=0;bit<32;bit++){
   k=(((p>>bit)&1)<<2)|(((a>>bit)&1)<<1)|((d>>bit)&1);
   out|=((code>>k)&1u)<<bit;
  }
  vw(q,BASE+REL_OUT+i,out);
 }
 if(q->mode==2&&q->blits==1)q->vram[0]^=1;
 if(q->mode==4&&q->blits==1)q->vram[REL_A/4]^=1;
}
static int idle(void *ctx){(void)ctx;return 0;}
static void reset(unsigned mode)
{
 unsigned i;memset(&m,0,sizeof(m));m.mode=mode;
 for(i=0;i<REL_SCRATCH/4;i++)m.vram[i]=i*79+333;
}
int main(void)
{
 static RopWord backup[REL_SCRATCH/4],orig[REL_SCRATCH/4];
 struct rel_report r;
 struct rel_plan p,invalid;
 struct rop_io io={&m,rd,wr,vr,vw,idle};
 struct fifo_link l={&io,0};
 unsigned i,j,k,profile,next,count,unreachable,deep;
 struct rel_step a;
 for(profile=REL_FIXED;profile<=REL_FULL;profile++){
  assert(!rel_search_all(&search,profile));count=0;unreachable=0;deep=0;
  for(i=0;i<REL_STATES;i++){
   if(search.distance[i]==REL_UNREACHABLE){unreachable++;continue;}
   assert(!rel_make_plan(&search,i,&p)&&!rel_verify(&p)&&p.count==search.distance[i]);
   if(p.count>deep)deep=p.count;
   /* Closure plus distance inequalities: every edge leads to a known
    * state whose recorded distance is <= one more than its source. */
   for(j=0;j<(profile==REL_FIXED?1:profile==REL_FULL?256:sizeof(rel_codes));j++)for(k=0;k<2;k++){
    a=(struct rel_step){profile==REL_FULL?j:rel_codes[j],k};next=rel_transition(i,a);
    assert(search.distance[next]!=REL_UNREACHABLE&&search.distance[next]<=search.distance[i]+1);
   }
   count++;
  }
  assert(count==search.reached&&count+unreachable==REL_STATES&&deep==search.maxdepth);
  printf("Compiler profile %u: reachable=%u unreachable=%u max shortest path=%u\n",profile,count,unreachable,deep);
 }
 assert(!rel_verify(&rel_fixed_plan)&&!rel_verify(&rel_library_plan)&&!rel_verify(&rel_composite_plan));
 assert(rel_composite_plan.target==0x5ca0&&rel_composite_plan.count==4);
 assert(!rel_search_all(&search,REL_FULL)&&!rel_make_plan(&search,rel_composite_plan.target,&p)&&p.count==3);
 assert(rel_fixed_plan.count==2&&rel_library_plan.count==2);
 assert(!rel_search_all(&search,REL_FIXED)&&rel_make_plan(&search,rel_library_plan.target,&p));
 reset(0);memcpy(orig,m.vram,sizeof(orig));
 assert(!rel_experiment(&l,BASE,&rel_fixed_plan,backup,&r));
 assert(r.verified&&r.restored&&r.coverage==0xffff&&r.checked==REL_SCRATCH/4&&r.fifo.triggers==2);
 assert(r.code_writes==1&&r.source_writes==2&&r.fifo.writes==15);
 assert(!memcmp(orig,m.vram,sizeof(orig)));
 printf("Fixed affine relation: %u blits, %u command writes, %u total MMIO writes, %u checked dwords\n",r.fifo.triggers,r.code_writes,r.fifo.writes,r.checked);
 reset(0);
 assert(!rel_experiment(&l,BASE,&rel_library_plan,backup,&r));
 assert(r.verified&&r.restored&&r.code_writes==2&&r.fifo.writes==16);
 assert(!memcmp(orig,m.vram,sizeof(orig)));
 reset(0);
 assert(!rel_experiment(&l,BASE,&rel_composite_plan,backup,&r));
 assert(r.verified&&r.restored&&r.fifo.triggers==4&&r.fifo.writes==rel_plan_writes(&rel_composite_plan));
 assert(!memcmp(orig,m.vram,sizeof(orig)));
 printf("Composite relation 0x5ca0: restricted %u blits / %u writes, full offline 3 blits\n",r.fifo.triggers,r.fifo.writes);
 for(i=1;i<=4;i++){
  reset(i);assert(rel_experiment(&l,BASE,&rel_fixed_plan,backup,&r)==(i==3?ROP_TIMEOUT:ROP_MISMATCH));
  assert(!r.verified&&r.restored==(i!=3));
 }
 reset(0);invalid=rel_fixed_plan;invalid.step[0].source=2;
 assert(rel_experiment(&l,BASE,&invalid,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 invalid=rel_fixed_plan;invalid.profile=REL_FULL;
 assert(rel_experiment(&l,BASE,&invalid,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 invalid=rel_fixed_plan;invalid.target^=1;
 assert(rel_experiment(&l,BASE,&invalid,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 invalid=rel_fixed_plan;invalid.count=REL_MAX_STEPS+1;
 assert(rel_experiment(&l,BASE,&invalid,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 assert(rel_experiment(&l,ROP_CAP-ROP_SCRATCH,&rel_fixed_plan,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 puts("Relation proof, shortest path, immutable operands, guards, missing blit and timeout PASS");
 return 0;
}
