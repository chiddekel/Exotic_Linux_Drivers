/* Shown between two drawn frames: the old picture, moved and enlarged by the scanout.
 * The enlargement comes from distances in the grid of walls, never from the true picture. */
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


static double wall(const struct vs3d_world*w,double x,double z,double dx,double dz){ /* distance along (dx,dz) */
 double t=0;while(t<60&&!vs3d_world_wall(w,(int)floor((x+dx*t)/V3D_CELL),(int)floor((z+dz*t)/V3D_CELL)))t+=.05;return t;}
static int up(const void*a,const void*b){double d=*(const double*)a-*(const double*)b;return d<0?-1:d>0;}
/* Median depth of 7 x 5 points of the screen: 7 rays on the CPU, floor and ceiling by division. */
static double depth(const struct vs3d_world*w,const struct vs3d_camera*c){
 double z[35],s=sin(c->yaw),k=cos(c->yaw);int i,j,n=0;
 for(i=-3;i<=3;i++){double r=i*45/FOC,d=wall(w,c->x,c->z,s+k*r,k-s*r);
  for(j=-2;j<=2;j++){double y=j*48/FOC,f=y>0?(V3D_CELL-c->y)/y:y<0?c->y/-y:1e9;z[n++]=d<f?d:f;}}
 qsort(z,n,sizeof*z,up);return z[n/2];}
enum{HELD,MOVED,FIXED,RAYS,ORACLE,KINDS};
static const char*name[]={"old","moved","moved+zoom fixed 3.0","moved+zoom by rays","moved+best of 9"};
static unsigned short A[76800],B[76800];
/* near: the right colour within 1 pixel */
static void score(int d,double mv,double e,long*hit,long*nearby){int x,y,i,j;*hit=*nearby=0;
 for(y=0;y<240;y++){int yy=(int)floor(120+(y+.5-120)*e);for(x=0;x<320;x++){
  int xx=(int)floor(160+(x+.5-160+mv)*e)+d,ok=0;
  if(xx<0||xx>319)continue;
  if(A[yy*320+xx]==B[y*320+x]){++*hit;++*nearby;continue;}
  for(j=-1;j<=1;j++)for(i=-1;i<=1;i++)if(xx+i>=0&&xx+i<320&&yy+j>=0&&yy+j<240)ok|=A[(yy+j)*320+xx+i]==B[y*320+x];
  *nearby+=ok;}}}
/* scanout-zoom level.v3d N: every Nth step is drawn */
int main(int c,char**v){int N=c>2?atoi(v[2]):2;if(c<2||N<2)return 2;{struct vs3d_world_config cfg={.wait=1};struct vs3d_world*w;struct game s;struct vs3d_camera q={0};
  double sum[KINDS]={0},nr[KINDS]={0},walk[KINDS]={0};long n=0,wn=0;int i,k,f=0;double Z=3;nt=0;
  for(i=0;i<128*128;i++)tex[i]=0x8000|((i%128)/8<<5|(i/128)/8)*67%0x7fff;
  memcpy(vram+VS3D_TEX_BASE,tex,sizeof tex);
  w=vs3d_world_open(&card,v[1],&cfg);if(!w)return 1;game_start(&s,w);
  while(s.crystals&&f<2400){struct vs3d_camera t;int d;double dy,fw,sd,g[KINDS]={0,0,3,0,0};
   game_auto(&s,1/60.);t=s.cam;
   if(f++%N==0){q=t;if(render(w,&q,A))return 2;Z=depth(w,&q);continue;}
   if(render(w,&t,B))return 2;
   dy=remainder(t.yaw-q.yaw,2*M_PI);d=(int)lround(FOC*tan(dy))&~1;
   fw=(t.x-q.x)*sin(q.yaw)+(t.z-q.z)*cos(q.yaw);sd=(t.x-q.x)*cos(q.yaw)-(t.z-q.z)*sin(q.yaw);
   g[RAYS]=Z;n++;if(!d)wn++;
   for(k=0;k<KINDS;k++){long h=0,m=0;
    if(k==HELD)score(0,0,1,&h,&m);else if(k==MOVED)score(d,0,1,&h,&m);
    else if(k==ORACLE){int z;for(z=0;z<=16;z+=2){long a,b;score(d,0,1/(1+z/100.),&a,&b);if(a>h)h=a;if(b>m)m=b;}}
    else{double y=fmax(g[k]-fw,.3);score(d,FOC*sd/y,fmin(1,y/(y+fw)),&h,&m);} /* the card can only enlarge */
    sum[k]+=h;nr[k]+=m;if(!d)walk[k]+=h;}}
  printf("draw 1 of %d (%ld shown between, %ld of them without turning)\n",N,n,wn);
  for(k=0;k<KINDS;k++)printf("  %-22s exact %.1f%%  within 1 px %.1f%%  exact without turning %.1f%%\n",name[k],100*sum[k]/n/76800,100*nr[k]/n/76800,100*walk[k]/wn/76800);
  vs3d_world_close(w);}
 return 0;}
