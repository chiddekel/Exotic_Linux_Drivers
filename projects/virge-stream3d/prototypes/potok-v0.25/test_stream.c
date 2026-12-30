/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "stream_model.h"
static Scene scene,next;
static Frame frame;
static struct stream_work work;
static struct stream_model model;
static struct vram_pool pool;
static RopWord backup[STREAM_SCRATCH/4],original[STREAM_SCRATCH/4];
static Word image[PIXELS],reference[PIXELS];
static void rec(unsigned op,unsigned id,int a,int b,int c,Word color)
{ frame.r[frame.h.n++]=(Record){op,id,a,b,c,color}; }
static void base(void)
{
 memset(&frame,0,sizeof(frame));frame.h.tag=MAGIC;
 rec(RESET,0,0,0,0,0);
}
static void face(unsigned id,int z,Word color)
{
 unsigned j=id*3;
 rec(POINT,j,-30,-30,z,0);rec(POINT,j+1,30,-30,z,0);
 rec(POINT,j+2,0,30,z,0);rec(FACE,id,j,j+1,j+2,color);
}
static int capture(void *ctx,const struct tri_vertex *v,Word color)
{
 unsigned *count=ctx;struct tri_regs r;
 (void)color;assert(!tri_build_view(v,&r,WIDTH,HEIGHT));(*count)++;return 0;
}
int main(void)
{
 struct stream_report r;
 struct stream_stats stats;
 struct vram_handle handles[64],old,newh;
 unsigned i,j,off,bytes,last,number=0,count=0,fullwrites;
 unsigned rng=12345;
 base();face(0,100,0xf800);face(1,200,0x001f);
 assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 for(i=0;i<STREAM_SCRATCH/4;i++)model.vram[i]=i*123u+7;
 memcpy(original,model.vram,sizeof(original));
 assert(!sm_render(&model,&scene,&work,0,backup,reference,0,&r));
 assert(r.geometry.faces==2&&r.geometry.triangles==2&&r.restored&&r.submitted==r.completed);
 assert(reference[120*WIDTH+160]==0xf800&&r.red>100);
 assert(!memcmp(original,model.vram,sizeof(original)));
 fullwrites=r.fifo.writes;
 assert(!sm_render(&model,&scene,&work,0,backup,image,DELTA_ALL,&r));
 assert(!memcmp(image,reference,sizeof(image))&&r.fifo.writes<fullwrites);
 printf("Scene A/B: %u -> %u MMIO writes, %u drawn triangles\n",fullwrites,r.fifo.writes,r.geometry.triangles);
 /* Near clipping + huge projection + fully invisible face. */
 base();
 rec(POINT,0,-32768,-32768,32767,0);rec(POINT,1,32767,-32768,32767,0);
 rec(POINT,2,0,32767,-1,0);rec(FACE,0,0,1,2,0x07e0);
 rec(POINT,3,20000,20000,32,0);rec(POINT,4,21000,20000,32,0);
 rec(POINT,5,20500,21000,32,0);rec(FACE,1,3,4,5,31);
 face(2,-100,0xf800);
 assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
 assert(!stream_scene(&scene,&work,capture,&count,&stats));
 assert(count==stats.triangles&&count>0&&stats.culled>=2&&stats.clipped>0);
 assert(!sm_render(&model,&scene,&work,0,backup,image,0,&r)&&r.non_sky>0&&r.restored);
 /* Reject malformed scene without modifying committed scene. */
 frame.r[frame.h.n-1].a=-1;
 assert(scene_prepare(&scene,&next,&frame,SIZE(&frame))&&scene.t[2].a==6);
 /* Fuzz extremes: no unbounded coordinates reach a register packet. */
 for(i=0;i<3000;i++){
  struct stream_point v[3];
  for(j=0;j<3;j++){
   rng=1664525u*rng+1013904223u;v[j].x=(int)(rng%131071)-65535;
   rng=1664525u*rng+1013904223u;v[j].y=(int)(rng%131071)-65535;
   rng=1664525u*rng+1013904223u;v[j].z=(int)(rng%131071)-65535;
  }
  stats=(struct stream_stats){0};
  assert(!stream_emit_face(v,v+1,v+2,31,capture,&number,&stats));
 }
 assert(number>0);
 /* Allocator: no overlap, exhaustion, generation-checked handles. */
 assert(VRAM_FRONT==0&&VRAM_TEX_START==2*VRAM_FRAME_PAD&&VRAM_TEX_END<=VRAM_BYTES);
 last=VRAM_TEX_START;
 for(i=0;i<64;i++){
  if(vram_alloc(&pool,256,256,&handles[i]))break;
  assert(!vram_lookup(&pool,handles[i],&off,&bytes)&&off>=last);
  last=off+bytes;assert(last<=VRAM_TEX_END);
 }
 assert(i==13);old=handles[0];
 assert(!vram_release(&pool,old)&&vram_lookup(&pool,old,&off,&bytes));
 assert(!vram_alloc(&pool,256,256,&newh)&&newh.slot==old.slot&&newh.generation!=old.generation);
 assert(vram_release(&pool,old));assert(vram_alloc(&pool,255,8,&newh));
 assert(!stream_valid_base(0)&&!stream_valid_base(VRAM_BYTES-STREAM_SCRATCH+4096));
 assert(stream_valid_base(VRAM_BYTES-STREAM_SCRATCH));
 model.mode=2;model.draws=0;
 assert(sm_render(&model,&scene,&work,0,backup,image,0,&r)==ROP_MISMATCH&&r.restored);
 puts("Scene near/screen clipping, painter order, VRAM budget, guard and stale handles PASS");
 printf("Fuzz clipped output: %u triangles, texture pool %u KiB, scratch %u KiB\n",number,(VRAM_TEX_END-VRAM_TEX_START)/1024,STREAM_SCRATCH/1024);
 return 0;
}
