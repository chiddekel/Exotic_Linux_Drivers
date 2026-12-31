/* Counts registers that repeat their previous value within a frame, on the real level. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "demos/game.h"
#include "demos/scene.h"
#include "lib/setup.h"
#include "driver/vs3d_core.h"
struct vs3d { int x; }; static struct vs3d card;
static int nt; static unsigned dw[VS3D_MAX_CMD_BYTES/4]; static struct vs3d_cmdbuf cmd;
int vs3d_texture(struct vs3d*g,const unsigned short*p){(void)g;(void)p;return nt++;}
void vs3d_texture_changed(struct vs3d*g,int t){(void)g;(void)t;}
int vs3d_is_resident(struct vs3d*g,int t){(void)g;(void)t;return 1;}
int vs3d_hint(struct vs3d*g,const int*t,int n){(void)g;(void)t;(void)n;return 0;}
int vs3d_triangle(struct vs3d*g,const struct vs3d_vertex v[3],int t){(void)g;
 vs3d_emit(&cmd,v,t<0?0:VS3D_TEX_BASE+t%48*VS3D_TEX_BYTES);return cmd.overflow?-1:0;}
int vs3d_triangle_lit(struct vs3d*g,const struct vs3d_vertex v[3],int t){int r;cmd.lit=1;r=vs3d_triangle(g,v,t);cmd.lit=0;return r;}
static unsigned long tot,reps,regs,packed,tris,grp[3],grpn[3],per[0x600];
static void count(void){
 static unsigned last[0x4000];static char ok[0x4000];unsigned p=0;
 memset(ok,0,sizeof ok);tot+=cmd.n;
 while(p<cmd.n){unsigned r=PKT_REG(dw[p])/4,n=PKT_LEN(dw[p]),i,same=0;char d[64];
  int k=r*4==TDVDX?0:r*4==TDGDX_DBDX?1:r*4==TDXDY12?2:-1;
  for(i=0;i<n;i++){d[i]=!(ok[r+i]&&last[r+i]==dw[p+1+i])||r*4+i*4==TY01_Y12;
   if(!d[i]){same++;per[r+i-0x2d00]++;}last[r+i]=dw[p+1+i];ok[r+i]=1;}
  regs+=n;reps+=same;if(k>=0){grpn[k]++;grp[k]+=same==n;}if(k==2)tris++;
  /* best packets: dynamic programme, at least two registers in each */
  {unsigned c[65],j;c[0]=0;for(i=1;i<=n;i++){c[i]=d[i-1]?9999:c[i-1];
    for(j=0;j+2<=i;j++)if(c[j]+1+i-j<c[i])c[i]=c[j]+1+i-j;}packed+=c[n];}
  p+=n+1;}
}
static void show(const char*name){int i;
 printf("%-7s tris %lu dw/tri %.1f | registers repeated %.1f%% | DMA dwords after delta -%.1f%% | whole groups repeated: uv %.1f%% colour %.1f%%\n",
 name,tris,(double)tot/tris,100.*reps/regs,100.*(tot-packed)/tot,grpn[0]?100.*grp[0]/grpn[0]:0,grpn[1]?100.*grp[1]/grpn[1]:0);
 for(i=0;i<0x600;i++)if(per[i])printf(" %x:%.0f%%",(i+0x2d00)*4,100.*per[i]/tris);puts("");
 tot=reps=regs=packed=tris=0;memset(grp,0,sizeof grp);memset(grpn,0,sizeof grpn);memset(per,0,sizeof per);}
int main(int c,char**v){struct vs3d_world_config cfg={.wait=1};struct vs3d_world*w;struct game s;int f=0,i;
 const char*n[]={"small","medium","large"};(void)c;
 w=vs3d_world_open(&card,v[1],&cfg);if(!w)return 1;game_start(&s,w);
 while(s.crystals&&f++<5000){game_auto(&s,.05);vs3d_cmdbuf_init(&cmd,dw,sizeof dw/4,20);
  if(vs3d_stream_tick(w,&s.cam)||vs3d_draw_visible(w,s.left,s.crystals))return 2;count();}
 printf("level01: %d frames, %d crystals left\n",f,s.crystals);show("level01");vs3d_world_close(w);
 for(i=0;i<3;i++){struct scene q;nt=0;if(scene_open(&q,&card,n[i]))return 3;
  for(f=0;f<300;f++){vs3d_cmdbuf_init(&cmd,dw,sizeof dw/4,20);if(scene_draw(&q,&card,f))return 4;count();}
  show(n[i]);scene_close(&q);}
 return 0;}
