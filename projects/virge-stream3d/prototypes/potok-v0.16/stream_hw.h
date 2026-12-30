#ifndef POTOK_STREAM_HW_H
#define POTOK_STREAM_HW_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "vram.h"
struct stream_report { struct stream_stats geometry;struct fifo_stats fifo;
 unsigned guards_bad,non_sky,red,green,submitted,completed;int restored; };
/* One offscreen scene at 320x240, full screen geometry via FIFO. No
 * display timing changes or arbitrary VRAM accesses. The caller owns a
 * verified scratch allocation; snapshot/restore every invocation. */
static int stream_hw_render(struct fifo_link *l,unsigned base,const Scene *scene,
                            struct stream_work *work,Word sky,RopWord *backup,
                            Word *image,unsigned keep,struct stream_report *r)
{
 struct rop_io *io=l->io;
 struct stream_sink sink;
 unsigned i,k,p;
 RopWord expected,actual,background=stream_rgb555(sky);
 int e;
 *r=(struct stream_report){0};sink=(struct stream_sink){0};sink.link=l;
 if(!stream_valid_base(base)||!backup||!image||!scene->ready||
    (keep!=0&&keep!=DELTA_GRADIENTS&&keep!=DELTA_ALL))return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)return e;
 for(i=0;i<STREAM_SCRATCH;i+=4)backup[i/4]=io->read_vram(io->ctx,base+i);
 background|=background<<16;
 for(i=0;i<STREAM_SCRATCH;i+=4)
  io->write_vram(io->ctx,base+i,i>=STREAM_TARGET&&i<STREAM_TARGET+VRAM_FRAME_BYTES?background:rop_seed(i));
 for(i=0;i<STREAM_SCRATCH;i+=4){
  expected=i>=STREAM_TARGET&&i<STREAM_TARGET+VRAM_FRAME_BYTES?background:rop_seed(i);
  if(io->read_vram(io->ctx,base+i)!=expected)r->guards_bad++;
 }
 if(r->guards_bad){e=ROP_MISMATCH;goto restore;}
 io->write_reg(io->ctx,T_CMD,TRI_NOP);sink.stats.writes++;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)return e;
 io->write_reg(io->ctx,T_DST,base+STREAM_TARGET);
 io->write_reg(io->ctx,T_CLIPX,WIDTH-1);
 io->write_reg(io->ctx,T_CLIPY,HEIGHT-1);
 io->write_reg(io->ctx,T_STRIDE,(WIDTH*2u)<<16);
 io->write_reg(io->ctx,T_CMD,TRI_CMD);sink.stats.writes+=5;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)return e;
 fifo_begin(&sink.state,keep);
 e=stream_scene(scene,work,stream_fifo_emit,&sink,&r->geometry);
 r->fifo=sink.stats;r->submitted=sink.state.submitted;
 if(e)return e; /* uncertain queue: never touch aperture */
 e=fifo_fence(l,&sink.state,&sink.stats);
 r->fifo=sink.stats;r->completed=sink.state.completed;
 if(e)return e;
 for(i=0;i<STREAM_SCRATCH;i+=4){
  actual=io->read_vram(io->ctx,base+i);
  if(i>=STREAM_TARGET&&i<STREAM_TARGET+VRAM_FRAME_BYTES){
   for(k=0;k<2;k++){
    p=(actual>>(k*16))&0x7fff;
    image[(i-STREAM_TARGET)/2+k]=stream_rgb565((Word)p);
    if(p!=(background&0x7fff))r->non_sky++;
    if(p==0x7c00)r->red++;
    if(p==0x03e0)r->green++;
   }
  }else if(actual!=rop_seed(i))r->guards_bad++;
 }
 if(r->guards_bad)e=ROP_MISMATCH;
 io->write_reg(io->ctx,T_CMD,TRI_NOP);sink.stats.writes++;
 {int stop=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);r->fifo=sink.stats;if(stop)return stop;}
restore:
 for(i=0;i<STREAM_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<STREAM_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=backup[i/4])return ROP_RESTORE;
 r->restored=1;return e;
}
#endif
