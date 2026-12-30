/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "fifo.h"
#include "test_tri_model.h"
struct queue_item { unsigned reg; RopWord val; };
struct queue_model {
 struct mock gpu;
 struct queue_item q[FIFO_DEPTH];
 unsigned head,len,busy,peak,issued,mode,pauses,blocked;
};
static void qtick(struct queue_model *q)
{
 struct queue_item c;
 if((q->mode==1&&q->issued)||(q->mode==6&&q->issued>FIFO_STEPS))return; /* hang after trigger submitted */
 if(q->busy){q->busy--;return;}
 if(!q->len)return;
 c=q->q[q->head];q->head=(q->head+1)%FIFO_DEPTH;q->len--;
 if(q->mode==4&&c.reg==T_COUNTS&&q->gpu.triggers==FIFO_STEPS+2){
  q->gpu.triggers++;return; /* suppress third draw of async phase 0 */
 }
 reg_write(&q->gpu,c.reg,c.val);
 if(c.reg==T_COUNTS)q->busy=5;
}
static RopWord qread(void *ctx,unsigned reg)
{
 struct queue_model *q=ctx;
 if(reg!=R_STATUS)return reg_read(&q->gpu,reg);
 qtick(q);
 if(q->mode==2&&q->issued)return 0xffffffffu;
 if((q->mode==3&&q->issued)||(q->mode==7&&q->issued>FIFO_STEPS))return 4u;
 if(q->mode==5&&q->issued)return 31u<<8;
 return ((FIFO_DEPTH-q->len)<<8)|((!q->len&&!q->busy)?0x2000u:0);
}
static void qwrite(void *ctx,unsigned reg,RopWord val)
{
 struct queue_model *q=ctx;
 unsigned tail;
 assert(q->len<FIFO_DEPTH);
 tail=(q->head+q->len)%FIFO_DEPTH;
 q->q[tail]=(struct queue_item){reg,val};q->len++;
 if(q->len>q->peak)q->peak=q->len;
 if(reg==T_COUNTS)q->issued++;
}
static RopWord qvread(void *ctx,unsigned a)
{
 struct queue_model *q=ctx;
 assert(!q->len&&!q->busy);
 return vread(&q->gpu,a);
}
static void qvwrite(void *ctx,unsigned a,RopWord v)
{
 struct queue_model *q=ctx;
 assert(!q->len&&!q->busy);
 vwrite(&q->gpu,a,v);
}
static void qpause(void *ctx)
{
 struct queue_model *q=ctx;
 q->pauses++;qtick(q);
}
static int qidle(void *ctx)
{
 struct queue_model *q=ctx;
 unsigned i;
 for(i=0;i<1000;i++){
  if(qread(q,R_STATUS)==0x3000u)return 0;
  qpause(q);
 }
 return -1;
}
static void qreset(struct queue_model *q,unsigned mode)
{
 memset(q,0,sizeof(*q));reset(&q->gpu,0);q->mode=mode;
}
int main(void)
{
 static struct queue_model m;
 static RopWord backup[ROP_SCRATCH/4],ref[FIFO_REF_BYTES/4],orig[ROP_SCRATCH/4];
 struct rop_io io={&m,qread,qwrite,qvread,qvwrite,qidle};
 struct fifo_link l={&io,qpause};
 struct fifo_report r;
 struct fifo_state s;
 struct fifo_stats st={0};
 struct tri_vertex v[3]={{8,26},{27,13},{8,4}};
 unsigned i,color;
 static const unsigned masks[]={0,DELTA_GRADIENTS,DELTA_ALL};
 for(i=0;i<3;i++){
  qreset(&m,0);memcpy(orig,m.gpu.vram,sizeof(orig));
  assert(!fifo_experiment(&l,BASE,backup,ref,masks[i],&r));
  assert(r.restored&&r.verified&&r.compared_dwords==2048&&!r.mismatches);
  assert(r.full_triggers==12&&r.async.triggers==12&&r.submitted==12&&r.completed==12);
  assert(r.full_draw_waits==12&&r.async.fences==6&&r.async.busy_grants>0);
  assert(r.full_writes==175&&m.peak<=16&&m.peak>=14&&m.issued==24);
  assert(!memcmp(orig,m.gpu.vram,sizeof(orig)));
  printf("FIFO mode %u: full %u -> queued %u writes, draw fences 12 -> 2, %u busy grants, %u polls, peak %u\n",
         i+1,r.full_writes,r.async.writes,r.async.busy_grants,r.async.polls,m.peak);
 }
 qreset(&m,4);
 assert(fifo_experiment(&l,BASE,backup,ref,DELTA_ALL,&r)==ROP_MISMATCH);
 assert(!r.verified&&r.restored&&r.failed_phase==0&&r.mismatches);
 for(i=1;i<=5;i++){
  if(i==4)continue;
  qreset(&m,i);
  assert(fifo_experiment(&l,BASE,backup,ref,DELTA_ALL,&r)==
          (i==1?ROP_TIMEOUT:FIFO_STATUS_ERROR));
  assert(!r.verified&&!r.restored);
 }
 qreset(&m,6);
 assert(fifo_experiment(&l,BASE,backup,ref,DELTA_ALL,&r)==ROP_TIMEOUT);
 assert(!r.restored&&!r.verified&&r.full_triggers==12&&r.submitted>0&&!r.completed);
 qreset(&m,7);
 assert(fifo_experiment(&l,BASE,backup,ref,DELTA_ALL,&r)==FIFO_STATUS_ERROR);
 assert(!r.restored&&!r.verified&&r.full_triggers==12&&r.submitted>0&&!r.completed);
 qreset(&m,0);
 assert(fifo_experiment(&l,0,backup,ref,DELTA_ALL,&r)==ROP_BAD_RANGE&&!m.issued);
 assert(fifo_experiment(&l,BASE,backup,ref,123,&r)==ROP_BAD_RANGE&&!m.issued);
 /* Queued shadow ahead of GPU; then successful fence. */
 qreset(&m,0);assert(!fifo_setup(&l,BASE,&st));fifo_begin(&s,DELTA_ALL);
 assert(!fifo_submit(&l,&s,&st,v,255,0,0));assert(s.submitted==1&&!s.completed&&m.issued==1);
 assert(!fifo_submit(&l,&s,&st,v,255,0,0));assert(s.submitted==2&&!s.completed);
 assert(!fifo_fence(&l,&s,&st));assert(s.completed==2&&m.gpu.triggers==2);
 i=st.writes;assert(fifo_submit(&l,&s,&st,v,256,0,0)==ROP_BAD_RANGE&&st.writes==i);
 qreset(&m,0);st=(struct fifo_stats){0};assert(!fifo_setup(&l,BASE,&st));fifo_begin(&s,DELTA_ALL);
 fifo_geometry(0,v,&color);assert(!fifo_submit(&l,&s,&st,v,255,0,0));
 m.mode=1;assert(fifo_fence(&l,&s,&st)==ROP_TIMEOUT);assert(s.queued.faulted&&!s.queued.valid&&!s.completed);
 i=st.writes;assert(fifo_submit(&l,&s,&st,v,255,0,0)==DELTA_FAULT&&st.writes==i);
 assert(fifo_fence(&l,&s,&st)==DELTA_FAULT);
 /* Failed reservation must emit zero partial writes. */
 qreset(&m,0);st=(struct fifo_stats){0};assert(!fifo_setup(&l,BASE,&st));fifo_begin(&s,0);
 assert(!fifo_submit(&l,&s,&st,v,255,0,0));m.mode=1;i=st.writes;
 assert(fifo_submit(&l,&s,&st,v,0,255,0)==ROP_TIMEOUT&&st.writes==i&&s.submitted==1);
 assert(s.queued.faulted);
 puts("FIFO status, loss, timeout, reservation, fences and fault checks PASS");
 return 0;
}
