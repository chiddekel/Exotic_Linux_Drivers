/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <assert.h>
#include "dualcompile.h"
#include "relcompile.h"
#include "dual_hw.h"
#include "dual_plans.h"
#define BASE 0x180000u
struct model { RopWord regs[0x10000/4],vram[DUAL_SCRATCH/4];
 unsigned writes,blits,batch,mode,cpu_reads,cpu_writes,read_at_first,write_at_first; };
static struct model m;
static struct rel_search single;
static RopWord rd(void *ctx,unsigned reg)
{
 struct model *q=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){q->batch=0;if(q->mode==3&&q->blits)return 0;if(q->mode==6&&q->blits)return ~0u;return 0x3000u;}
 return q->regs[reg/4];
}
static RopWord vr(void *ctx,unsigned off)
{ struct model *q=ctx;assert(off>=BASE&&off<BASE+DUAL_SCRATCH&&!(off&3));q->cpu_reads++;return q->vram[(off-BASE)/4]; }
static void vw(void *ctx,unsigned off,RopWord val)
{ struct model *q=ctx;assert(off>=BASE&&off<BASE+DUAL_SCRATCH&&!(off&3));q->cpu_writes++;q->vram[(off-BASE)/4]=val; }
static void wr(void *ctx,unsigned off,RopWord val)
{
 struct model *q=ctx;unsigned i,bit,k,src,dst,code;RopWord p,a,d,out;
 q->regs[off/4]=val;q->writes++;assert(++q->batch<=16);
 if(off!=R_DXY)return;
 src=q->regs[R_SRC/4];dst=q->regs[R_DST/4];
 assert(val==0&&q->regs[R_SXY/4]==0&&src!=dst);
 assert(src>=BASE+ROP_PAGE&&src<=BASE+DUAL_Y&&!(src%ROP_PAGE));
 assert(dst==BASE+DUAL_X||dst==BASE+DUAL_Y);
 assert(q->regs[R_SIZE/4]==((63u<<16)|32u)&&q->regs[R_STRIDE/4]==((128u<<16)|128u));
 assert((q->regs[R_CMD/4]&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 if(!q->blits){q->read_at_first=q->cpu_reads;q->write_at_first=q->cpu_writes;}
 else assert(q->cpu_reads==q->read_at_first&&q->cpu_writes==q->write_at_first);
 code=(q->regs[R_CMD/4]>>17)&255;p=q->regs[R_FG/4];q->blits++;
 if(q->mode==1&&q->blits==1)return;
 for(i=0;i<ROP_PAGE;i+=4){
  a=q->vram[(src-BASE+i)/4];d=q->vram[(dst-BASE+i)/4];out=0;
  for(bit=0;bit<32;bit++){
   k=(((p>>bit)&1)<<2)|(((a>>bit)&1)<<1)|((d>>bit)&1);
   out|=((code>>k)&1u)<<bit;
  }
  q->vram[(dst-BASE+i)/4]=out;
 }
 if(q->blits==1&&q->mode==2)q->vram[0]^=1;
 if(q->blits==1&&q->mode==4)q->vram[REL_A/4]^=1;
 if(q->blits==1&&q->mode==5)q->vram[DUAL_Y/4]^=1;
}
static int idle(void *ctx){(void)ctx;return 0;}
static void reset(unsigned mode)
{ unsigned i;memset(&m,0,sizeof(m));m.mode=mode;for(i=0;i<DUAL_SCRATCH/4;i++)m.vram[i]=i*79+333; }
int main(void)
{
 struct dual_search s;struct dual_plan p,invalid;struct dual_report r;
 static RopWord backup[DUAL_SCRATCH/4],orig[DUAL_SCRATCH/4];
 struct rop_io io={&m,rd,wr,vr,vw,idle};struct fifo_link l={&io,0};
 unsigned i,j,k,h,n,one,novel,depth,profile,next;
 struct dual_step a;
 for(profile=REL_FIXED;profile<=REL_LIBRARY;profile++){
  depth=profile==REL_FIXED?16:5;
  assert(!dual_search_run(&s,profile,depth,DUAL_CAP)&&s.complete);
  assert(!rel_search_all(&single,profile));one=novel=0;
  for(i=0;i<REL_STATES;i++){
   if(single.distance[i]!=REL_UNREACHABLE&&single.distance[i]<=depth){
    one++;assert(s.first_x[i]!=DUAL_NONE&&s.node[s.first_x[i]].depth<=single.distance[i]);
   }
   if(s.first_x[i]!=DUAL_NONE&&single.distance[i]==REL_UNREACHABLE)novel++;
  }
  n=profile==REL_FIXED?1:sizeof(rel_codes);
  for(i=0;i<s.count;i++){
   assert(!dual_plan_at(&s,i,&p)&&p.target==s.node[i].state&&p.count==s.node[i].depth);
   assert(s.node[s.first_x[p.target&65535u]].depth<=p.count);
   if(p.count==depth)continue;
   for(j=0;j<n;j++)for(k=0;k<2;k++)for(h=0;h<4;h++){
    if(h==k+2)continue;
    a=(struct dual_step){rel_codes[j],h,k};next=dual_next(p.target,a);
    next=s.slot[dual_slot(&s,next)];assert(next&&s.node[next-1].depth<=p.count+1);
   }
  }
  printf("Dual profile %u depth %u: pairs=%u distinct X=%u, single X=%u, novel vs single unlimited=%u\n",profile,depth,s.count,s.distinct,one,novel);
  if(profile==REL_FIXED)assert(s.count==48&&s.distinct==8);
  else {
   assert(s.count==306830&&s.distinct==9884);
   assert(single.distance[0xeca0]==REL_UNREACHABLE);
   assert(!dual_plan_at(&s,s.first_x[0xeca0],&p)&&p.count==3&&p.target==dual_demo_plan.target);
  }
  dual_free(&s);
 }
 assert(!dual_search_run(&s,REL_LIBRARY,5,10)&&!s.complete&&s.count==10);dual_free(&s);
 assert(!dual_verify(&dual_demo_plan));
 reset(0);memcpy(orig,m.vram,sizeof(orig));
 assert(!dual_experiment(&l,BASE,&dual_demo_plan,backup,&r));
 assert(r.rel.verified&&r.rel.restored&&r.rel.coverage==65535&&r.rel.checked==DUAL_SCRATCH/4);
 assert(r.rel.fifo.triggers==3&&r.rel.fifo.writes==dual_writes(&dual_demo_plan)&&r.rel.fifo.writes==20);
 assert(r.dst_writes==2&&!memcmp(orig,m.vram,sizeof(orig)));
 printf("Dual plan: %u blits, %u MMIO writes, %u destinations, %u words checked; no intermediate CPU VRAM access\n",r.rel.fifo.triggers,r.rel.fifo.writes,r.dst_writes,r.rel.checked);
 for(i=1;i<=6;i++){
  reset(i);assert(dual_experiment(&l,BASE,&dual_demo_plan,backup,&r)==(i==3?ROP_TIMEOUT:i==6?FIFO_STATUS_ERROR:ROP_MISMATCH));
  assert(!r.rel.verified&&r.rel.restored==(i!=3&&i!=6));
  if(r.rel.restored)assert(!memcmp(orig,m.vram,sizeof(orig)));
  else assert(m.cpu_writes==DUAL_SCRATCH/4);
 }
 reset(0);invalid=dual_demo_plan;invalid.step[0].src=3;
 assert(dual_experiment(&l,BASE,&invalid,backup,&r)==ROP_BAD_RANGE&&!m.writes&&!m.cpu_writes);
 invalid=dual_demo_plan;invalid.step[0].dst=2;assert(dual_verify(&invalid));
 invalid=dual_demo_plan;invalid.target^=1;assert(dual_verify(&invalid));
 invalid=dual_demo_plan;invalid.count=DUAL_MAX_STEPS+1;assert(dual_verify(&invalid));
 invalid=dual_demo_plan;invalid.profile=REL_FULL;assert(dual_verify(&invalid));
 assert(dual_experiment(&l,ROP_CAP-REL_SCRATCH,&dual_demo_plan,backup,&r)==ROP_BAD_RANGE&&!m.writes);
 puts("Dual plan proof, BFS closure through budget, faults, both banks, immutable sources, guards and restore PASS");
 return 0;
}
