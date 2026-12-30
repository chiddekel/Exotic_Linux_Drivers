#ifndef POTOK_LOCAL_SCENE_H
#define POTOK_LOCAL_SCENE_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "resident_scene.h"
#include "redundant_plans.h"
#include "redundant_hw.h"
#include "direct_plans.h"
#define LS_INPUT STREAM_TARGET
#define LS_OUTPUT STREAM_SCRATCH
#define LS_BANK (LS_OUTPUT+VRAM_FRAME_PAD+ROP_PAGE)
#define LS_A (LS_BANK+ROP_PAGE)
#define LS_B (LS_BANK+2u*ROP_PAGE)
#define LS_C (LS_BANK+3u*ROP_PAGE)
#define LS_X (LS_BANK+4u*ROP_PAGE)
#define LS_SIZE (LS_BANK+6u*ROP_PAGE)
#define LS_DIRECT_SIZE (LS_SIZE-ROP_PAGE)
#define LS_PITCH (WIDTH*2u)
#include "atlas_plan.h"
#include "relation_lifetime.h"
#include "temporal.h"
struct local_scene {
 unsigned base,keep,direct,frames,snapshots,c_builds,tiles,guards_checked;
 unsigned aperture_read,aperture_write,frame_read,frame_write;
 unsigned grouped_blits,phase_fences,rop_rect_bytes;
 unsigned natural_idle,natural_geometry,natural_rop; Word natural_sky;
 struct fifo_stats rop,tri;
 struct atlas_plan atlas;
 struct life_state *life;
 struct temporal_state *temporal;
 int active,ready,faulted,c_valid;
};
struct ls_shadow { unsigned src,dst,stride,size,code,credits; };
static unsigned ls_extent(const struct local_scene *s)
{ return s->direct>=3?s->atlas.bytes:s->direct?LS_DIRECT_SIZE:LS_SIZE; }
static unsigned ls_bank_bytes(const struct local_scene *s){return s->direct>=3?s->atlas.bank:ROP_PAGE;}
static unsigned ls_b(const struct local_scene *s){return LS_A+ls_bank_bytes(s);}
static unsigned ls_c(const struct local_scene *s){return LS_A+2*ls_bank_bytes(s);}
static unsigned ls_end_bank(const struct local_scene *s){return LS_A+3*ls_bank_bytes(s);}
static unsigned ls_tw(const struct local_scene *s){return s->direct>=3?s->atlas.w:ROP_WIDTH;}
static unsigned ls_th(const struct local_scene *s){return s->direct>=3?s->atlas.h:ROP_HEIGHT;}
static int ls_valid_extent(unsigned base,unsigned extent)
{ return extent<=ROP_CAP&&base>=ROP_PAGE&&!(base&(ROP_PAGE-1))&&base<=ROP_CAP-extent; }
static int ls_valid_base_mode(unsigned base,unsigned direct)
{ return ls_valid_extent(base,direct?LS_DIRECT_SIZE:LS_SIZE); }
static int ls_valid_base(unsigned base){return ls_valid_base_mode(base,0);}
static int ls_fault(struct local_scene *s,int rc)
{ s->faulted=1;s->ready=0;s->c_valid=0;return rc; }
static RopWord ls_seed(unsigned off)
{
 if(off>=LS_A&&off<LS_A+ROP_PAGE)return rel_data(RED_OFF_A+off-LS_A);
 if(off>=LS_B&&off<LS_B+ROP_PAGE)return rel_data(RED_OFF_B+off-LS_B);
 if((off>=LS_INPUT&&off<LS_INPUT+VRAM_FRAME_BYTES)||
    (off>=LS_OUTPUT&&off<LS_OUTPUT+VRAM_FRAME_BYTES)||
    (off>=LS_C&&off<LS_X+ROP_PAGE))return 0;
 return rop_seed(off);
}
static RopWord ls_seed_mode(const struct local_scene *s,unsigned off)
{
 unsigned k,pitch,idx,bank;
 if(s->direct>=3&&off>=LS_A){
  bank=ls_bank_bytes(s);
  if(off>=ls_end_bank(s))return rop_seed(off);
  k=(off-LS_A)%bank;pitch=s->atlas.pitch;
  idx=((k/pitch)%ROP_HEIGHT)*ROP_PITCH+(k%pitch)%ROP_PITCH;
  if(off<ls_b(s))return s->life?s->life->resident[0][idx/4]:rel_data(RED_OFF_A+idx);
  if(off<ls_c(s))return s->life?s->life->resident[1][idx/4]:rel_data(RED_OFF_B+idx);
  return 0;
 }
 return s->direct&&off>=LS_X?rop_seed(off):ls_seed(off);
}
static RopWord ls_read(struct fifo_link *l,struct local_scene *s,unsigned off)
{ s->aperture_read+=4;return l->io->read_vram(l->io->ctx,s->base+off); }
static void ls_write(struct fifo_link *l,struct local_scene *s,unsigned off,RopWord w)
{ s->aperture_write+=4;l->io->write_vram(l->io->ctx,s->base+off,w); }
static int ls_guard_range(struct fifo_link *l,struct local_scene *s,unsigned begin,unsigned end)
{
 unsigned i;
 for(i=begin;i<end;i+=4){
  s->guards_checked++;
  if(ls_read(l,s,i)!=ls_seed_mode(s,i))return ls_fault(s,ROP_MISMATCH);
 }
 return 0;
}
static int ls_guards(struct fifo_link *l,struct local_scene *s)
{
 int e;
 e=ls_guard_range(l,s,0,LS_INPUT);if(e)return e;
 e=ls_guard_range(l,s,LS_INPUT+VRAM_FRAME_BYTES,LS_OUTPUT);if(e)return e;
 e=ls_guard_range(l,s,LS_OUTPUT+VRAM_FRAME_BYTES,LS_A);if(e)return e;
 return ls_guard_range(l,s,s->direct?ls_end_bank(s):LS_X+ROP_PAGE,ls_extent(s));
}
static void ls_reg(struct fifo_link *l,struct local_scene *s,unsigned reg,RopWord w)
{ l->io->write_reg(l->io->ctx,reg,w);s->rop.writes++; }
static int ls_wait(struct fifo_link *l,struct local_scene *s)
{ int e=fifo_wait(l,&s->rop,FIFO_DEPTH,1);return e?ls_fault(s,e):0; }
/* All rectangles originate within fixed internal surfaces. Envelopes
 * must fit and cannot overlap; source/destination strides are distinct.
 * DB019-B 19.3: base 8-byte aligned; source stride low, destination high. */
