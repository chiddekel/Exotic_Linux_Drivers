/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "local_model.h"
#include "stream_model.h"
static struct local_model m;
static struct local_scene s;
static struct stream_model independent;
static struct resident_scene ref;
static Scene scene,next;static Frame frame;
static struct stream_work work,refwork;
static RopWord backup[ATLAS_MAX_BYTES/4],orig[ATLAS_MAX_BYTES/4],refbackup[STREAM_SCRATCH/4];
static Word out[PIXELS];
static struct rop_io io={&m,lm_read,lm_write,lm_vread,lm_vwrite,lm_idle};
static struct fifo_link l={&io,0};
static struct rop_io ri={&independent,sm_read,sm_write,sm_vread,sm_vwrite,sm_idle};
static struct fifo_link rl={&ri,0};
static void fresh(void)
{
 unsigned i;memset(&m,0,sizeof(m));memset(&s,0,sizeof(s));
 for(i=0;i<ATLAS_MAX_BYTES/4;i++)m.vram[i]=i*79u+333u;
 memcpy(orig,m.vram,sizeof(orig));
}
static void compare_frame(int snapshot)
{
 unsigned i,idx;RopWord d,w;
 for(i=0;i<VRAM_FRAME_BYTES;i+=4){
  idx=((i/LS_PITCH)%ROP_HEIGHT)*ROP_PITCH+(i%LS_PITCH)%ROP_PITCH;
  d=independent.vram[(STREAM_TARGET+i)/4];
  assert(m.vram[(LS_INPUT+i)/4]==d);
  w=rel_reference(red_demo.target,ROP_PATTERN,rel_data(RED_OFF_A+idx),rel_data(RED_OFF_B+idx),d);
  assert(m.vram[(LS_OUTPUT+i)/4]==w);
  if(snapshot){
   assert(out[i/2]==stream_rgb565((Word)(w&0x7fff)));
   assert(out[i/2+1]==stream_rgb565((Word)((w>>16)&0x7fff)));
  }
 }
}
static struct fifo_stats baseline;
static unsigned base_rect;
static struct fifo_stats fused;
static unsigned fused_rect;
static void benchmark(unsigned limit,int all_snapshots,unsigned direct,unsigned drain,unsigned budget)
{
 unsigned frames=0,writes,rds;struct stream_report r,rr;
 FILE *f=fopen("SCENE.PTK","rb");assert(f);
 fresh();memset(&scene,0,sizeof(scene));memset(&ref,0,sizeof(ref));memset(&independent,0,sizeof(independent));
 m.direct=direct;m.drain=drain;
 if(direct==3)assert(!atlas_select(budget,&m.atlas));
 assert(!ls_open_budget(&l,&s,LOCAL_BASE,DELTA_ALL,backup,direct,budget));
 assert(!rs_open(&rl,&ref,MODEL_BASE,DELTA_ALL,refbackup));
 assert(ls_snapshot(&l,&s,out)==ROP_BAD_RANGE);
 while(frames<limit&&fread(&frame.h,1,8,f)==8){
  assert(frame.h.n<=1024&&fread(frame.r,12,frame.h.n,f)==frame.h.n);
  assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
  writes=m.writes;rds=m.reads;
  assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&r));
  assert(m.writes==writes&&m.reads-rds==(ls_extent(&s)-2*VRAM_FRAME_BYTES-3*ls_bank_bytes(&s)-(direct?0:ROP_PAGE))/4);
  assert(!rs_render(&rl,&ref,&scene,&refwork,frame.h.sky,&rr)&&r.submitted==rr.submitted);
  frames++;
  if(all_snapshots||frames==limit)assert(!ls_snapshot(&l,&s,out));
  compare_frame(all_snapshots||frames==limit);
 }
 fclose(f);
 assert(frames==limit&&s.frames==frames&&s.tiles==(direct==3?s.atlas.tiles:40)*frames&&s.c_builds==1);
 assert(s.rop.triggers==(direct?1+direct_blits(&direct_demo,direct==3?s.atlas.tiles:40):201)*frames+2&&s.rop.triggers==m.blits);
 assert(m.qcount==0&&m.submitted_blits==m.blits);
 assert(s.frame_write==0&&s.frame_read==2*VRAM_FRAME_BYTES*s.snapshots);
 assert(!ls_close(&l,&s,backup)&&!memcmp(orig,m.vram,sizeof(orig)));
 assert(!rs_close(&rl,&ref,refbackup));
 assert(s.aperture_read==4*m.reads&&s.aperture_write==4*m.writes&&s.rop.writes+s.tri.writes==m.mmio);
 assert(m.status_reads==s.rop.polls+s.tri.polls);
 if(direct==1&&limit==33&&!all_snapshots){baseline=s.rop;base_rect=s.rop_rect_bytes;}
 if(direct==2){
  assert(s.grouped_blits==80*frames&&s.phase_fences==2*frames&&m.peak<=FIFO_DEPTH&&m.peak>6);
  if(limit==33&&!all_snapshots){
   assert(s.rop.fences<baseline.fences&&s.rop.polls<baseline.polls&&s.rop.writes==baseline.writes);
   assert(s.rop_rect_bytes==base_rect);fused=s.rop;fused_rect=s.rop_rect_bytes;
  }
 }
 if(direct==3){
  assert(s.grouped_blits==2*s.atlas.tiles*frames&&s.phase_fences==2*frames&&m.peak<=FIFO_DEPTH);
  assert(ls_extent(&s)<=budget*1024u);
  if(limit==33&&!all_snapshots&&budget>336){
   assert(s.rop.triggers<fused.triggers&&s.rop.writes<fused.writes&&s.rop.polls<fused.polls);
   assert(s.rop_rect_bytes==fused_rect+2*(s.atlas.bank-ROP_PAGE));
  }
 }
 printf("%s %u frames %u tiles %u pixels: C=%u ROP=%u ROP_MMIO=%u TRI_MMIO=%u snapshots=%u frame_read=%u CPU_read=%u CPU_write=%u guard_words=%u fences=%u polls=%u waits=%u busy_grants=%u grouped=%u phase_fences=%u rect_bytes=%u peak=%u drain=%u tile=%ux%u scratch=%u budget=%u score=%u\n",
   direct==3?"Atlas":direct==2?"Fused":direct?"Direct":"Local",frames,s.tiles,frames*PIXELS,s.c_builds,m.blits,s.rop.writes,s.tri.writes,s.snapshots,s.frame_read,s.aperture_read,s.aperture_write,s.guards_checked,s.rop.fences,s.rop.polls,s.rop.waits,s.rop.busy_grants,s.grouped_blits,s.phase_fences,s.rop_rect_bytes,m.peak,drain,ls_tw(&s),ls_th(&s),ls_extent(&s)/1024u,budget,s.atlas.score);
}
int main(void)
{
 struct stream_report r;struct ls_shadow sh={~0u,~0u,~0u,~0u,256,0};
 unsigned before,skips[]={1,2,3,4,5,6,7,8,198,203},i;
 assert(LS_SIZE==340u*1024u&&ls_valid_base(LOCAL_BASE));
 assert(!ls_valid_base(ROP_CAP-LS_SIZE+ROP_PAGE));
 benchmark(1,1,0,4,0);benchmark(33,0,0,4,0);benchmark(33,1,0,4,0);
 benchmark(1,1,1,4,0);benchmark(33,0,1,4,0);benchmark(33,1,1,4,0);
 benchmark(1,1,2,1,0);benchmark(1,1,2,16,0);benchmark(33,0,2,4,0);benchmark(33,1,2,4,0);
 {struct atlas_plan p,q;unsigned k,w,h,prev=~0u;
 assert(atlas_select(335,&p)&&atlas_select(745,&p));
 assert(atlas_candidate(63,32,&p)&&atlas_candidate(64,31,&p));
 for(k=336;k<=744;k++){
  assert(!atlas_select(k,&p)&&p.bytes<=k*1024u&&p.score<=prev);
  prev=p.score;
  for(w=64;w<=320;w+=64)for(h=32;h<=240;h+=32)
   if(!atlas_candidate(w,h,&q)&&q.bytes<=k*1024u)assert(p.score<=q.score);
 }
 assert(!atlas_select(384,&p)&&p.bytes==384u*1024u&&p.tiles==8);
 assert(!ls_valid_extent(ROP_CAP-p.bytes+ROP_PAGE,p.bytes));
 }
 benchmark(1,1,3,1,336);benchmark(1,1,3,16,372);
 benchmark(33,0,3,4,384);benchmark(33,1,3,4,384);
 benchmark(1,1,3,4,420);benchmark(1,1,3,4,444);benchmark(1,1,3,4,512);benchmark(1,1,3,4,744);
 {struct direct_plan bad=direct_demo;assert(!direct_verify(&direct_demo));bad.init=0x6a;assert(direct_verify(&bad));bad=direct_demo;bad.target^=1;assert(direct_verify(&bad));}
 assert(LS_DIRECT_SIZE==336u*1024u);
 /* scene from the final frame remains valid. Skip individual blits
  * including first/last tile and bottom edge; output mismatch is
  * caught by explicit snapshot (or source C by close). */
 for(i=0;i<sizeof(skips)/sizeof(skips[0]);i++){
  fresh();assert(!ls_open(&l,&s,LOCAL_BASE,DELTA_ALL,backup));m.skip=skips[i];
  assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&r));
  /* Clear omission can produce a self-consistent but wrong input;
   * test independent model detects this separately. */
  if(skips[i]==1){assert(m.vram[LS_INPUT/4]!=(RopWord)stream_rgb555(frame.h.sky)*65537u);continue;}
  if(!ls_snapshot(&l,&s,out))assert(ls_close(&l,&s,backup)==ROP_MISMATCH);
  assert(s.faulted&&ls_close(&l,&s,backup)==DELTA_FAULT);
 }
 fresh();assert(!ls_open(&l,&s,LOCAL_BASE,DELTA_ALL,backup));m.timeout=4;
 before=m.writes;assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_TIMEOUT&&s.faulted);
 assert(ls_close(&l,&s,backup)==DELTA_FAULT&&m.writes==before);
 fresh();assert(!ls_open(&l,&s,LOCAL_BASE,DELTA_ALL,backup));m.guard_fault=4;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_MISMATCH&&s.faulted);
 fresh();assert(!ls_open(&l,&s,LOCAL_BASE,DELTA_ALL,backup));before=m.mmio;
 assert(ls_blit(&l,&s,&sh,LS_INPUT,LS_INPUT,LS_PITCH,LS_PITCH,64,32,0xcc)==ROP_BAD_RANGE&&m.mmio==before);
 {unsigned ds[]={4,5,44,45,84};
 for(i=0;i<sizeof(ds)/sizeof(ds[0]);i++){
  fresh();m.direct=1;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,1));m.skip=ds[i];
  assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&r));
  assert(ls_snapshot(&l,&s,out)==ROP_MISMATCH&&s.faulted);
 }}
 fresh();m.direct=1;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,1));m.timeout=4;
 before=m.writes;assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_TIMEOUT&&s.faulted);
 assert(ls_close(&l,&s,backup)==DELTA_FAULT&&m.writes==before);
 fresh();m.direct=1;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,1));m.guard_fault=4;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_MISMATCH&&s.faulted);
 fresh();m.direct=1;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,1));before=m.mmio;
 assert(ls_blit(&l,&s,&sh,LS_INPUT,LS_OUTPUT,LS_PITCH,LS_PITCH,64,32,0x0c)==ROP_BAD_RANGE&&m.mmio==before);
 fresh();m.direct=1;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,1));before=m.mmio;
 assert(ls_blit(&l,&s,&sh,LS_INPUT,LS_X,LS_PITCH,ROP_PITCH,64,32,0xcc)==ROP_BAD_RANGE&&m.mmio==before);
 /* Faults while FIFO contains unexecuted register writes. */
 fresh();m.direct=2;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,2));
 m.stall_at=7;before=m.writes;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_TIMEOUT&&s.faulted&&m.qcount);
 assert(ls_snapshot(&l,&s,out)==ROP_BAD_RANGE&&ls_close(&l,&s,backup)==DELTA_FAULT&&m.writes==before);
 before=m.mmio;assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_BAD_RANGE&&m.mmio==before);
 {unsigned status[]={~0u,17u<<8,4u};
 for(i=0;i<3;i++){
  fresh();m.direct=2;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,2));
  m.bad_at=7;m.bad_status=status[i];before=m.writes;
  assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==FIFO_STATUS_ERROR&&s.faulted&&m.qcount);
  assert(ls_close(&l,&s,backup)==DELTA_FAULT&&m.writes==before);
 }}
 {unsigned ds[]={5,44,45,84};
 for(i=0;i<4;i++){
  fresh();m.direct=2;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,2));m.skip=ds[i];
  assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&r));
  assert(ls_snapshot(&l,&s,out)==ROP_MISMATCH&&s.faulted);
 }}
 fresh();m.direct=2;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,2));m.guard_fault=7;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_MISMATCH&&s.faulted);
 fresh();m.direct=2;assert(!ls_open_mode(&l,&s,LOCAL_BASE,DELTA_ALL,backup,2));before=m.mmio;
 assert(ls_blit_mode(&l,&s,&sh,LS_B,LS_OUTPUT+8,ROP_PITCH,LS_PITCH,64,32,0x66,1)==ROP_BAD_RANGE&&m.mmio==before);
 fresh();m.direct=3;assert(!atlas_select(384,&m.atlas));
 assert(!ls_open_budget(&l,&s,LOCAL_BASE,DELTA_ALL,backup,3,384));
 m.skip=5;assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&r));
 assert(ls_snapshot(&l,&s,out)==ROP_MISMATCH&&s.faulted);
 fresh();m.direct=3;assert(!atlas_select(384,&m.atlas));
 assert(!ls_open_budget(&l,&s,LOCAL_BASE,DELTA_ALL,backup,3,384));
 m.stall_at=7;before=m.writes;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_TIMEOUT&&s.faulted&&m.qcount);
 assert(ls_close(&l,&s,backup)==DELTA_FAULT&&m.writes==before);
 fresh();m.direct=3;assert(!atlas_select(384,&m.atlas));
 assert(!ls_open_budget(&l,&s,LOCAL_BASE,DELTA_ALL,backup,3,384));
 before=m.mmio;
 assert(ls_blit_mode(&l,&s,&sh,ls_b(&s),LS_OUTPUT+8,ls_tw(&s)*2,LS_PITCH,ls_tw(&s),ls_th(&s),0x66,1)==ROP_BAD_RANGE&&m.mmio==before);
 fresh();m.direct=3;assert(!atlas_select(384,&m.atlas));
 assert(ls_open_budget(&l,&s,ROP_CAP-m.atlas.bytes+ROP_PAGE,DELTA_ALL,backup,3,384)==ROP_BAD_RANGE&&!m.writes);
 assert(!ls_open_budget(&l,&s,LOCAL_BASE,DELTA_ALL,backup,3,384));
 m.vram[ls_end_bank(&s)/4]^=1;before=m.writes;
 assert(ls_close(&l,&s,backup)==ROP_MISMATCH&&s.faulted&&m.writes==before);
 fresh();m.direct=3;assert(!atlas_select(384,&m.atlas));
 assert(!ls_open_budget(&l,&s,LOCAL_BASE,DELTA_ALL,backup,3,384));
 m.vram[(LS_A+ls_bank_bytes(&s)-4)/4]^=1;before=m.writes;
 assert(ls_close(&l,&s,backup)==ROP_MISMATCH&&s.faulted&&m.writes==before);
 puts("Local/direct/fused/atlas FIFO stride, partial bottom tiles, snapshots, missing blits, timeout, guard and overlap PASS");return 0;
}
