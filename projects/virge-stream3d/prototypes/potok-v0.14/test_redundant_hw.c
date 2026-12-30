/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <assert.h>
#include "redundant_compile.h"
#include "redundant_hw.h"
#include "redundant_plans.h"
#include "stream_model.h"
#define RB 0x180000u
struct red_model {
 RopWord vram[RED_SCRATCH/4],regs[0x10000/4];
 unsigned writes,blits,batch,reads,uploads,read0,write0,skip,fault;
};
static struct red_model m;
static struct red_search q;
static RopWord read_reg(void *ctx,unsigned reg)
{
 struct red_model *p=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){
  p->batch=0;
  if(p->blits&&p->fault==1)return 0;
  if(p->blits&&p->fault==2)return ~0u;
  return 0x3000u;
 }
 return p->regs[reg/4];
}
static RopWord read_vram(void *ctx,unsigned off)
{
 struct red_model *p=ctx;assert(off>=RB&&off<RB+RED_SCRATCH&&!(off&3));
 p->reads++;return p->vram[(off-RB)/4];
}
static void write_vram(void *ctx,unsigned off,RopWord val)
{
 struct red_model *p=ctx;assert(off>=RB&&off<RB+RED_SCRATCH&&!(off&3));
 p->uploads++;p->vram[(off-RB)/4]=val;
}
static void write_reg(void *ctx,unsigned off,RopWord val)
{
 struct red_model *p=ctx;unsigned src,dst,i,bit,k,c;RopWord a,d,w,pat;
 p->regs[off/4]=val;p->writes++;assert(++p->batch<=16);
 if(off!=R_DXY)return;
 src=p->regs[R_SRC/4];dst=p->regs[R_DST/4];
 assert(val==0&&p->regs[R_SXY/4]==0&&src!=dst);
 assert(src>=RB+RED_OFF_A&&src<=RB+RED_OFF_C&&!(src%ROP_PAGE));
 assert(dst==RB+RED_OFF_C||dst==RB+RED_OFF_X);
 assert(p->regs[R_SIZE/4]==((63u<<16)|32u)&&p->regs[R_STRIDE/4]==((128u<<16)|128u));
 assert((p->regs[R_CMD/4]&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 if(!p->blits){p->read0=p->reads;p->write0=p->uploads;}
 else assert(p->read0==p->reads&&p->write0==p->uploads);
 p->blits++;if(p->skip==p->blits)return;
 c=(p->regs[R_CMD/4]>>17)&255;pat=p->regs[R_FG/4];
 for(i=0;i<ROP_PAGE;i+=4){
  a=p->vram[(src-RB+i)/4];d=p->vram[(dst-RB+i)/4];w=0;
  for(bit=0;bit<32;bit++){
   k=(((pat>>bit)&1)<<2)|(((a>>bit)&1)<<1)|((d>>bit)&1);
   w|=((c>>k)&1u)<<bit;
  }
  p->vram[(dst-RB+i)/4]=w;
 }
 if(p->blits==1&&p->fault==3)p->vram[0]^=1;
 if(p->blits==1&&p->fault==4)p->vram[RED_OFF_D/4]^=1;
}
static int idle(void *ctx){(void)ctx;return 0;}
static void reset(void)
{
 unsigned i;memset(&m,0,sizeof(m));
 for(i=0;i<RED_SCRATCH/4;i++)m.vram[i]=i*79u+333u;
}
static struct rop_io io={&m,read_reg,write_reg,read_vram,write_vram,idle};
static struct fifo_link link={&io,0};
static RopWord backup[RED_SCRATCH/4],orig[RED_SCRATCH/4];
static void scene_test(void)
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
  reset();assert(!red_experiment(&link,RB,&red_demo,backup,tile,out,&r));
  assert(r.rel.verified&&r.rel.restored);
  for(i=0;i<1024;i++){
   w=rel_reference(red_demo.target,ROP_PATTERN,rel_data(RED_OFF_A+i*4),rel_data(RED_OFF_B+i*4),tile[i]);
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
 scene_test();return 0;
}
