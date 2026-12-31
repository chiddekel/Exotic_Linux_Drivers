#ifndef POTOK_STREAM_H
#define POTOK_STREAM_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene.h"
#include "fifo.h"
#define STREAM_NEAR 32
#define STREAM_POLY 12
#define STREAM_BUCKETS 256
struct stream_point { int x,y,z; };
struct stream_stats { unsigned faces,culled,clipped,triangles; };
/* No expanded triangle list. 256 cached camera-space points, 512 links,
 * 256 depth bucket heads. No FPU, no 64-bit division on i386. */
struct stream_work {
 struct stream_point points[256];
 short head[STREAM_BUCKETS],next[512];
 int depth[512];
};
typedef int (*stream_emit)(void *,const struct tri_vertex *,Word);
static int stream_interpolate(int a,int b,unsigned n,unsigned d)
{
 unsigned x=(unsigned)(a>b?a-b:b-a),q=0,r=0,bit;
 if(!d||!n)return a;
 if(n>=d)return b;
 /* exact truncated |b-a|*n/d, even for extreme projected coordinates.
  * At all clipping call sites n<=d<=655350, so 3*d fits u32. */
 if(!x||n<=0x7fffffffu/x)q=x*n/d;
 else{
  for(bit=1u<<30;bit;bit>>=1){
   r=2*r+((x&bit)?n:0);
   q=2*q+r/d;r%=d;
  }
 }
 return a>b?a-(int)q:a+(int)q;
}
static int stream_near(const struct stream_point *in,int n,struct stream_point *out)
{
 int i,count=0,ai,bi;
 struct stream_point a,b,c;
 for(i=0;i<n;i++){
  a=in[(i+n-1)%n];b=in[i];ai=a.z>=STREAM_NEAR;bi=b.z>=STREAM_NEAR;
  if(ai!=bi){
   unsigned d=(unsigned)(a.z>b.z?a.z-b.z:b.z-a.z);
   unsigned f=(unsigned)(a.z>STREAM_NEAR?a.z-STREAM_NEAR:STREAM_NEAR-a.z);
   c.x=stream_interpolate(a.x,b.x,f,d);c.y=stream_interpolate(a.y,b.y,f,d);
   c.z=STREAM_NEAR;out[count++]=c;
  }
  if(bi)out[count++]=b;
 }
 return count;
}
static int stream_distance(struct tri_vertex v,unsigned plane)
{
 switch(plane){case 0:return v.x;case 1:return WIDTH-1-v.x;case 2:return v.y;default:return HEIGHT-1-v.y;}
}
static int stream_clip(const struct tri_vertex *in,int n,struct tri_vertex *out,unsigned plane)
{
 int i,count=0,da,db;
 struct tri_vertex a,b,c;
 for(i=0;i<n;i++){
  a=in[(i+n-1)%n];b=in[i];da=stream_distance(a,plane);db=stream_distance(b,plane);
  if((da>=0)!=(db>=0)){
   unsigned d=(unsigned)(da>db?da-db:db-da),f=(unsigned)(da<0?-da:da);
   c.x=stream_interpolate(a.x,b.x,f,d);c.y=stream_interpolate(a.y,b.y,f,d);
   switch(plane){case 0:c.x=0;break;case 1:c.x=WIDTH-1;break;case 2:c.y=0;break;default:c.y=HEIGHT-1;}
   if(count>=STREAM_POLY)return -1;
   out[count++]=c;
  }
  if(db>=0){if(count>=STREAM_POLY)return -1;out[count++]=b;}
 }
 return count;
}
static Word stream_rgb555(Word c)
{ return (Word)(((c>>1)&0x7fe0u)|(c&31u)); }
static Word stream_rgb565(Word c)
{ return (Word)(((c&0x7fe0u)<<1)|((c&0x0200u)>>4)|(c&31u)); }
static int stream_emit_face(const struct stream_point *a,const struct stream_point *b,
                            const struct stream_point *c,Word color,stream_emit emit,void *ctx,
                            struct stream_stats *stats)
{
 struct stream_point v[3],near[4];
 struct tri_vertex p[STREAM_POLY],q[STREAM_POLY],t[3],*src=p,*dst=q,*tmp;
 int i,n,old,area,e;
 unsigned plane;
 v[0]=*a;v[1]=*b;v[2]=*c;
 n=stream_near(v,3,near);if(n<3){stats->culled++;return 0;}
 if(a->z<STREAM_NEAR||b->z<STREAM_NEAR||c->z<STREAM_NEAR)stats->clipped++;
 for(i=0;i<n;i++){
  p[i].x=WIDTH/2+160*near[i].x/near[i].z;
  p[i].y=HEIGHT/2-160*near[i].y/near[i].z;
 }
 for(plane=0;plane<4;plane++){
  old=n;
  for(i=0;i<n;i++)if(stream_distance(src[i],plane)<0)break;
  n=stream_clip(src,n,dst,plane);
  if(n<0)return ROP_BAD_RANGE;
  if(n<3){stats->culled++;return 0;}
  if(i<old)stats->clipped++;
  tmp=src;src=dst;dst=tmp;
 }
 old=stats->triangles;
 for(i=1;i+1<n;i++){
  t[0]=src[0];t[1]=src[i];t[2]=src[i+1];
  area=(t[1].x-t[0].x)*(t[2].y-t[0].y)-(t[1].y-t[0].y)*(t[2].x-t[0].x);
  if(!area)continue;
  e=emit(ctx,t,color);if(e)return e;
  stats->triangles++;
 }
 if((unsigned)old==stats->triangles)stats->culled++;
 return 0;
}
/* Average-depth painter order, bucket 0 near, 255 far. Stable face ID
 * within a bucket; no Z buffer. Intersecting polygons may be incorrect.
 * Clip before packet creation, not after sending to the device. */