static int ls_span_mode(const struct local_scene *s,unsigned off,unsigned end,int dst)
{
 if(off>=LS_INPUT&&end<=LS_INPUT+VRAM_FRAME_BYTES)return 1;
 if(off>=LS_OUTPUT&&end<=LS_OUTPUT+VRAM_FRAME_BYTES)return 1;
 if(!dst&&off>=LS_A&&end<=ls_b(s))return 1;
 if(!dst&&off>=ls_b(s)&&end<=ls_c(s))return 1;
 if(off>=ls_c(s)&&end<=ls_end_bank(s))return 1;
 if(!s->direct&&off>=LS_X&&end<=LS_X+ROP_PAGE)return 1;
 return 0;
}
/* Credit reservation: one writer, ordered MMIO, no other producer.
 * A status read flushes posted writes. Unused observed free slots remain
 * a lower bound until the next status read. Count ALL packet writes. */
static int ls_reserve(struct fifo_link *l,struct local_scene *s,struct ls_shadow *sh,unsigned slots)
{
 unsigned i,free;RopWord v;
 if(!slots||slots>FIFO_DEPTH)return ls_fault(s,ROP_BAD_RANGE);
 if(sh->credits>=slots){sh->credits-=slots;return 0;}
 s->rop.waits++;
 for(i=0;i<FIFO_POLL_LIMIT;i++){
  v=l->io->read_reg(l->io->ctx,R_STATUS);s->rop.polls++;
  free=(v>>8)&31u;
  if(v==~0u||free>FIFO_DEPTH||(v&4u))return ls_fault(s,FIFO_STATUS_ERROR);
  if(free>=slots){
   sh->credits=free-slots;
   if(!(v&0x2000u))s->rop.busy_grants++;
   return 0;
  }
  if(l->pause)l->pause(l->io->ctx);
 }
 return ls_fault(s,ROP_TIMEOUT);
}
static int ls_phase_fence(struct fifo_link *l,struct local_scene *s,struct ls_shadow *sh)
{
 sh->credits=0;s->phase_fences++;return ls_wait(l,s);
}
static int ls_tile_rect(const struct local_scene *s,unsigned base,unsigned off,unsigned w,unsigned h)
{
 unsigned x,y;
 if(off<base||off>=base+VRAM_FRAME_BYTES)return 0;
 x=((off-base)%LS_PITCH)/2;y=(off-base)/LS_PITCH;
 return !(x%ls_tw(s))&&!(y%ls_th(s))&&
   w==(WIDTH-x<ls_tw(s)?WIDTH-x:ls_tw(s))&&h==(HEIGHT-y<ls_th(s)?HEIGHT-y:ls_th(s));
}
static int ls_init_rect(const struct local_scene *s,unsigned src,unsigned dst,unsigned sp,unsigned dp,unsigned w,unsigned h)
{
 if(!s->direct||sp!=LS_PITCH||dp!=LS_PITCH)return 0;
 if(src==LS_INPUT&&dst==LS_OUTPUT&&w==WIDTH&&h==HEIGHT)return 1;
 return s->direct==5&&src>=LS_INPUT&&dst>=LS_OUTPUT&&src-LS_INPUT==dst-LS_OUTPUT&&ls_tile_rect(s,LS_OUTPUT,dst,w,h);
}
static int ls_blit_mode(struct fifo_link *l,struct local_scene *s,struct ls_shadow *sh,
                   unsigned src,unsigned dst,unsigned sp,unsigned dp,unsigned w,unsigned h,unsigned code,unsigned grouped)
{
 unsigned se,de,stride,size,slots,off,x,y;int e;
 if(!w||w>WIDTH||!h||h>HEIGHT||sp>LS_PITCH||dp>LS_PITCH||
    (src&7)||(dst&7)||(sp&7)||(dp&7)||sp<w*2||dp<w*2||
    src>=ls_extent(s)||dst>=ls_extent(s)||code>255||
    (!red_allowed(REL_LIBRARY,code)&&!(code==0x0c&&ls_init_rect(s,src,dst,sp,dp,w,h))))return ls_fault(s,ROP_BAD_RANGE);
 se=src+(h-1)*sp+w*2;de=dst+(h-1)*dp+w*2;
 if((s->direct&&(se>ls_end_bank(s)||de>ls_end_bank(s)))||!ls_span_mode(s,src,se,0)||!ls_span_mode(s,dst,de,1)||!(se<=dst||de<=src))return ls_fault(s,ROP_BAD_RANGE);
 stride=(dp<<16)|sp;size=((w-1)<<16)|h;
 if(grouped){
  /* Grouping ONLY within a tiled phase: immutable bank source,
   * distinct raster tiles on OUT. All dependency boundaries fence. */
  if(s->direct<2||dst<LS_OUTPUT||dst>=LS_OUTPUT+VRAM_FRAME_BYTES||dp!=LS_PITCH)return ls_fault(s,ROP_BAD_RANGE);
  if(!(s->direct==5&&code==0x0c&&ls_init_rect(s,src,dst,sp,dp,w,h))&&
     ((src!=LS_A&&src!=ls_b(s)&&src!=ls_c(s))||sp!=ls_tw(s)*2))return ls_fault(s,ROP_BAD_RANGE);
  off=dst-LS_OUTPUT;x=(off%LS_PITCH)/2;y=off/LS_PITCH;
  if(x%ls_tw(s)||y%ls_th(s)||w!=(WIDTH-x<ls_tw(s)?WIDTH-x:ls_tw(s))||h!=(HEIGHT-y<ls_th(s)?HEIGHT-y:ls_th(s)))
   return ls_fault(s,ROP_BAD_RANGE);
  slots=1+(sh->src!=src)+(sh->dst!=dst)+(sh->stride!=stride)+(sh->size!=size)+(sh->code!=code);
  e=ls_reserve(l,s,sh,slots);if(e)return e;
 }
 if(sh->src!=src){ls_reg(l,s,R_SRC,s->base+src);sh->src=src;}
 if(sh->dst!=dst){ls_reg(l,s,R_DST,s->base+dst);sh->dst=dst;}
 if(sh->stride!=stride){ls_reg(l,s,R_STRIDE,stride);sh->stride=stride;}
 if(sh->size!=size){ls_reg(l,s,R_SIZE,size);sh->size=size;}
 if(sh->code!=code){ls_reg(l,s,R_CMD,(ROP_CMD&~(255u<<17))|(code<<17));sh->code=code;}
 ls_reg(l,s,R_DXY,0);s->rop.triggers++;
 s->rop_rect_bytes+=w*h*2u;
 if(grouped){s->grouped_blits++;return 0;}
 e=ls_wait(l,s);return e;
}
static int ls_blit(struct fifo_link *l,struct local_scene *s,struct ls_shadow *sh,
                   unsigned src,unsigned dst,unsigned sp,unsigned dp,unsigned w,unsigned h,unsigned code)
{ return ls_blit_mode(l,s,sh,src,dst,sp,dp,w,h,code,0); }
static int ls_setup(struct fifo_link *l,struct local_scene *s,struct ls_shadow *sh,RopWord pattern)
{
 int e;
 *sh=(struct ls_shadow){~0u,~0u,~0u,~0u,256,0};
 ls_reg(l,s,R_CMD,ROP_NOP);e=ls_wait(l,s);if(e)return e;
 ls_reg(l,s,R_PAT0,~0u);ls_reg(l,s,R_PAT1,~0u);
 ls_reg(l,s,R_BG,pattern);ls_reg(l,s,R_FG,pattern);
 ls_reg(l,s,R_SXY,0);return ls_wait(l,s);
}
static int ls_stop_rop(struct fifo_link *l,struct local_scene *s)
{ ls_reg(l,s,R_CMD,ROP_NOP);return ls_wait(l,s); }
static int ls_open_ex(struct fifo_link *l,struct local_scene *s,unsigned base,unsigned keep,RopWord *backup,unsigned direct,unsigned budget,struct life_state *life,unsigned horizon,struct temporal_state *temporal)
{
 unsigned i;int e;struct atlas_plan plan={0};
 if(s->active||s->faulted||direct>5||!backup||(direct>=4&&!life)||(direct<4&&life)||(direct==5&&!temporal)||(direct!=5&&temporal)||
    (direct>=3?atlas_select_for(budget,horizon,&plan)||!ls_valid_extent(base,plan.bytes):!ls_valid_base_mode(base,direct))||
    (keep!=0&&keep!=DELTA_GRADIENTS&&keep!=DELTA_ALL)||red_verify(&red_demo)||
    (direct&&(direct_verify(&direct_demo)||direct_demo.target!=red_demo.target)))return ROP_BAD_RANGE;
 if(temporal&&(direct_demo.init!=0x0c||direct_demo.count!=2||direct_demo.step[0].source!=RED_B||direct_demo.step[0].code!=0x66||direct_demo.step[1].source!=RED_C||direct_demo.step[1].code!=0x88))return ROP_BAD_RANGE;
 if((l->io->read_reg(l->io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 *s=(struct local_scene){0};s->base=base;s->keep=keep;s->direct=direct;s->atlas=plan;s->life=life;s->temporal=temporal;
 if(temporal)memset(temporal,0,sizeof(*temporal));
 if(life)life_init(life);
 e=ls_wait(l,s);if(e)return e;
 for(i=0;i<ls_extent(s);i+=4)backup[i/4]=ls_read(l,s,i);
 for(i=0;i<ls_extent(s);i+=4)ls_write(l,s,i,ls_seed_mode(s,i));
 s->active=1;
 for(i=0;i<ls_extent(s);i+=4)if(ls_read(l,s,i)!=ls_seed_mode(s,i))return ls_fault(s,ROP_MISMATCH);
 return 0;
}
static int ls_open_config(struct fifo_link *l,struct local_scene *s,unsigned base,unsigned keep,RopWord *backup,unsigned direct,unsigned budget,struct life_state *life,unsigned horizon)
{ return ls_open_ex(l,s,base,keep,backup,direct,budget,life,horizon,0); }
static int ls_open_budget(struct fifo_link *l,struct local_scene *s,unsigned base,unsigned keep,RopWord *backup,unsigned direct,unsigned budget)
{ return ls_open_config(l,s,base,keep,backup,direct,budget,0,ATLAS_DEFAULT_HORIZON); }
static int ls_open_mode(struct fifo_link *l,struct local_scene *s,unsigned base,unsigned keep,RopWord *backup,unsigned direct)
{ return ls_open_budget(l,s,base,keep,backup,direct,ATLAS_DEFAULT_KIB); }
static int ls_open(struct fifo_link *l,struct local_scene *s,unsigned base,unsigned keep,RopWord *backup)
{ return ls_open_mode(l,s,base,keep,backup,0); }
static void ls_add_stats(struct fifo_stats *a,const struct fifo_stats *b)
{
 a->polls+=b->polls;a->waits+=b->waits;a->fences+=b->fences;
 a->busy_grants+=b->busy_grants;a->writes+=b->writes;a->triggers+=b->triggers;
}
/* Stage only RAM; old rendered frame remains readable until next render. */
static int ls_stage(struct local_scene *s,const struct life_batch *batch)
{
 if(!s->active||s->faulted||!s->life)return ROP_BAD_RANGE;
 return life_stage(s->life,batch);
}
static int ls_replica_write(struct fifo_link *l,struct local_scene *s,unsigned base,unsigned word,RopWord value)
{
 unsigned x,y,off,px=(word*4)%ROP_PITCH,py=(word*4)/ROP_PITCH;
 for(y=py;y<ls_th(s);y+=ROP_HEIGHT)for(x=px;x<s->atlas.pitch;x+=ROP_PITCH){
  off=base+y*s->atlas.pitch+x;
  ls_write(l,s,off,value);s->life->upload_bytes+=4;
  s->life->verify_bytes+=4;
  if(ls_read(l,s,off)!=value)return ls_fault(s,ROP_MISMATCH);
 }
 return 0;
}
/* Called only after full idle fence. If a failure occurs, no rollback of
 * partially updated VRAM is attempted; session becomes poisoned. */
static int ls_refresh(struct fifo_link *l,struct local_scene *s,unsigned *semantic)
{
 struct life_state *r=s->life;unsigned i,b,ab=0,c=0,strategy;int e;
 RopWord old,new;
 if(!r||!r->pending)return 0;
 for(i=0;i<LIFE_WORDS;i++){
  ab+=(r->wanted[0][i]!=r->resident[0][i])+(r->wanted[1][i]!=r->resident[1][i]);
  old=r->resident[0][i]^r->resident[1][i];new=r->wanted[0][i]^r->wanted[1][i];
  c+=old!=new;
  if(semantic&&!*semantic)
   *semantic=(old&r->resident[1][i])!=(new&r->wanted[1][i])||((old^new)&~ROP_PATTERN);

 }
 if(!ab&&!r->evict){r->noops++;r->pending=0;return 0;}
 strategy=life_strategy(c,ls_bank_bytes(s),s->c_valid,r->evict);
 for(b=0;b<2;b++)for(i=0;i<LIFE_WORDS;i++)if(r->wanted[b][i]!=r->resident[b][i]){
  e=ls_replica_write(l,s,b?ls_b(s):LS_A,i,r->wanted[b][i]);if(e)return e;
 }
 if(strategy==LIFE_PATCH)for(i=0;i<LIFE_WORDS;i++){
  old=r->resident[0][i]^r->resident[1][i];new=r->wanted[0][i]^r->wanted[1][i];
  if(old!=new){e=ls_replica_write(l,s,ls_c(s),i,new);if(e)return e;}
 }
 if(strategy==LIFE_REBUILD){s->c_valid=0;r->rebuilt++;}
 else if(strategy==LIFE_PATCH)r->patched++;
 else r->retained++;
 if(r->evict)r->evictions++;
 r->logical_ab+=ab;r->logical_c+=c;r->refreshes++;
 for(b=0;b<2;b++)for(i=0;i<LIFE_WORDS;i++)r->resident[b][i]=r->wanted[b][i];
 r->pending=r->evict=0;
 return 0;
}
/* One render, full local clear and postprocess. D is a view of the
 * immutable input frame; X is copied to a separate output frame.
 * No CPU pixel data transfer inside this function. Guards are read
 * after the final fence; all intermediate work stays resident. */
static int ls_render_impl(struct fifo_link *l,struct local_scene *s,const Scene *scene,
                     struct stream_work *work,Word sky,struct stream_report *report,int change)
{
 struct stream_sink sink={0};struct ls_shadow sh;struct rop_io *io=l->io;
 struct temporal_mask mask={0};struct temporal_state *t=s->temporal;unsigned full=1,dirty=0,tile;
 unsigned natural=change>=0,geometry=change!=0,semantic=0;
 RopWord bg=stream_rgb555(sky);unsigned tx,ty,rows,off,j,src,sp,cols,tw=ls_tw(s),th=ls_th(s);int e;
 if(!s->active||s->faulted||!scene||!scene->ready||!work)return ROP_BAD_RANGE;
 *report=(struct stream_report){0};
 if(natural){
  if(t||s->direct!=4||!s->life)return ROP_BAD_RANGE;
  geometry=geometry||!s->ready||s->natural_sky!=bg;
  /* Nothing submitted since the last fenced commit: no MMIO,
   * no polling, no guard traversal or VRAM read on this path.
   * Snapshot and close still verify independently. */
  if(!geometry&&!s->life->pending){s->natural_idle++;s->frames++;return 0;}
 }
 s->ready=0;sink.link=l;
 if(t){
  e=temp_plan(t,scene,sky,tw,th,&mask);if(e)return ls_fault(s,e);
  if(temp_bank_changed(s->life))temp_all(&mask);
  dirty=mask.count;
  /* Partial output costs three blits per tile; full costs 1+2*N.
   * Full path wins ties. No VRAM read to decide. */
  full=dirty&&3*dirty>=1+2*mask.nx*mask.ny;
  if(full)temp_all(&mask);
 }
 e=ls_wait(l,s);if(e)return e;
 e=ls_refresh(l,s,natural&&!geometry?&semantic:0);if(e)return e;
 if((!t&&(!natural||geometry))||(t&&mask.geometry)){
 bg|=bg<<16;
 e=ls_setup(l,s,&sh,bg);if(e)return e;
 /* 0xF0 copies the pattern; the distinct source is in-bounds even
  * on hardware that fetches it despite the truth table. */
 e=ls_blit(l,s,&sh,LS_OUTPUT,LS_INPUT,LS_PITCH,LS_PITCH,WIDTH,HEIGHT,0xf0);if(e)return e;
 e=ls_stop_rop(l,s);if(e)return e;
 io->write_reg(io->ctx,T_CMD,TRI_NOP);sink.stats.writes++;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)goto tri_fault;
 io->write_reg(io->ctx,T_DST,s->base+LS_INPUT);
 io->write_reg(io->ctx,T_CLIPX,WIDTH-1);io->write_reg(io->ctx,T_CLIPY,HEIGHT-1);
 io->write_reg(io->ctx,T_STRIDE,LS_PITCH<<16);io->write_reg(io->ctx,T_CMD,TRI_CMD);sink.stats.writes+=5;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)goto tri_fault;
 fifo_begin(&sink.state,s->keep);
 e=stream_scene(scene,work,stream_fifo_emit,&sink,&report->geometry);if(e)goto tri_fault;
 e=fifo_fence(l,&sink.state,&sink.stats);if(e)goto tri_fault;
 io->write_reg(io->ctx,T_CMD,TRI_NOP);sink.stats.writes++;
 e=fifo_wait(l,&sink.stats,FIFO_DEPTH,1);if(e)goto tri_fault;
 report->fifo=sink.stats;report->submitted=sink.state.submitted;report->completed=sink.state.completed;
 ls_add_stats(&s->tri,&sink.stats);
 }
 if((t&&!dirty)||(natural&&!geometry&&!semantic))goto complete;
 e=ls_setup(l,s,&sh,ROP_PATTERN);if(e)return e;
 if(!s->c_valid){
  e=ls_blit(l,s,&sh,LS_A,ls_c(s),tw*2,tw*2,tw,th,0xcc);if(e)return e;
  e=ls_blit(l,s,&sh,ls_b(s),ls_c(s),tw*2,tw*2,tw,th,0x66);if(e)return e;
  s->c_valid=1;s->c_builds++;
 }
 if(s->direct){
  if(full){
   e=ls_blit(l,s,&sh,LS_INPUT,LS_OUTPUT,LS_PITCH,LS_PITCH,WIDTH,HEIGHT,direct_demo.init);if(e)return e;
  }else {
  for(ty=0;ty<HEIGHT;ty+=th)for(tx=0;tx<WIDTH;tx+=tw){
   tile=(ty/th)*mask.nx+tx/tw;if(!mask.dirty[tile])continue;
   rows=HEIGHT-ty<th?HEIGHT-ty:th;cols=WIDTH-tx<tw?WIDTH-tx:tw;off=ty*LS_PITCH+tx*2;
   e=ls_blit_mode(l,s,&sh,LS_INPUT+off,LS_OUTPUT+off,LS_PITCH,LS_PITCH,cols,rows,direct_demo.init,1);if(e)return e;
  }
  e=ls_phase_fence(l,s,&sh);if(e)return e;
  }
  for(j=0;j<direct_demo.count;j++){
   switch(direct_demo.step[j].source){
   case RED_A:src=LS_A;break;
   case RED_B:src=ls_b(s);break;
   case RED_C:src=ls_c(s);break;
   case RED_D:
    if(t&&!full)return ls_fault(s,ROP_BAD_RANGE);
    e=ls_blit(l,s,&sh,LS_INPUT,LS_OUTPUT,LS_PITCH,LS_PITCH,WIDTH,HEIGHT,direct_demo.step[j].code);
    if(e)return e;
    continue;
   default:return ls_fault(s,ROP_BAD_RANGE);
   }
   for(ty=0;ty<HEIGHT;ty+=th)for(tx=0;tx<WIDTH;tx+=tw){
    if(t&&!mask.dirty[(ty/th)*mask.nx+tx/tw])continue;
    rows=HEIGHT-ty<th?HEIGHT-ty:th;cols=WIDTH-tx<tw?WIDTH-tx:tw;off=ty*LS_PITCH+tx*2;
    e=ls_blit_mode(l,s,&sh,src,LS_OUTPUT+off,tw*2,LS_PITCH,cols,rows,direct_demo.step[j].code,s->direct>=2);if(e)return e;
   }
   if(s->direct>=2){e=ls_phase_fence(l,s,&sh);if(e)return e;}
  }
  s->tiles+=t?mask.count:((HEIGHT+th-1)/th)*((WIDTH+tw-1)/tw);
 }else for(ty=0;ty<HEIGHT;ty+=ROP_HEIGHT)for(tx=0;tx<WIDTH;tx+=ROP_WIDTH){
  rows=HEIGHT-ty<ROP_HEIGHT?HEIGHT-ty:ROP_HEIGHT;off=ty*LS_PITCH+tx*2;
  e=ls_blit(l,s,&sh,LS_INPUT+off,LS_X,LS_PITCH,ROP_PITCH,ROP_WIDTH,rows,0xcc);if(e)return e;
  for(j=0;j<red_demo.count;j++){
   switch(red_demo.step[j].source){
   case RED_A:src=LS_A;sp=ROP_PITCH;break;
   case RED_B:src=LS_B;sp=ROP_PITCH;break;
   case RED_C:src=LS_C;sp=ROP_PITCH;break;
   case RED_D:src=LS_INPUT+off;sp=LS_PITCH;break;
   default:return ls_fault(s,ROP_BAD_RANGE);
   }
   e=ls_blit(l,s,&sh,src,LS_X,sp,ROP_PITCH,ROP_WIDTH,rows,red_demo.step[j].code);if(e)return e;
  }
  e=ls_blit(l,s,&sh,LS_X,LS_OUTPUT+off,ROP_PITCH,LS_PITCH,ROP_WIDTH,rows,0xcc);if(e)return e;
  s->tiles++;
 }
 e=ls_stop_rop(l,s);if(e)return e;
complete:
 e=ls_guards(l,s);if(e)return e;
 if(t){
  t->geometry_frames+=!!mask.geometry;t->reused_geometry+=!mask.geometry;
  t->full_output+=!!full;t->partial_output+=!full&&dirty;t->reused_output+=!dirty;
  t->dirty_tiles+=mask.count;t->skipped_tiles+=mask.nx*mask.ny-mask.count;
  for(ty=0;ty<HEIGHT;ty+=th)for(tx=0;tx<WIDTH;tx+=tw)
   if(mask.dirty[(ty/th)*mask.nx+tx/tw])t->output_pixels+=(WIDTH-tx<tw?WIDTH-tx:tw)*(HEIGHT-ty<th?HEIGHT-ty:th);
  t->previous=*scene;t->sky=sky;t->valid=1;
 }
 if(natural){
  s->natural_sky=stream_rgb555(sky);
  s->natural_geometry+=geometry;s->natural_rop+=geometry||semantic;
 }
 s->frames++;s->ready=1;return 0;
tri_fault:
 ls_add_stats(&s->tri,&sink.stats);return ls_fault(s,e);
}
static int ls_render(struct fifo_link *l,struct local_scene *s,const Scene *scene,
                     struct stream_work *work,Word sky,struct stream_report *report)
{ return ls_render_impl(l,s,scene,work,sky,report,-1); }
/* change is a conservative certificate from the existing validated
 * frame decoder, not a guess supplied by an external producer. */
static int ls_render_natural(struct fifo_link *l,struct local_scene *s,const Scene *scene,
                     struct stream_work *work,Word sky,struct stream_report *report,unsigned change)
{ return ls_render_impl(l,s,scene,work,sky,report,!!change); }
/* Explicit snapshot validates against the raw input surface and
 * the independent truth table, then converts RGB555 -> RGB565
 * for existing ABI. No claim about geometry correctness on target. */
static int ls_snapshot(struct fifo_link *l,struct local_scene *s,Word *image)
{
 unsigned i,idx,x,y;RopWord d,w,expected;int e;
 if(!s->active||s->faulted||!s->ready||!image)return ROP_BAD_RANGE;
 e=ls_wait(l,s);if(e)return e;
 e=ls_guards(l,s);if(e)return e;
 for(i=0;i<VRAM_FRAME_BYTES;i+=4){
  y=i/LS_PITCH;x=i%LS_PITCH;idx=(y%ROP_HEIGHT)*ROP_PITCH+x%ROP_PITCH;
  d=ls_read(l,s,LS_INPUT+i);w=ls_read(l,s,LS_OUTPUT+i);s->frame_read+=8;
  expected=rel_reference(red_demo.target,ROP_PATTERN,s->life?s->life->resident[0][idx/4]:ls_seed(LS_A+idx),s->life?s->life->resident[1][idx/4]:ls_seed(LS_B+idx),d);
  if(w!=expected)return ls_fault(s,ROP_MISMATCH);
  image[i/2]=stream_rgb565((Word)(w&0x7fff));image[i/2+1]=stream_rgb565((Word)((w>>16)&0x7fff));
 }
 s->snapshots++;return 0;
}
static int ls_close(struct fifo_link *l,struct local_scene *s,const RopWord *backup)
{
 unsigned i;int e;
 if(!s->active||!backup)return ROP_BAD_RANGE;
 if(s->faulted)return DELTA_FAULT;
 e=ls_wait(l,s);if(e)return e;
 e=ls_guards(l,s);if(e)return e;
 for(i=0;i<ls_bank_bytes(s);i+=4){
  if(ls_read(l,s,LS_A+i)!=ls_seed_mode(s,LS_A+i)||ls_read(l,s,ls_b(s)+i)!=ls_seed_mode(s,ls_b(s)+i)||
     (s->c_valid&&ls_read(l,s,ls_c(s)+i)!=(ls_seed_mode(s,LS_A+i)^ls_seed_mode(s,ls_b(s)+i))))return ls_fault(s,ROP_MISMATCH);
 }
 for(i=0;i<ls_extent(s);i+=4)ls_write(l,s,i,backup[i/4]);
 for(i=0;i<ls_extent(s);i+=4)if(ls_read(l,s,i)!=backup[i/4])return ls_fault(s,ROP_RESTORE);
 s->active=s->ready=s->c_valid=0;return 0;
}
#endif
