#ifndef POTOK_FIFO_H
#define POTOK_FIFO_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "delta.h"
#define FIFO_DEPTH 16u
#define FIFO_POLL_LIMIT 1000u
#define FIFO_STATUS_ERROR -7
#define FIFO_REF_BYTES (2u*ROP_PAGE)
#define FIFO_STEPS 12u
struct fifo_link {
 struct rop_io *io;
 void (*pause)(void *); /* bounded delay; ctx belongs to io */
};
struct fifo_stats {
 unsigned polls,waits,fences,busy_grants,writes,triggers;
};
struct fifo_state {
 struct delta_shadow queued; /* last ENQUEUED state, not finished state */
 unsigned submitted,completed;
};
struct fifo_report {
 unsigned full_writes,full_triggers,full_draw_waits;
 struct fifo_stats async;
 unsigned compared_dwords,mismatches,failed_phase,submitted,completed;
 int verified,restored;
};
/* MM8504 bits 12:8 free FIFO entries, bit 13 engine idle.
 * Read also flushes earlier posted writes on the same PCI device.
 * Reject the sticky overflow bit instead of clearing unknown interrupts.
 * Single owner only. Reservation covers ALL register writes of a packet. */
static int fifo_wait(struct fifo_link *l,struct fifo_stats *s,unsigned slots,int fence)
{
 unsigned i,free;
 RopWord v;
 if(!slots||slots>FIFO_DEPTH)return ROP_BAD_RANGE;
 if(fence)s->fences++;else s->waits++;
 for(i=0;i<FIFO_POLL_LIMIT;i++){
  v=l->io->read_reg(l->io->ctx,R_STATUS);s->polls++;
  free=(v>>8)&31u;
  if(v==~0u||free>FIFO_DEPTH||(v&4u))return FIFO_STATUS_ERROR;
  if(free>=slots&&(!fence||(v&0x2000u))){
   if(!fence&&!(v&0x2000u))s->busy_grants++;
   return 0;
  }
  if(l->pause)l->pause(l->io->ctx);
 }
 return ROP_TIMEOUT;
}
static void fifo_begin(struct fifo_state *s,unsigned keep)
{
 *s=(struct fifo_state){0};
 delta_begin(&s->queued,keep);
}
static int fifo_submit_view(struct fifo_link *l,struct fifo_state *s,struct fifo_stats *r,
                       const struct tri_vertex *v,unsigned red,unsigned green,unsigned blue,
                       unsigned width,unsigned height)
{
 struct tri_packet p;
 unsigned i,bit,dirty=0,count=1;
 int e;
 if(s->queued.faulted)return DELTA_FAULT;
 if(tri_pack_view(v,red,green,blue,&p,width,height))return ROP_BAD_RANGE;
 for(i=0;i<TRI_PARAMS;i++){
  bit=1u<<i;
  if(!(s->queued.keep&s->queued.valid&bit)||s->queued.last[i]!=p.values[i]){
   dirty|=bit;count++;
  }
 }
 e=fifo_wait(l,r,count,0);
 if(e){delta_fault(&s->queued);return e;}
 for(i=0;i<TRI_PARAMS;i++)if(dirty&(1u<<i))
  l->io->write_reg(l->io->ctx,tri_offsets[i],p.values[i]);
 l->io->write_reg(l->io->ctx,T_COUNTS,p.trigger);
 r->writes+=count;r->triggers++;s->submitted++;
 /* Ordered MMIO only. Commit predicted queued state, NOT GPU completion.
  * The next status read flushes posted writes. No concurrent producer. */
 for(i=0;i<TRI_PARAMS;i++)s->queued.last[i]=p.values[i];
 s->queued.valid=DELTA_ALL;
 return 0;
}
static int fifo_submit(struct fifo_link *l,struct fifo_state *s,struct fifo_stats *r,
                       const struct tri_vertex *v,unsigned red,unsigned green,unsigned blue)
{ return fifo_submit_view(l,s,r,v,red,green,blue,64,32); }
static int fifo_fence(struct fifo_link *l,struct fifo_state *s,struct fifo_stats *r)
{
 int e;
 if(s->queued.faulted)return DELTA_FAULT;
 e=fifo_wait(l,r,FIFO_DEPTH,1);
 if(e){delta_fault(&s->queued);return e;}
 s->completed=s->submitted;
 return 0;
}
/* Known-idle configuration. Only submit after setup has drained. */
static int fifo_setup(struct fifo_link *l,unsigned base,struct fifo_stats *r)
{
 int e;
 e=fifo_wait(l,r,FIFO_DEPTH,1);if(e)return e;
 l->io->write_reg(l->io->ctx,T_CMD,TRI_NOP);r->writes++;
 e=fifo_wait(l,r,FIFO_DEPTH,1);if(e)return e;
 l->io->write_reg(l->io->ctx,T_DST,base+ROP_PAGE);
 l->io->write_reg(l->io->ctx,T_CLIPX,63);
 l->io->write_reg(l->io->ctx,T_CLIPY,31);
 l->io->write_reg(l->io->ctx,T_STRIDE,128u<<16);
 l->io->write_reg(l->io->ctx,T_CMD,TRI_CMD);r->writes+=5;
 return fifo_wait(l,r,FIFO_DEPTH,1);
}
/* 8 distinct tiles, then 4 recolored/overlapping tiles. Each phase has
 * independent interior probes and a whole-surface reference. */
