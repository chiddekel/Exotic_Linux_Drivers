/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <assert.h>
#include "redundant_compile.h"
#include "redundant_hw.h"
#include "redundant_plans.h"
#include "isa_plan.h"
#include "isa_demo.h"
#include "stream_model.h"
#include "test_red_model.h"
static struct red_search q;
static void scene_test(const struct red_plan *plan)
{
 static struct stream_model sm;static Scene scene,next;static Frame frame;
 static struct stream_work work;static RopWord scene_backup[STREAM_SCRATCH/4],tile[1024],out[1024];
 static Word image[PIXELS];struct stream_report sr;struct red_report r;
 unsigned tx,ty,i,j,pos,w,rows,tiles=0,pixels=0,changed=0,writes=0,reads=0,uploads=0;
 FILE *f=fopen("SCENE.PTK","rb");
 assert(f&&fread(&frame.h,1,8,f)==8&&frame.h.n<=1024);
 assert(fread(frame.r,12,frame.h.n,f)==frame.h.n);fclose(f);
 assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 assert(!sm_render(&sm,&scene,&work,frame.h.sky,scene_backup,image,DELTA_ALL,&sr));
 for(ty=0;ty<240;ty+=32)for(tx=0;tx<320;tx+=64){
  rows=240-ty<32?240-ty:32;memset(tile,0,sizeof(tile));
  for(i=0;i<rows;i++)for(j=0;j<32;j++){
   pos=(ty+i)*320+tx+2*j;tile[i*32+j]=image[pos]|((RopWord)image[pos+1]<<16);
  }
  reset();assert(!red_experiment(&link,RB,plan,backup,tile,out,&r));
  assert(r.rel.verified&&r.rel.restored);
  for(i=0;i<1024;i++){
   w=rel_reference(plan->target,ROP_PATTERN,rel_data(RED_OFF_A+i*4),rel_data(RED_OFF_B+i*4),tile[i]);
   assert(out[i]==w);
   if(i<rows*32){pixels+=2;changed+=(w&65535u)!=(tile[i]&65535u);changed+=(w>>16)!=(tile[i]>>16);}
  }
  tiles++;writes+=r.rel.fifo.writes;reads+=r.cpu_read_bytes;uploads+=r.cpu_write_bytes;
 }
 assert(tiles==40&&pixels==76800&&changed);
 printf("Scene: %u triangles, %u tiles, %u valid pixels, %u changed; diagnostic MMIO=%u read=%u write=%u bytes\n",sr.submitted,tiles,pixels,changed,writes,reads,uploads);
}
int main(void)
{
 struct red_report r;struct red_plan p,bad;
 unsigned i,j,counts[4],masks[]={3,11,7,15};
 for(i=0;i<4;i++){
  assert(!red_search_run(&q,REL_LIBRARY,masks[i]));counts[i]=q.count;
  for(j=0;j<q.count;j++)assert(!red_plan_at(&q,q.queue[j],&p));
 }
 printf("Restricted library reachable: %u %u %u %u\n",counts[0],counts[1],counts[2],counts[3]);
 assert(!red_search_run(&q,REL_FULL,7)&&q.dist[red_demo.target]==255);
 assert(!red_search_run(&q,REL_LIBRARY,15)&&!red_plan_at(&q,red_demo.target,&p)&&p.count==3);
 assert(!red_verify(&red_demo));
 reset();memcpy(orig,m.vram,sizeof(orig));
 assert(!red_experiment(&link,RB,&red_demo,backup,0,0,&r));
 assert(r.rel.verified&&r.rel.restored&&r.rel.coverage==65535&&r.rel.checked==RED_SCRATCH/4);
 assert(r.prep_blits==3&&r.plan_blits==3&&m.blits==6&&r.rel.fifo.writes==m.writes);
 assert(r.rel.fifo.writes==9+r.prep_writes+r.plan_writes);
 assert(r.cpu_read_bytes==4*m.reads&&r.cpu_write_bytes==4*m.uploads&&!memcmp(orig,m.vram,sizeof(orig)));
 printf("Redundant target %04x: prep %u writes, plan %u writes, total %u; CPU read %u B write %u B\n",
   red_demo.target,r.prep_writes,r.plan_writes,r.rel.fifo.writes,r.cpu_read_bytes,r.cpu_write_bytes);
 for(i=1;i<=6;i++){
  reset();m.skip=i;assert(red_experiment(&link,RB,&red_demo,backup,0,0,&r)==ROP_MISMATCH);
  assert(!r.rel.verified&&r.rel.restored&&!memcmp(orig,m.vram,sizeof(orig)));
 }
 for(i=1;i<=4;i++){
  reset();m.fault=i;assert(red_experiment(&link,RB,&red_demo,backup,0,0,&r)==(i==1?ROP_TIMEOUT:i==2?FIFO_STATUS_ERROR:ROP_MISMATCH));
  assert(!r.rel.verified&&r.rel.restored==(i>=3));
  if(i<3)assert(m.uploads==RED_SCRATCH/4);
 }
 reset();bad=red_demo;bad.profile=REL_FULL;
 assert(red_experiment(&link,RB,&bad,backup,0,0,&r)==ROP_BAD_RANGE&&!m.writes&&!m.uploads);
 bad=red_demo;bad.step[0].source=4;assert(red_verify(&bad));
 bad=red_demo;bad.mask=7;assert(red_verify(&bad));
 bad=red_demo;bad.target^=1;assert(red_verify(&bad));
 assert(red_experiment(&link,ROP_CAP-RED_SCRATCH+ROP_PAGE,&red_demo,backup,0,0,&r)==ROP_BAD_RANGE);
 puts("All six missing blits, guard, D corruption, timeout, invalid plans PASS");
 scene_test(&red_demo);assert(!isa_decode(ISA_TARGET,isa_bytes,&p));scene_test(&p);return 0;
}
