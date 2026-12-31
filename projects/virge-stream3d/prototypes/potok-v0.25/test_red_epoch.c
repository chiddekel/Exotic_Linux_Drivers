/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "red_epoch_demo.h"
#include "test_red_model.h"
#include "stream_model.h"
static struct red_epoch s;
static RopWord tile[RED_WORDS],out[RED_WORDS];
static void fresh(void)
{
 reset();m.allow_gaps=1;memset(&s,0,sizeof(s));memcpy(orig,m.vram,sizeof(orig));
}
static void run_checked(const struct red_plan *p)
{
 unsigned rd=m.reads,wr=m.uploads;
 assert(!re_run(&link,&s,p));
 assert(rd==m.reads&&wr==m.uploads);
}
static void counters(void)
{
 assert(s.report.cpu_read_bytes==4*m.reads&&s.report.cpu_write_bytes==4*m.uploads);
 assert(s.report.rel.fifo.writes==m.writes&&s.report.rel.fifo.triggers==m.blits);
}
static void scene_test(unsigned limit)
{
 static struct stream_model sm;static Scene scene,next;static Frame frame;
 static struct stream_work work;static RopWord scene_backup[STREAM_SCRATCH/4];
 static Word image[PIXELS];struct stream_report sr;
 unsigned tx,ty,i,j,pos,w,rows,tiles=0,pixels=0,changed=0,frames=0;
 FILE *f=fopen("SCENE.PTK","rb");
 assert(f);memset(&scene,0,sizeof(scene));memset(&sm,0,sizeof(sm));
 fresh();assert(!re_open(&link,&s,RB,backup));
 while(frames<limit&&fread(&frame.h,1,8,f)==8){
 assert(frame.h.n<=1024&&fread(frame.r,12,frame.h.n,f)==frame.h.n);
 assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 assert(!sm_render(&sm,&scene,&work,frame.h.sky,scene_backup,image,DELTA_ALL,&sr));
 for(ty=0;ty<240;ty+=32)for(tx=0;tx<320;tx+=64){
  rows=240-ty<32?240-ty:32;memset(tile,0,sizeof(tile));
  for(i=0;i<rows;i++)for(j=0;j<32;j++){
   pos=(ty+i)*320+tx+2*j;tile[i*32+j]=image[pos]|((RopWord)image[pos+1]<<16);
  }
  assert(!re_update(&link,&s,0,0,tile));run_checked(&red_demo);
  assert(!re_snapshot(&link,&s,out));
  for(i=0;i<RED_WORDS;i++){
   w=rel_reference(red_demo.target,ROP_PATTERN,rel_data(RED_OFF_A+i*4),rel_data(RED_OFF_B+i*4),tile[i]);
   assert(out[i]==w);
   if(i<rows*32){pixels+=2;changed+=(w&65535u)!=(tile[i]&65535u);changed+=(w>>16)!=(tile[i]>>16);}
  }
  tiles++;
 }
 frames++;
 }
 fclose(f);assert(frames==limit&&tiles==40*frames&&pixels==76800*frames&&changed&&s.c_builds==1&&s.runs==tiles);
 assert(!re_close(&link,&s)&&!memcmp(orig,m.vram,sizeof(orig)));counters();
 printf("Scene %u frames %u tiles %u pixels: C builds=%u X resets=%u reused=%u blits=%u MMIO=%u read=%u write=%u changed_words=%u\n",
   frames,tiles,pixels,s.c_builds,s.x_resets,s.reuses,m.blits,m.writes,s.report.cpu_read_bytes,s.report.cpu_write_bytes,s.changed_words);
 assert(m.blits<240*frames&&m.writes<1160*frames&&s.report.cpu_read_bytes<4587520*frames&&s.report.cpu_write_bytes<2293760*frames);
}
int main(void)
{
 unsigned i,before;struct red_plan bad=red_demo;
 fresh();assert(!re_demo(&link,&s,RB,backup,tile));
 assert(s.report.rel.restored&&s.report.rel.verified&&!memcmp(orig,m.vram,sizeof(orig)));
 assert(s.runs==5&&s.reuses==1&&s.c_builds==2&&s.x_resets==4&&s.snapshots==3&&s.changed_words==32);
 counters();
 printf("Session: runs=%u reuse=%u C builds=%u X resets=%u blits=%u MMIO=%u read=%u write=%u\n",
  s.runs,s.reuses,s.c_builds,s.x_resets,m.blits,m.writes,s.report.cpu_read_bytes,s.report.cpu_write_bytes);
 fresh();assert(!re_open(&link,&s,RB,backup));run_checked(&red_demo);
 before=m.writes;
 assert(!re_update(&link,&s,0,0,s.d));run_checked(&red_demo);assert(m.writes==before&&s.reuses==1);
 for(i=0;i<RED_WORDS;i++)tile[i]=s.b[i]^(i==5?1u:0u);
 before=m.uploads;assert(!re_update(&link,&s,0,tile,0));assert(m.uploads==before+1&&!s.c_valid&&!s.ready);
 assert(re_snapshot(&link,&s,out)==ROP_BAD_RANGE);run_checked(&red_demo);assert(s.c_builds==2);
 assert(!re_snapshot(&link,&s,out)&&!re_close(&link,&s));counters();
 fresh();assert(!re_open(&link,&s,RB,backup));bad.profile=REL_FULL;before=m.writes;
 assert(re_run(&link,&s,&bad)==ROP_BAD_RANGE&&m.writes==before&&!s.faulted);
 assert(!re_close(&link,&s));
 /* Any missing blit detectable at checkpoint or end-of-session. */
 for(i=1;i<=6;i++){
  fresh();assert(!re_open(&link,&s,RB,backup));m.skip=i;run_checked(&red_demo);
  if(!re_snapshot(&link,&s,0))assert(re_verify(&link,&s)==ROP_MISMATCH);
  assert(s.faulted&&re_close(&link,&s)==DELTA_FAULT);
 }
 fresh();assert(!re_open(&link,&s,RB,backup));m.fault=1;
 assert(re_run(&link,&s,&red_demo)==ROP_TIMEOUT&&s.faulted);
 before=m.uploads;assert(re_close(&link,&s)==DELTA_FAULT&&m.uploads==before);
 fresh();assert(!re_open(&link,&s,RB,backup));m.fault=2;
 assert(re_run(&link,&s,&red_demo)==FIFO_STATUS_ERROR&&s.faulted);
 fresh();assert(!re_open(&link,&s,RB,backup));m.fault=3;run_checked(&red_demo);
 assert(re_close(&link,&s)==ROP_MISMATCH&&s.faulted);
 fresh();assert(!re_open(&link,&s,RB,backup));m.fault=4;run_checked(&red_demo);
 assert(re_close(&link,&s)==ROP_MISMATCH&&s.faulted);
 /* Lost aperture write: last-word fence detects immediately; an
  * earlier lost write is detected by full close verification. */
 fresh();assert(!re_open(&link,&s,RB,backup));memcpy(tile,s.d,sizeof(tile));tile[0]^=1;
 m.drop_upload=m.uploads+1;
 assert(re_update(&link,&s,0,0,tile)==ROP_MISMATCH&&s.faulted);
 fresh();assert(!re_open(&link,&s,RB,backup));memcpy(tile,s.d,sizeof(tile));tile[0]^=1;tile[1]^=1;
 m.drop_upload=m.uploads+1;
 assert(!re_update(&link,&s,0,0,tile));assert(re_close(&link,&s)==ROP_MISMATCH&&s.faulted);
 puts("Resident bank invalidation, no-op update, snapshots, six missing blits, guards, status and restore PASS");
 scene_test(1);scene_test(33);return 0;
}
