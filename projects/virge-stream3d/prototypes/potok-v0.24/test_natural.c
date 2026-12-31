/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "local_model.h"
#include "scene_flow.h"
static struct local_model m[2];
static struct local_scene s[2];
static struct life_state life[2];
static struct stream_work work[2];
static Scene scene,next,slots[2];
static struct scene_flow flow;
static Frame f;
static RopWord backup[2][ATLAS_MAX_BYTES/4];
static struct rop_io io[2]={{&m[0],lm_read,lm_write,lm_vread,lm_vwrite,lm_idle},{&m[1],lm_read,lm_write,lm_vread,lm_vwrite,lm_idle}};
static struct fifo_link l[2]={{&io[0],0},{&io[1],0}};
static void add(Word op,Word id,Coord a,Coord b,Coord c,Word color)
{ f.r[f.h.n++]=(Record){op,id,a,b,c,color}; }
static void run(unsigned budget)
{
 unsigned b,i,change,mmio,reads,writes,polls,draws,was_idle,idle=0,copies=0,scans=0,oldcopies=0;
 struct scene_ticket ticket;Word sky=0;
 struct stream_report r;struct life_batch u={0};
 memset(slots,0,sizeof slots);scene_flow_init(&flow,&slots[0],&slots[1]);
 memset(m,0,sizeof m);memset(s,0,sizeof s);memset(&scene,0,sizeof scene);
 for(b=0;b<2;b++){
  m[b].direct=4;m[b].drain=4;assert(!atlas_select(budget,&m[b].atlas));
  assert(!ls_open_config(&l[b],&s[b],LOCAL_BASE,DELTA_ALL,backup[b],4,budget,&life[b],33));
 }
 for(i=0;i<33;i++){
  f.h=(Header){MAGIC,(Word)i,0,sky};
  add(CAMERA,0,0,0,0,0);
  switch(i){
  case 0:f.h.n=0;add(RESET,0,0,0,0,0);add(POINT,0,-12,-12,200,0);add(POINT,1,12,-12,200,0);add(POINT,2,0,12,200,0);add(FACE,0,0,1,2,0xf800);break;
  case 2:add(POINT,0,-12,-12,200,0);add(FACE,0,0,1,2,0xf800);add(MASK,0,0,0,0,0xffff);add(ERASE,1,0,0,0,0);break;
  case 4:add(POINT,0,-24,-12,200,0);break;
  case 6:add(MASK,0,-1,0,0,0xf81f);break;
  case 8:add(ERASE,0,0,0,0,0);break;
  case 10:add(FACE,0,0,1,2,0x07e0);break;
  case 12:f.h.sky=sky=0x2222;break;
  case 14:u.count=1;u.flags=0;u.patch[0]=(struct life_patch){0,0,life[1].resident[0][0]^(ROP_PATTERN&~life[1].resident[1][0])};break;
  case 16:u.count=1;u.flags=0;u.patch[0]=(struct life_patch){1,2,life[1].resident[1][2]^~0u};break;
  case 18:u.count=0;u.flags=LIFE_EVICT_C;break;
  case 20:u.count=0;u.flags=LIFE_RESET;break;
  case 22:add(POINT,2,0,24,200,0);break;
  case 24:add(POINT,2,0,12,200,0);add(POINT,2,0,24,200,0);break; /* conservative cancellation */
  case 26:f.h.n=0;add(RESET,0,0,0,0,0);break;
  default:break;
  }
  if(i==14||i==16||i==18||i==20)for(b=0;b<2;b++)assert(!ls_stage(&s[b],&u));
  assert(!scene_prepare_delta(&scene,&next,&f,SIZE(&f),&change));
  assert(!scene_flow_prepare(&flow,&f,SIZE(&f),&ticket)&&ticket.changed==change);
  copies+=ticket.copied;scans+=ticket.scanned;oldcopies+=1+(f.r[0].op!=RESET);
  if(i==2)assert(!change);
  if(i==24)assert(change);
  mmio=m[1].mmio;reads=m[1].reads;writes=m[1].writes;polls=m[1].status_reads;draws=m[1].draws;
  was_idle=s[1].ready&&!change&&s[1].natural_sky==stream_rgb555(f.h.sky)&&!life[1].pending;idle+=was_idle;
  assert(!ls_render(&l[0],&s[0],&next,&work[0],f.h.sky,&r));
  assert(!ls_render_natural(&l[1],&s[1],ticket.view,&work[1],f.h.sky,&r,change));
  if(i==14||i==16||i==18||i==20)assert(draws==m[1].draws);
  if(was_idle){
   assert(mmio==m[1].mmio&&reads==m[1].reads&&writes==m[1].writes&&polls==m[1].status_reads&&draws==m[1].draws);
  }
  if(i==14||i==18)assert(mmio==m[1].mmio); /* no ROP/TRI command */
  assert(s[1].natural_idle==idle);
  assert(!memcmp(m[0].vram+LS_INPUT/4,m[1].vram+LS_INPUT/4,VRAM_FRAME_BYTES));
  assert(!memcmp(m[0].vram+LS_OUTPUT/4,m[1].vram+LS_OUTPUT/4,VRAM_FRAME_BYTES));
  scene_flow_commit(&flow,&ticket);scene=next;
  assert(!memcmp(flow.live->p,scene.p,sizeof scene.p)&&!memcmp(flow.live->t,scene.t,sizeof scene.t)&&!memcmp(&flow.live->cam,&scene.cam,sizeof scene.cam)&&flow.live->seq==scene.seq);
 }
 f.h.seq=33;f.h.n=0;add(MASK,0,0,0,0,0);
 change=77;assert(scene_prepare_delta(&scene,&next,&f,SIZE(&f),&change)==-1&&change==77);
 printf("Flow: whole scene copies %u/%u, full face scans 33/%u, bytes copied %u/%u\n",oldcopies,copies,scans,oldcopies*(unsigned)sizeof(Scene),copies*(unsigned)sizeof(Scene));
 assert(copies<oldcopies&&!scans);
 printf("Natural %u KiB frames=%u idle=%u geometry=%u ROP frames=%u; blits=%u/%u MMIO=%u/%u status=%u/%u VRAM reads=%u/%u\n",budget,s[1].frames,idle,s[1].natural_geometry,s[1].natural_rop,m[0].blits,m[1].blits,m[0].mmio,m[1].mmio,m[0].status_reads,m[1].status_reads,m[0].reads,m[1].reads);
 for(b=0;b<2;b++)assert(!ls_close(&l[b],&s[b],backup[b])&&!memcmp(m[b].vram,backup[b],ls_extent(&s[b])));
}
int main(void){run(384);run(336);run(420);puts("Natural TRC event certificate, zero device accesses on idle, raw equivalence and restoration PASS");return 0;}