static int stream_scene(const Scene *s,struct stream_work *w,stream_emit emit,void *ctx,
                        struct stream_stats *stats)
{
 int i,j,bucket,z,e;
 short *at;
 Record p,t;
 *stats=(struct stream_stats){0};
 if(!s->ready)return ROP_BAD_RANGE;
 for(i=0;i<256;i++){
  p=s->p[i];w->points[i]=(struct stream_point){p.a-s->cam.a,p.b-s->cam.b,p.c-s->cam.c};
  w->head[i]=-1;
 }
 for(i=511;i>=0;i--){
  t=s->t[i];if(!t.op)continue;
  stats->faces++;
  if(t.op!=FACE||t.a<0||t.a>=256||t.b<0||t.b>=256||t.c<0||t.c>=256||
     !s->p[t.a].op||!s->p[t.b].op||!s->p[t.c].op)return ROP_BAD_RANGE;
  z=(w->points[t.a].z+w->points[t.b].z+w->points[t.c].z)/3;
  bucket=z<=0?0:z/256;if(bucket>=STREAM_BUCKETS)bucket=STREAM_BUCKETS-1;
  w->depth[i]=z;
  at=&w->head[bucket];
  while(*at>=0 && w->depth[*at]>z)at=&w->next[*at];
  w->next[i]=*at;*at=(short)i;
 }
 for(j=STREAM_BUCKETS-1;j>=0;j--)
  for(i=w->head[j];i>=0;i=w->next[i]){
   t=s->t[i];
   e=stream_emit_face(&w->points[t.a],&w->points[t.b],&w->points[t.c],
       stream_rgb555(t.color),emit,ctx,stats);
   if(e)return e;
#ifdef __KERNEL__
   cond_resched();
#endif
  }
 return 0;
}
struct stream_sink { struct fifo_link *link;struct fifo_state state;struct fifo_stats stats; };
static int stream_fifo_emit(void *ctx,const struct tri_vertex *v,Word color)
{
 struct stream_sink *s=ctx;
 unsigned r=(color>>10)&31,g=(color>>5)&31,b=color&31;
 return fifo_submit_view(s->link,&s->state,&s->stats,v,r*255/31,g*255/31,b*255/31,WIDTH,HEIGHT);
}
#endif
