#include "scene.h"
typedef struct { int x,y,q; } Projected;
typedef struct {
 Scene scene,next;
 Projected screen[256];
 Word image[PIXELS], depth[PIXELS];
} Engine;
typedef char budget[sizeof(Engine)<=2097152 ? 1:-1];
static int edge(Projected a,Projected b,int x,int y)
{
 return (b.x-a.x)*(y-a.y)-(b.y-a.y)*(x-a.x);
}
static void triangle(Engine *e,Projected a,Projected b,Projected c,Word color)
{
 int x,y,u,v,w,i,z,area,left,right,top,bottom;
 Projected swap;
 if(!a.q || !b.q || !c.q) return;
 area=edge(a,b,c.x,c.y);
 if(!area) return;
 if(area<0){swap=b;b=c;c=swap;area=-area;}
 left=right=a.x;top=bottom=a.y;
#define EXTEND(p) do { if(p.x<left) left=p.x; if(p.x>right) right=p.x; \
 if(p.y<top){top=p.y;} if(p.y>bottom){bottom=p.y;} } while(0)
 EXTEND(b);EXTEND(c);
#undef EXTEND
 if(left<0) left=0;
 if(right>=WIDTH) right=WIDTH-1;
 if(top<0) top=0;
 if(bottom>=HEIGHT) bottom=HEIGHT-1;
 for(y=top;y<=bottom;y++) for(x=left;x<=right;x++){
  u=edge(b,c,x,y);v=edge(c,a,x,y);w=area-u-v;
  if(u<0 || v<0 || w<0) continue;
  /* q <= 1024, projected coordinates restricted to +/- 480 around centre */
  z=(u*a.q+v*b.q+w*c.q)/area;
  i=y*WIDTH+x;
  if(z>e->depth[i]){e->depth[i]=(Word)z;e->image[i]=color;}
 }
}
static int submit_frame(Engine *e,const Frame *f,unsigned bytes)
{
 Scene *s=&e->scene;
 unsigned i;
 if(scene_apply(s,&e->next,f,bytes))return -1;
 for(i=0;i<256;i++){
  Record p=s->p[i];
  int x=p.a-s->cam.a,y=p.b-s->cam.b,z=p.c-s->cam.c;
  e->screen[i].q=0;
  if(!p.op || z<32 || z>32767 || x< -3*z || x>3*z || y< -3*z || y>3*z) continue;
  e->screen[i].x=160+160*x/z;e->screen[i].y=120-160*y/z;e->screen[i].q=32768/z;
 }
 for(i=0;i<PIXELS;i++){e->image[i]=f->h.sky;e->depth[i]=0;}
 for(i=0;i<512;i++){
  Record t=s->t[i];
  if(t.op) triangle(e,e->screen[t.a],e->screen[t.b],e->screen[t.c],t.color);
#ifdef __KERNEL__
  if(!(i&7)) cond_resched();
#endif
 }
 return 0;
}
