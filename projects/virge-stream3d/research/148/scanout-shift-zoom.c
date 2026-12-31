/* Old frame held, or moved by the scanout start address, against the true new frame. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "demos/game.h"
#include "tests/model.h"
#include "driver/vs3d_core.h"
struct vs3d{int x;};static struct vs3d card;static int nt;
static unsigned dw[VS3D_MAX_CMD_BYTES/4];static struct vs3d_cmdbuf cmd;static unsigned char vram[VS3D_VRAM_BYTES];
int vs3d_texture(struct vs3d*g,const unsigned short*p){(void)g;(void)p;return nt++;}
void vs3d_texture_changed(struct vs3d*g,int t){(void)g;(void)t;}
int vs3d_is_resident(struct vs3d*g,int t){(void)g;(void)t;return 1;}
int vs3d_hint(struct vs3d*g,const int*t,int n){(void)g;(void)t;(void)n;return 0;}
/* The texture becomes a 8x8 texel checker number: colour = which patch of which polygon is seen. */
static unsigned short tex[128*128];
int vs3d_triangle(struct vs3d*g,const struct vs3d_vertex v[3],int t){(void)g;vs3d_emit(&cmd,v,t<0?0:VS3D_TEX_BASE);return cmd.overflow?-1:0;}
int vs3d_triangle_lit(struct vs3d*g,const struct vs3d_vertex v[3],int t){return vs3d_triangle(g,v,t);}
static double px;static long nf;
static int render(struct vs3d_world*w,struct vs3d_camera*c,unsigned short*o){
 vs3d_cmdbuf_init(&cmd,dw,sizeof dw/4,20);memset(vram+VS3D_BUF0,0,VS3D_PITCH*240);
 if(vs3d_stream_tick(w,c)||vs3d_draw_visible(w,0,0))return -1;
 model_run(vram,VS3D_BUF0,dw,cmd.n);memcpy(o,vram+VS3D_BUF0,VS3D_PITCH*240);px+=cmd.pixels;nf++;return 0;}

/* Play at 60 steps per second, draw every Nth step, and look at every step. */
int main(int c,char**v){int N;(void)c;
 for(N=2;N<=4;N++){struct vs3d_world_config cfg={.wait=1};struct vs3d_world*w;struct game s;
  static unsigned short A[76800],B[76800];struct vs3d_camera q={0};int i,f=0,x,y,big=0;
  double hold=0,warp=0,th=0,tw=0;long n=0,tn=0,edge=0,all=0;nt=0;
  for(i=0;i<128*128;i++)tex[i]=0x8000|((i%128)/8<<5|(i/128)/8)*67%0x7fff;
  memcpy(vram+VS3D_TEX_BASE,tex,sizeof tex);
  w=vs3d_world_open(&card,v[1],&cfg);if(!w)return 1;game_start(&s,w);
  while(s.crystals&&f<2400){struct vs3d_camera t;int d;double dy;long h=0,m=0,k=0;
   game_auto(&s,1/60.);t=s.cam;
   if(f++%N==0){q=t;if(render(w,&q,A))return 2;continue;}
   if(render(w,&t,B))return 2;
   dy=remainder(t.yaw-q.yaw,2*M_PI);d=(int)lround(FOC*tan(dy));d&=~1; /* the start address moves by 2 pixels */
   if(abs(d)>big)big=abs(d);
   /* shift and zoom about the middle of the screen; best of 9 zooms = upper bound */
   {int z;long best=0;for(z=0;z<=16;z+=2){long g=0;double e=1/(1+z/100.);
     for(y=0;y<240;y++){int yy=(int)floor(120+(y+.5-120)*e);for(x=0;x<320;x++){int xx=(int)floor(160+(x+.5-160)*e)+d;
       if(xx>=0&&xx<320)g+=A[yy*320+xx]==B[y*320+x];}}
     if(!z)m=g;if(g>best)best=g;}
    h=best;k=76800;(void)edge;all++;}
n+=k;hold+=h;warp+=m;if(d){tn+=k;th+=h;tw+=m;}}
  printf("draw 1 of %d steps: all: best zoom %.1f%%, moved %.1f%%; turning: best zoom %.1f%%, moved %.1f%% (%.0f%% of them); largest move %d px, margin pixels %.1f%%\n",
   N,100*hold/n,100*warp/n,100*th/tn,100*tw/tn,100.*tn/n,big,100.*edge/all);vs3d_world_close(w);}
 return 0;}
