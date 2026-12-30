#ifndef POTOK_RESIDENT_SCENE_H
#define POTOK_RESIDENT_SCENE_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "stream_hw.h"
/* One exclusive offscreen epoch. CPU readback is lazy, not automatic.
 * The current frame is overwritten in place, not a CRTC scanout. */
struct resident_scene {
 unsigned base,keep,frames,snapshots,clear_bytes,read_bytes;
 int active,ready,faulted;
};
static int rs_guard(struct fifo_link *l,struct resident_scene *s)
{
 unsigned i;
 for(i=0;i<STREAM_SCRATCH;i+=4)
  if((i<STREAM_TARGET||i>=STREAM_TARGET+VRAM_FRAME_BYTES)&&
     l->io->read_vram(l->io->ctx,s->base+i)!=rop_seed(i)){
      s->faulted=1;return ROP_MISMATCH;
  }
 return 0;
}
static int rs_open(struct fifo_link *l,struct resident_scene *s,unsigned base,
                   unsigned keep,RopWord *backup)
{
 struct fifo_stats st={0};
 unsigned i;
 int e;
 if(s->active||s->faulted||!stream_valid_base(base)||!backup||
    (keep!=0&&keep!=DELTA_GRADIENTS&&keep!=DELTA_ALL))return ROP_BAD_RANGE;
 if((l->io->read_reg(l->io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 e=fifo_wait(l,&st,FIFO_DEPTH,1);if(e){s->faulted=1;return e;}
 *s=(struct resident_scene){0};s->base=base;s->keep=keep;
 for(i=0;i<STREAM_SCRATCH;i+=4)backup[i/4]=l->io->read_vram(l->io->ctx,base+i);
 for(i=0;i<STREAM_SCRATCH;i+=4)l->io->write_vram(l->io->ctx,base+i,rop_seed(i));
 s->active=1;
 for(i=0;i<STREAM_SCRATCH;i+=4)
  if(l->io->read_vram(l->io->ctx,base+i)!=rop_seed(i)){s->faulted=1;return ROP_MISMATCH;}
 return 0;
}
static int rs_render(struct fifo_link *l,struct resident_scene *s,const Scene *scene,
                     struct stream_work *work,Word sky,struct stream_report *report)
{
 struct stream_sink sink={0};
 RopWord bg=stream_rgb555(sky);
 unsigned i;
 int e;
 if(!s->active||s->faulted||!scene->ready)return ROP_BAD_RANGE;
 *report=(struct stream_report){0};sink.link=l;s->ready=0;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)goto fault;
 bg|=bg<<16;
 for(i=0;i<VRAM_FRAME_BYTES;i+=4)
  l->io->write_vram(l->io->ctx,s->base+STREAM_TARGET+i,bg);
 s->clear_bytes+=VRAM_FRAME_BYTES;
 /* Flush posted CPU aperture writes with a device read before MMIO. */
 if(l->io->read_vram(l->io->ctx,s->base+STREAM_TARGET)!=bg){e=ROP_MISMATCH;goto fault;}
 l->io->write_reg(l->io->ctx,T_CMD,TRI_NOP);sink.stats.writes++;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)goto fault;
 l->io->write_reg(l->io->ctx,T_DST,s->base+STREAM_TARGET);
 l->io->write_reg(l->io->ctx,T_CLIPX,WIDTH-1);
 l->io->write_reg(l->io->ctx,T_CLIPY,HEIGHT-1);
 l->io->write_reg(l->io->ctx,T_STRIDE,(WIDTH*2u)<<16);
 l->io->write_reg(l->io->ctx,T_CMD,TRI_CMD);sink.stats.writes+=5;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)goto fault;
 fifo_begin(&sink.state,s->keep);
 e=stream_scene(scene,work,stream_fifo_emit,&sink,&report->geometry);if(e)goto fault;
 e=fifo_fence(l,&sink.state,&sink.stats);if(e)goto fault;
 report->fifo=sink.stats;report->submitted=sink.state.submitted;report->completed=sink.state.completed;
 e=rs_guard(l,s);if(e)goto fault;
 s->frames++;s->ready=1;return 0;
fault:
 s->faulted=1;s->ready=0;return e;
}
static int rs_snapshot(struct fifo_link *l,struct resident_scene *s,Word *image)
{
 struct fifo_stats st={0};
 unsigned i;RopWord w;int e;
 if(!s->active||s->faulted||!s->ready||!image)return ROP_BAD_RANGE;
 e=fifo_wait(l,&st,FIFO_DEPTH,1);if(e){s->faulted=1;return e;}
 e=rs_guard(l,s);if(e)return e;
 for(i=0;i<VRAM_FRAME_BYTES;i+=4){
  w=l->io->read_vram(l->io->ctx,s->base+STREAM_TARGET+i);
  image[i/2]=stream_rgb565((Word)(w&0x7fff));
  image[i/2+1]=stream_rgb565((Word)((w>>16)&0x7fff));
 }
 s->snapshots++;s->read_bytes+=VRAM_FRAME_BYTES;return 0;
}
static int rs_close(struct fifo_link *l,struct resident_scene *s,const RopWord *backup)
{
 struct fifo_stats st={0};
 unsigned i;int e;
 if(!s->active)return ROP_BAD_RANGE;
 if(s->faulted)return DELTA_FAULT;
 e=fifo_wait(l,&st,FIFO_DEPTH,1);if(e)goto fault;
 l->io->write_reg(l->io->ctx,T_CMD,TRI_NOP);
 e=fifo_wait(l,&st,FIFO_DEPTH,1);if(e)goto fault;
 e=rs_guard(l,s);if(e)goto fault;
 for(i=0;i<STREAM_SCRATCH;i+=4)l->io->write_vram(l->io->ctx,s->base+i,backup[i/4]);
 for(i=0;i<STREAM_SCRATCH;i+=4)
  if(l->io->read_vram(l->io->ctx,s->base+i)!=backup[i/4]){e=ROP_RESTORE;goto fault;}
 s->active=0;s->ready=0;return 0;
fault:
 s->faulted=1;return e;
}
#endif