static void fifo_geometry(unsigned j,struct tri_vertex *v,unsigned *color)
{
 static const unsigned tiles[FIFO_STEPS]={0,1,2,3,4,5,6,7,0,3,7,3};
 static const unsigned colors[FIFO_STEPS]={0x7c00,0x03e0,0x001f,0x7c00,
    0x03e0,0x001f,0x7c00,0x03e0,0x001f,0x03e0,0x7c00,0x001f};
 unsigned tile=tiles[j],x=(tile%4)*16,y=(tile/4)*16;
 v[0]=(struct tri_vertex){x+2,y+13};
 v[1]=(struct tri_vertex){x+13,y+8};
 v[2]=(struct tri_vertex){x+2,y+2};
 *color=colors[j];
}
static int fifo_guard(struct rop_io *io,unsigned base,struct fifo_report *r)
{
 unsigned i,old=r->mismatches;
 for(i=0;i<ROP_SCRATCH;i+=4)
  if((i<ROP_PAGE||i>=2*ROP_PAGE)&&io->read_vram(io->ctx,base+i)!=rop_seed(i))
   r->mismatches++;
 return old==r->mismatches?0:ROP_MISMATCH;
}
static int fifo_capture(struct rop_io *io,unsigned base,RopWord *ref,
                        unsigned phase,unsigned pass,struct fifo_report *r)
{
 static const unsigned expected[2][8]={
  {0x7c00,0x03e0,0x001f,0x7c00,0x03e0,0x001f,0x7c00,0x03e0},
  {0x001f,0x03e0,0x001f,0x001f,0x03e0,0x001f,0x7c00,0x7c00}
 };
 unsigned i,k,p,x,y,tile,localx,localy,old=r->mismatches;
 unsigned count[8]={0};
 RopWord value;
 for(i=0;i<ROP_PAGE;i+=4){
  value=io->read_vram(io->ctx,base+ROP_PAGE+i);
  if(pass){r->compared_dwords++;if(value!=ref[i/4])r->mismatches++;}
  else ref[i/4]=value;
  x=(i%128)/2;y=i/128;
  for(k=0;k<2;k++,x++){
   p=(value>>(k*16))&0x7fff;
   tile=(y/16)*4+x/16;localx=x%16;localy=y%16;
   if(p==expected[phase][tile])count[tile]++;else if(p)r->mismatches++;
   if((localx<2||localx>13||localy<2||localy>13)&&p)r->mismatches++;
   if(localx>=4&&localx<=6&&localy>=7&&localy<=9&&p!=expected[phase][tile])
    r->mismatches++;
  }
 }
 for(i=0;i<8;i++)if(count[i]<30||count[i]>100)r->mismatches++;
 return old==r->mismatches?0:ROP_MISMATCH;
}
/* Baseline uses full synchronous packets with the very same status
 * validation; optimized pass has no CPU VRAM access between submits.
 * A single fence per phase (8 draws + 4 draws). Setup/teardown fences
 * separate from these two. Unknown engine state => no restore. */
