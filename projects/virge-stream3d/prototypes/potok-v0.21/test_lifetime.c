/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "local_model.h"
#include "stream_model.h"
static struct local_model m;
static struct local_scene s;
static struct life_state r;
static struct stream_model independent;
static struct resident_scene ref;
static Scene scene,next;static Frame frame;
static struct stream_work work,refwork;
static RopWord backup[ATLAS_MAX_BYTES/4],orig[ATLAS_MAX_BYTES/4],refbackup[STREAM_SCRATCH/4];
static RopWord wanted[2][LIFE_WORDS],committed[2][LIFE_WORDS];
static Word out[PIXELS];
static struct rop_io io={&m,lm_read,lm_write,lm_vread,lm_vwrite,lm_idle};
static struct fifo_link l={&io,0};
static struct rop_io ri={&independent,sm_read,sm_write,sm_vread,sm_vwrite,sm_idle};
static struct fifo_link rl={&ri,0};
static struct life_batch batch;
static unsigned saved_builds,saved_upload,saved_rop,saved_mmio;
static void fresh(void)
{
 unsigned i,b;
 memset(&m,0,sizeof m);memset(&s,0,sizeof s);
 memset(&scene,0,sizeof scene);memset(&ref,0,sizeof ref);memset(&independent,0,sizeof independent);
 for(i=0;i<ATLAS_MAX_BYTES/4;i++)m.vram[i]=i*79u+333u;
 memcpy(orig,m.vram,sizeof orig);
 m.direct=4;m.drain=4;assert(!atlas_select(384,&m.atlas));
 assert(!ls_open_config(&l,&s,LOCAL_BASE,DELTA_ALL,backup,4,384,&r,ATLAS_DEFAULT_HORIZON));
 for(b=0;b<2;b++)for(i=0;i<LIFE_WORDS;i++)wanted[b][i]=committed[b][i]=rel_data((b?RED_OFF_B:RED_OFF_A)+i*4);
}
static void compare(int snapshot)
{
 unsigned i,idx;RopWord d,w;
 for(i=0;i<VRAM_FRAME_BYTES;i+=4){
  idx=(((i/LS_PITCH)%ROP_HEIGHT)*ROP_PITCH+(i%LS_PITCH)%ROP_PITCH)/4;
  d=independent.vram[(STREAM_TARGET+i)/4];
  assert(m.vram[(LS_INPUT+i)/4]==d);
  w=rel_reference(red_demo.target,ROP_PATTERN,committed[0][idx],committed[1][idx],d);
  assert(m.vram[(LS_OUTPUT+i)/4]==w);
  if(snapshot){assert(out[i/2]==stream_rgb565((Word)(w&0x7fff)));assert(out[i/2+1]==stream_rgb565((Word)((w>>16)&0x7fff)));}
 }
}
static void stage(unsigned eager)
{
 unsigned i,b,writes=m.writes,reads=m.reads,mmio=m.mmio;
 if(batch.flags&LIFE_RESET)for(b=0;b<2;b++)for(i=0;i<LIFE_WORDS;i++)wanted[b][i]=rel_data((b?RED_OFF_B:RED_OFF_A)+i*4);
 for(i=0;i<batch.count;i++)wanted[batch.patch[i].bank][batch.patch[i].word]=batch.patch[i].value;
 if(eager)batch.flags|=LIFE_EVICT_C;
 assert(!ls_stage(&s,&batch)&&m.writes==writes&&m.reads==reads&&m.mmio==mmio);
}
static void set_patch(unsigned n,unsigned b,unsigned i,RopWord val)
{batch.patch[n]=(struct life_patch){b,i,val};}
static void workload(unsigned frame_no,unsigned eager)
{
 unsigned i,j;
 memset(&batch,0,sizeof batch);
 switch(frame_no){
 case 1: /* no-op */
  batch.count=1;set_patch(0,0,9,wanted[0][9]);stage(eager);break;
 case 3: case 10: case 20: /* sparse updates */
  batch.count=1;set_patch(0,1,frame_no,wanted[1][frame_no]^0xffffffffu);stage(eager);break;
 case 5: /* two changed inputs, same XOR relation */
  batch.count=2;set_patch(0,0,2,wanted[0][2]^0x11111111u);set_patch(1,1,2,wanted[1][2]^0x11111111u);stage(eager);break;
 case 7: /* coalesced writes: return to original before render */
  batch.count=1;set_patch(0,0,6,wanted[0][6]^1);stage(eager);
  set_patch(0,0,6,committed[0][6]);stage(eager);break;
 case 13: /* dense changes across batches: 384 unique words */
  for(j=0;j<12;j++){
   batch.count=32;batch.flags=0;for(i=0;i<32;i++)set_patch(i,0,32*j+i,wanted[0][32*j+i]^0xffffffffu);
   stage(eager);
  }break;
 case 16: case 27: batch.flags=LIFE_RESET;stage(eager);break;
 case 24: batch.flags=LIFE_EVICT_C;stage(eager);break;
 default:break;
 }
}
static void benchmark(unsigned eager)
{
 unsigned frames=0,writes,reads,old_upload,old_verify;struct stream_report a,b;FILE *f=fopen("SCENE.PTK","rb");assert(f);
 fresh();assert(!rs_open(&rl,&ref,MODEL_BASE,DELTA_ALL,refbackup));
 while(fread(&frame.h,1,8,f)==8){
  assert(frame.h.n<=1024&&fread(frame.r,12,frame.h.n,f)==frame.h.n);
  workload(frames,eager);
  /* A staged update does not alter a previously committed snapshot. */
  if(frames&&r.pending){assert(!ls_snapshot(&l,&s,out));compare(1);}
  assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
  writes=m.writes;reads=m.reads;old_upload=r.upload_bytes;old_verify=r.verify_bytes;
  assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&a));
  assert(4*(m.writes-writes)==r.upload_bytes-old_upload);
  assert(4*(m.reads-reads)==24u*1024u+r.verify_bytes-old_verify);
  memcpy(committed,wanted,sizeof committed);
  assert(!memcmp(committed,r.resident,sizeof committed));
  assert(!rs_render(&rl,&ref,&scene,&refwork,frame.h.sky,&b)&&a.submitted==b.submitted);
  assert(!ls_snapshot(&l,&s,out));compare(1);frames++;
 }
 fclose(f);assert(frames==33);
 /* Pending changes never become visible without a render, even at close. */
 memset(&batch,0,sizeof batch);batch.count=1;set_patch(0,0,0,wanted[0][0]^1);stage(0);
 assert(!ls_snapshot(&l,&s,out));compare(1);
 assert(!ls_close(&l,&s,backup)&&!memcmp(orig,m.vram,sizeof orig));
 assert(!rs_close(&rl,&ref,refbackup));
 assert(m.qcount==0&&s.rop.triggers==m.blits&&r.upload_bytes==r.verify_bytes);
 printf("%s frames=%u refresh=%u noops=%u keep=%u patch=%u rebuild=%u C_builds=%u evict=%u AB_words=%u C_words=%u upload=%u verify=%u blits=%u MMIO=%u polls=%u snapshots=%u\n",
   eager?"Eager":"Adaptive",frames,r.refreshes,r.noops,r.retained,r.patched,r.rebuilt,s.c_builds,r.evictions,r.logical_ab,r.logical_c,r.upload_bytes,r.verify_bytes,s.rop.triggers,s.rop.writes,s.rop.polls,s.snapshots);
 if(eager){saved_builds=s.c_builds;saved_upload=r.upload_bytes;saved_rop=s.rop.triggers;saved_mmio=s.rop.writes;}
 else{
  assert(r.noops==2&&r.retained==1&&r.patched>=3&&r.rebuilt>=3&&r.evictions==1);
  assert(s.c_builds<saved_builds&&s.rop.triggers<saved_rop&&s.rop.writes<saved_mmio);
  assert(r.upload_bytes>saved_upload); /* tradeoff: sparse C goes through CPU */
 }
}
int main(void)
{
 unsigned i;struct stream_report report;struct atlas_plan p,q;
 assert(atlas_select_for(384,0,&p)&&atlas_select_for(384,65536,&p));
 assert(!atlas_select_for(744,1,&p)&&!atlas_select_for(744,65535,&q));
 printf("Horizon 1: %ux%u/%u KiB; 65535: %ux%u/%u KiB\n",p.w,p.h,p.bytes/1024,q.w,q.h,q.bytes/1024);
 benchmark(1);benchmark(0);
 fresh();
 memset(&batch,0,sizeof batch);batch.count=2;set_patch(0,0,0,0);set_patch(1,2,0,0);
 assert(ls_stage(&s,&batch)==ROP_BAD_RANGE&&!r.pending&&!memcmp(r.resident,r.wanted,sizeof r.wanted));
 batch.count=LIFE_PATCH_MAX+1;assert(ls_stage(&s,&batch)==ROP_BAD_RANGE);
 batch.count=0;batch.flags=4;assert(ls_stage(&s,&batch)==ROP_BAD_RANGE);
 assert(life_strategy(0,ROP_PAGE,1,0)==LIFE_KEEP&&life_strategy(1,ROP_PAGE,1,0)==LIFE_PATCH&&life_strategy(1024,ROP_PAGE,1,0)==LIFE_REBUILD);
 assert(life_strategy(0,ROP_PAGE,0,0)==LIFE_REBUILD&&life_strategy(0,ROP_PAGE,1,1)==LIFE_REBUILD);
 /* Start valid scene then corrupt one verified replica or stop FIFO. */
 {FILE *f=fopen("SCENE.PTK","rb");assert(f&&fread(&frame.h,1,8,f)==8&&fread(frame.r,12,frame.h.n,f)==frame.h.n);fclose(f);}
 assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&report));
 memset(&batch,0,sizeof batch);batch.count=1;set_patch(0,0,0,r.wanted[0][0]^1);assert(!ls_stage(&s,&batch));
 m.stall_at=m.submitted_blits;i=m.writes;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&report)==ROP_TIMEOUT&&s.faulted&&m.writes==i);
 assert(ls_close(&l,&s,backup)==DELTA_FAULT);
 fresh();assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 assert(!ls_render(&l,&s,&scene,&work,frame.h.sky,&report));
 memset(&batch,0,sizeof batch);batch.count=1;set_patch(0,0,0,r.wanted[0][0]^1);assert(!ls_stage(&s,&batch));
 m.drop_vwrite=LOCAL_BASE+LS_A;i=m.writes;
 assert(ls_render(&l,&s,&scene,&work,frame.h.sky,&report)==ROP_MISMATCH&&s.faulted&&m.writes==i+1);
 assert(ls_close(&l,&s,backup)==DELTA_FAULT);
 puts("Lifetime atomic staging, deferred commit, cancellation, sparse/dense, eviction, snapshot and restore PASS");return 0;
}
