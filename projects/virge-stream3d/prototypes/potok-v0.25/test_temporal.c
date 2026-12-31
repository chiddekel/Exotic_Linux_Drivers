/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include "local_model.h"
#include "stream_model.h"
static struct local_model m[2];
static struct local_scene s[2];
static struct life_state life[2];
static struct temporal_state t;
static struct stream_work work[2],rw;
static struct stream_model independent;
static struct resident_scene ref;
static Scene scene,next;static Frame frame;
static RopWord backup[2][ATLAS_MAX_BYTES/4],orig[ATLAS_MAX_BYTES/4],refbackup[STREAM_SCRATCH/4];
static Word out[2][PIXELS];
static struct rop_io io[2]={{&m[0],lm_read,lm_write,lm_vread,lm_vwrite,lm_idle},{&m[1],lm_read,lm_write,lm_vread,lm_vwrite,lm_idle}};
static struct fifo_link l[2]={{&io[0],0},{&io[1],0}};
static struct rop_io ri={&independent,sm_read,sm_write,sm_vread,sm_vwrite,sm_idle};
static struct fifo_link rl={&ri,0};
static void fresh(unsigned budget)
{
 unsigned i,b;
 memset(m,0,sizeof m);memset(s,0,sizeof s);memset(&scene,0,sizeof scene);
 memset(&ref,0,sizeof ref);memset(&independent,0,sizeof independent);
 for(i=0;i<ATLAS_MAX_BYTES/4;i++)orig[i]=i*79u+333u;
 for(b=0;b<2;b++){
  memcpy(m[b].vram,orig,sizeof orig);m[b].direct=4+b;m[b].drain=4;
  assert(!atlas_select(budget,&m[b].atlas));
  assert(!ls_open_ex(&l[b],&s[b],LOCAL_BASE,DELTA_ALL,backup[b],4+b,budget,&life[b],33,b?&t:0));
 }
 assert(!rs_open(&rl,&ref,MODEL_BASE,DELTA_ALL,refbackup));
}
static void check_frame(Word sky,int snapshot)
{
 struct stream_report r;unsigned i,b;
 for(b=0;b<2;b++)assert(!ls_render(&l[b],&s[b],&scene,&work[b],sky,&r));
 assert(!rs_render(&rl,&ref,&scene,&rw,sky,&r));
 for(i=0;i<VRAM_FRAME_BYTES/4;i++){
  assert(m[1].vram[LS_INPUT/4+i]==independent.vram[STREAM_TARGET/4+i]);
  assert(m[0].vram[LS_INPUT/4+i]==m[1].vram[LS_INPUT/4+i]);
  assert(m[0].vram[LS_OUTPUT/4+i]==m[1].vram[LS_OUTPUT/4+i]);
 }
 if(snapshot){
  for(b=0;b<2;b++)assert(!ls_snapshot(&l[b],&s[b],out[b]));
  assert(!memcmp(out[0],out[1],sizeof out[0]));
 }
}
static void stage(struct life_batch *u)
{
 unsigned b;
 for(b=0;b<2;b++)assert(!ls_stage(&s[b],u));
}
static void report(const char *name,unsigned budget)
{
 unsigned b;
 for(b=0;b<2;b++){
  assert(!ls_close(&l[b],&s[b],backup[b])&&!memcmp(orig,m[b].vram,sizeof orig));
  assert(s[b].rop.triggers==m[b].blits&&s[b].rop.writes+s[b].tri.writes==m[b].mmio);
 }
 assert(!rs_close(&rl,&ref,refbackup));
 printf("%s %u KiB frames=%u baseline/temporal ROP=%u/%u MMIO=%u/%u TRI=%u/%u rect=%u/%u polls=%u/%u\n",
 name,budget,s[1].frames,s[0].rop.triggers,s[1].rop.triggers,s[0].rop.writes,s[1].rop.writes,s[0].tri.triggers,s[1].tri.triggers,
 s[0].rop_rect_bytes,s[1].rop_rect_bytes,s[0].rop.polls,s[1].rop.polls);
 printf("geometry=%u reuse=%u full=%u partial=%u skip=%u dirty_tiles=%u skipped_tiles=%u output_pixels=%u\n",
 t.geometry_frames,t.reused_geometry,t.full_output,t.partial_output,t.reused_output,t.dirty_tiles,t.skipped_tiles,t.output_pixels);
 assert(t.full_output+t.partial_output+t.reused_output==s[1].frames);
}
static void demo(void)
{
 FILE *f=fopen("SCENE.PTK","rb");assert(f);fresh(384);
 while(fread(&frame.h,1,8,f)==8){
  assert(frame.h.n<=1024&&fread(frame.r,12,frame.h.n,f)==frame.h.n);
  assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));check_frame(frame.h.sky,1);
 }
 fclose(f);assert(s[1].frames==33);report("Demo",384);
}
static void point(unsigned id,int x,int y,int z)
{scene.p[id]=(Record){POINT,id,x,y,z,0};}
static void face(unsigned id,unsigned a,unsigned b,unsigned c,Word color)
{scene.t[id]=(Record){FACE,id,a,b,c,color};}
static void synthetic(unsigned budget)
{
 struct life_batch u={0};unsigned i,oldblits,oldtris;Word sky=0x1084;
 fresh(budget);scene.ready=1;
 point(0,-12,-12,200);point(1,12,-12,200);point(2,0,12,200);
 point(3,-30,-24,240);point(4,30,-24,240);point(5,0,30,240);
 face(0,0,1,2,0xf800);face(1,3,4,5,0x07e0);
 for(i=0;i<33;i++){
  oldblits=s[1].rop.triggers;oldtris=s[1].tri.triggers;
  scene.seq=i;
  switch(i){
  case 3:point(0,-24,-12,200);break;
  case 5:scene.t[0].color=0x001f;break;
  case 7:scene.t[0].op=0;break;
  case 9:face(0,0,1,2,0xf800);break;
  case 11:point(0,-24,-12,300);point(1,12,-12,300);point(2,0,12,300);break;
  case 13:scene.cam.a=4;break;
  case 15:sky=0x2222;break;
  case 17: /* change A only where P=1 and B=0 => same transfer function */
   u.count=1;u.flags=0;u.patch[0]=(struct life_patch){0,0,life[1].resident[0][0]^(ROP_PATTERN&~life[1].resident[1][0])};
   assert(u.patch[0].value!=life[1].resident[0][0]);stage(&u);assert(!temp_bank_changed(&life[1]));break;
  case 19: /* true change to B */
   u.count=1;u.flags=0;u.patch[0]=(struct life_patch){1,2,life[1].resident[1][2]^~0u};stage(&u);assert(temp_bank_changed(&life[1]));break;
  case 21:u.count=0;u.flags=LIFE_EVICT_C;stage(&u);break;
  case 23:point(2,0,24,300);break;
  case 25:u.count=0;u.flags=LIFE_RESET;stage(&u);break;
  case 27:point(0,-32768,-12,16);break; /* near + viewport clipping */
  case 29:scene.t[0].op=0;scene.t[1].op=0;break;
  case 31:point(0,0,0,100);point(1,30,0,100);point(2,0,30,100);face(0,0,1,2,0xffff);break;
  default:break;
  }
  check_frame(sky,1);
  if(i==1||i==17||i==21){assert(s[1].rop.triggers==oldblits&&s[1].tri.triggers==oldtris);}
  if(i==21)assert(!s[1].c_valid);
  if(i==23)assert(s[1].c_valid);
 }
 assert(t.partial_output&&t.reused_output&&t.reused_geometry);
 assert(s[1].rop.triggers<s[0].rop.triggers&&s[1].tri.triggers<s[0].tri.triggers);
 report("Synthetic",budget);
}
int main(void)
{
 struct stream_report r;struct ls_shadow sh={~0u,~0u,~0u,~0u,256,0};
 unsigned before,i,k;RopWord bit,a,b,na,nb;
 /* Exhaustive single-bit changes in both operands with the actual P;
  * compare the pruning predicate to the independent truth table. */
 memset(&life[0],0,sizeof(life[0]));life[0].pending=1;
 for(i=0;i<32;i++)for(k=0;k<16;k++){
  bit=1u<<i;a=(k&1)?bit:0;b=(k&2)?bit:0;na=(k&4)?bit:0;nb=(k&8)?bit:0;
  life[0].resident[0][0]=a;life[0].resident[1][0]=b;
  life[0].wanted[0][0]=na;life[0].wanted[1][0]=nb;
  assert(temp_bank_changed(&life[0])==(
    rel_reference(red_demo.target,ROP_PATTERN,a,b,0)!=rel_reference(red_demo.target,ROP_PATTERN,na,nb,0)||
    rel_reference(red_demo.target,ROP_PATTERN,a,b,~0u)!=rel_reference(red_demo.target,ROP_PATTERN,na,nb,~0u)));
 }
 demo();synthetic(384);synthetic(420);synthetic(336);
 fresh(384);scene.ready=1;check_frame(0,1);before=m[1].mmio;
 assert(ls_blit(&l[1],&s[1],&sh,LS_INPUT+8,LS_OUTPUT+8,LS_PITCH,LS_PITCH,320,32,0x0c)==ROP_BAD_RANGE&&m[1].mmio==before);
 fresh(384);scene.ready=1;check_frame(0,1);m[1].stall_at=m[1].submitted_blits;
 assert(ls_render(&l[1],&s[1],&scene,&work[1],0,&r)==ROP_TIMEOUT&&s[1].faulted);
 assert(ls_close(&l[1],&s[1],backup[1])==DELTA_FAULT);
 fresh(384);scene.ready=1;point(0,-12,-12,200);point(1,12,-12,200);point(2,0,12,200);face(0,0,1,2,0xf800);
 check_frame(0,1);scene.t[0].color=0x07e0;
 m[1].skip=m[1].blits+2; /* clear, then first partial initialization */
 assert(!ls_render(&l[1],&s[1],&scene,&work[1],0,&r)&&t.partial_output==1);
 assert(ls_snapshot(&l[1],&s[1],out[1])==ROP_MISMATCH&&s[1].faulted);
 assert(ls_close(&l[1],&s[1],backup[1])==DELTA_FAULT);
 puts("Temporal exact reuse, partial tiles, removal, painter order, sky, equivalent banks, eviction, fault and restore PASS");return 0;
}