static int fifo_experiment(struct fifo_link *l,unsigned base,RopWord *backup,
                           RopWord *reference,unsigned keep,struct fifo_report *r)
{
 struct rop_io *io=l->io;
 struct fifo_state state;
 struct fifo_stats full;
 struct fifo_stats *stats;
 struct tri_vertex v[3];
 unsigned i,j,pass,phase,color,red,green,blue,before;
 int e=0;
 *r=(struct fifo_report){0};r->failed_phase=2;
 if(!rop_valid_base(base)||!backup||!reference||
    (keep!=0&&keep!=DELTA_GRADIENTS&&keep!=DELTA_ALL))return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 full=(struct fifo_stats){0};
 e=fifo_wait(l,&full,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<ROP_SCRATCH;i+=4)backup[i/4]=io->read_vram(io->ctx,base+i);
 for(i=0;i<ROP_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,rop_seed(i));
 for(i=0;i<ROP_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=rop_seed(i))r->mismatches++;
 if(r->mismatches){e=ROP_MISMATCH;goto restore;}
 for(pass=0;pass<2;pass++){
  stats=pass?&r->async:&full;
  for(i=0;i<ROP_PAGE;i+=4)io->write_vram(io->ctx,base+ROP_PAGE+i,0);
  before=r->mismatches;
  for(i=0;i<ROP_PAGE;i+=4)if(io->read_vram(io->ctx,base+ROP_PAGE+i))r->mismatches++;
  if(r->mismatches!=before){e=ROP_MISMATCH;goto restore;}
  e=fifo_setup(l,base,stats);if(e)return e;
  fifo_begin(&state,pass?keep:0);
  for(j=0;j<FIFO_STEPS;j++){
   phase=j<8?0:1;r->failed_phase=phase;
   fifo_geometry(j,v,&color);
   red=color==0x7c00?255:0;green=color==0x03e0?255:0;blue=color==0x001f?255:0;
   e=fifo_submit(l,&state,stats,v,red,green,blue);
   if(pass){r->submitted=state.submitted;r->completed=state.completed;}
   if(e)return e;
   if(!pass||j==7||j==11){
    e=fifo_fence(l,&state,stats);
    if(pass)r->completed=state.completed;
    if(e)return e;
    if(!pass)r->full_draw_waits++;
   }
   if(j==7||j==11){
    e=fifo_guard(io,base,r);if(e)goto stop;
    e=fifo_capture(io,base,reference+phase*(ROP_PAGE/4),phase,pass,r);
    if(e)goto stop;
   }
  }
  io->write_reg(io->ctx,T_CMD,TRI_NOP);stats->writes++;
  e=fifo_wait(l,stats,FIFO_DEPTH,1);if(e)return e;
  delta_fault(&state.queued);
  if(!pass){r->full_writes=full.writes;r->full_triggers=full.triggers;}
 }
 r->failed_phase=2;r->verified=1;
 goto restore;
stop:
 /* Only reached AFTER a successful completion fence. */
 delta_fault(&state.queued);
 io->write_reg(io->ctx,T_CMD,TRI_NOP);stats->writes++;
 {int stop_error=fifo_wait(l,stats,FIFO_DEPTH,1);if(stop_error)return stop_error;}
restore:
 for(i=0;i<ROP_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<ROP_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=backup[i/4]){r->verified=0;return ROP_RESTORE;}
 r->restored=1;
 return e;
}
#endif
