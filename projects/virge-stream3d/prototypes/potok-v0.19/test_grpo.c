/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "grpo.h"
#include "grpo_plans.h"
#include "rrscompile.h"
#include "rrs_plans.h"
#include "grpo_tile.h"
#include "test_dual_model.h"
#include "stream_model.h"
/* Independent exhaustive oracle for two fixed-code phases. Includes
 * self-loops and detours, even after reaching a valid checkpoint. */
static unsigned oracle(const RopWord *t,unsigned phase,unsigned depth,unsigned left,
                       RopWord state,struct rrs_shadow sh)
{
 unsigned j,k,c,best=~0u,v;struct dual_step a;struct rrs_shadow next;
 if(phase==2)return 0;
 if(state==t[phase])best=oracle(t,phase+1,0,left,state,sh);
 if(depth==2||!left)return best;
 for(j=0;j<2;j++)for(k=0;k<4;k++)if(k!=j+2){
  a=(struct dual_step){0x6a,k,j};next=(struct rrs_shadow){0x6a,k,j};
  c=1+(sh.code!=0x6a)+(sh.src!=k)+(sh.dst!=j);
  v=oracle(t,phase,depth+1,left-1,dual_next(state,a),next);
  if(v!=~0u&&v+c<best)best=v+c;
 }
 return best;
}
static void compare(void)
{
 unsigned i,j,b,v,cases=0;struct rrs_epoch e;RopWord t[2];
 static const RopWord states[]={REL_D,0x5aaa,0x66aa,0x96aa,0xf000aaaau,0xcc00aaaau,0xf00096aau,0x1234};
 for(i=0;i<8;i++)for(j=0;j<8;j++)for(b=0;b<=4;b++){
  t[0]=states[i];t[1]=states[j];v=oracle(t,0,0,b,DUAL_INITIAL,rrs_cold());
  if(v==~0u)assert(gp_build(&e,REL_FIXED,t,2,2,b)==-1);
  else {assert(!gp_build(&e,REL_FIXED,t,2,2,b));assert(rrs_epoch_cost(&e,0)==9+v);}
  cases++;
 }
 printf("GRPO exhaustive fixed-code comparisons: %u PASS\n",cases);
}
static void scene_tile(void)
{
 static struct stream_model model;
 static Scene scene,next;static Frame frame;static struct stream_work work;
 static RopWord backup[STREAM_SCRATCH/4],a[1024],b[1024],x[1024],y[1024],orig[1024];
 static Word image[PIXELS];struct stream_report report;
 unsigned i,pos,changed=0;FILE *f=fopen("SCENE.PTK","rb");
 assert(f&&fread(&frame.h,1,8,f)==8&&frame.h.n<=1024);
 assert(fread(frame.r,12,frame.h.n,f)==frame.h.n);fclose(f);
 assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 assert(!sm_render(&model,&scene,&work,frame.h.sky,backup,image,DELTA_ALL,&report));
 assert(report.submitted);
 for(i=0;i<1024;i++){
  pos=(104+i/32)*320+128+2*(i%32);
  x[i]=orig[i]=image[pos]|((RopWord)image[pos+1]<<16);
  a[i]=rel_data(REL_A+i*4);b[i]=rel_data(REL_B+i*4);
 }
 assert(!gp_tile(&grpo_demo,a,b,x,y));
 for(i=0;i<1024;i++){
  assert(x[i]==(orig[i]^(ROP_PATTERN&b[i]))&&y[i]==(ROP_PATTERN&a[i]));
  changed+=orig[i]!=x[i];
 }
 assert(changed);printf("3D model tile: %u triangles, %u changed words, both banks PASS\n",report.submitted,changed);
}
int main(void)
{
 struct rrs_epoch e,g;struct rrs_shadow sh=rrs_cold();struct rrs_search q;
 struct rop_io io={&m,rd,wr,vr,vw,idle};struct fifo_link l={&io,0};
 struct dual_report r;static RopWord backup[DUAL_SCRATCH/4];
 RopWord t[3],state=DUAL_INITIAL;unsigned i;
 compare();g=grpo_demo;
 for(i=0;i<3;i++){
  t[i]=grpo_demo.phase[i].target;
  assert(!rrs_optimize(&q,REL_LIBRARY,4,state,t[i],sh));
  g.phase[i]=q.plan;rrs_phase_cost(&q.plan,&sh);state=t[i];
 }
 assert(!rrs_verify(&g)&&rrs_epoch_cost(&g,0)==19);
 assert(!gp_build(&e,REL_LIBRARY,t,3,4,16)&&rrs_epoch_cost(&e,0)==18);
 assert(gp_build(&e,REL_FIXED,t,3,4,3)==-1);
 assert(gp_build(&e,REL_FULL,t,3,4,16)==-1);
 assert(gp_build(&e,REL_LIBRARY,t,3,5,16)==-1);
 for(i=0;i<3;i++)t[i]=rrs_demo.phase[i].target;
 assert(!gp_build(&e,REL_LIBRARY,t,3,4,16)&&rrs_epoch_cost(&e,0)==20);
 reset(0);assert(!rrs_experiment(&l,BASE,&g,backup,&r)&&m.writes==19);
 reset(0);assert(!rrs_experiment(&l,BASE,&grpo_demo,backup,&r));
 assert(m.writes==18&&m.blits==4&&r.rel.verified&&r.rel.restored);
 reset(3);assert(rrs_experiment(&l,BASE,&grpo_demo,backup,&r)==ROP_TIMEOUT&&!r.rel.restored);
 puts("GRPO vs RRS: 19 -> 18 writes, previous demo 20 -> 20 PASS");
 scene_tile();return 0;
}
