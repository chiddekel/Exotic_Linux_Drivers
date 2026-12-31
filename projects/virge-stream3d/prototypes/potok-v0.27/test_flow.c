/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "scene_flow.h"
static Scene slots[2],ref,next,before;
static struct scene_flow flow;
static Frame f;
static unsigned frames,copies,scans,unchanged,rejected;
static unsigned seed=0x1afed234;
static unsigned rnd(void){seed=1664525u*seed+1013904223u;return seed>>8;}
static void begin(void){f.h=(Header){MAGIC,(Word)(ref.seq+1),0,0};}
static void add(Word op,Word id,Coord a,Coord b,Coord c,Word color)
{f.r[f.h.n++]=(Record){op,id,a,b,c,color};}
static void eq(const Scene *a,const Scene *b)
{
 assert(!memcmp(a->p,b->p,sizeof a->p)&&!memcmp(a->t,b->t,sizeof a->t)&&!memcmp(&a->cam,&b->cam,sizeof a->cam));
 assert(a->ready==b->ready&&a->seq==b->seq);
}
/* Every acceptance, render certificate and committed byte of meaningful
 * state must agree with the old transactional decoder. Abort is tested
 * without actually committing either decoder's candidate. */
static struct scene_ticket check(unsigned bytes,unsigned abort)
{
 struct scene_ticket t={0,77,77,77,77};unsigned change=77;
 Scene *old=flow.live;int a,b;
 before=*old;
 a=scene_prepare_delta(&ref,&next,&f,bytes,&change);
 b=scene_flow_prepare(&flow,&f,bytes,&t);
 assert(a==b&&flow.live==old);eq(flow.live,&before);
 if(a){assert(!t.view&&t.changed==77&&t.copied==77&&t.scanned==77&&t.seq==77);rejected++;return t;}
 assert(t.changed==change&&t.seq==f.h.seq);
 if(t.view==old)assert(!t.copied&&!t.scanned&&!t.changed);
 if(t.copied)assert(t.view!=old);
 if(abort)return t;
 scene_flow_commit(&flow,&t);ref=next;eq(flow.live,&ref);
 frames++;copies+=t.copied;scans+=t.scanned;unchanged+=t.view==old;
 return t;
}
static void scenarios(void)
{
 struct scene_ticket t;unsigned i;
 begin();add(RESET,0,0,0,0,0);
 add(POINT,0,1,2,200,0);add(POINT,1,2,3,200,0);add(POINT,2,3,4,200,0);add(FACE,0,0,1,2,0xffff);
 add(CAMERA,0,0,0,0,0);t=check(SIZE(&f),0);assert(t.changed&&!t.copied&&!t.scanned);
 begin();add(CAMERA,0,0,0,0,0);add(POINT,1,2,3,200,0);add(FACE,0,0,1,2,0xffff);
 add(ERASE,511,0,0,0,0);add(MASK,0,0,0,0,0xffff);
 t=check(SIZE(&f),0);assert(!t.changed&&!t.copied&&!t.scanned);
 begin();add(POINT,1,2,3,200,123);t=check(SIZE(&f),0);assert(!t.changed&&t.copied&&!t.scanned);
 begin();add(FACE,1,9,10,11,0x4444);add(POINT,9,0,0,200,0);add(POINT,10,1,0,200,0);add(POINT,11,0,1,200,0);
 t=check(SIZE(&f),0);assert(t.changed&&t.copied&&t.scanned);
 begin();add(FACE,2,240,241,242,0);add(ERASE,2,0,0,0,0);t=check(SIZE(&f),0);assert(t.scanned);
 begin();add(FACE,2,240,241,242,0);assert(!check(SIZE(&f),0).view);
 begin();add(POINT,1,31,32,200,0);add(POINT,256,1,2,3,4);assert(!check(SIZE(&f),0).view);
 begin();add(POINT,1,31,32,200,0);t=check(SIZE(&f),1);assert(t.copied);
 t=check(SIZE(&f),0);assert(t.copied);
 begin();add(CAMERA,0,0,0,0,0);assert(!check(SIZE(&f)-1,0).view);
 f.h.seq++;assert(!check(SIZE(&f),0).view);
 begin();add(CAMERA,0,0,0,0,0);add(RESET,0,0,0,0,0);assert(!check(SIZE(&f),0).view);
 begin();add(FACE,3,-1,0,1,0);assert(!check(SIZE(&f),0).view);
 begin();add(RESET,0,0,0,0,0);f.h.seq=65535;check(SIZE(&f),0);
 begin();add(CAMERA,0,0,0,0,0);check(SIZE(&f),0);assert(ref.seq==0);
 /* Maximum record count and upper legal IDs. */
 begin();add(RESET,0,0,0,0,0);for(i=0;i<256;i++)add(POINT,i,i,0,200,0);
 for(i=0;i<512;i++)add(FACE,i,255,1,0,(Word)i);
 while(f.h.n<1024)add(CAMERA,0,0,0,0,0);
 t=check(SIZE(&f),0);assert(t.changed&&!t.scanned);
 begin();for(i=0;i<1024;i++)add(FACE,i%512,255,1,0,(Word)(i%512));
 t=check(SIZE(&f),0);assert(!t.changed&&!t.copied&&!t.scanned);
}
static void randomized(void)
{
 unsigned i,j,n,k,id;
 for(i=0;i<20000;i++){
  begin();if(!(rnd()%53))add(RESET,0,0,0,0,0);
  n=1+rnd()%8;
  for(j=0;j<n;j++){
   k=rnd()%9;id=rnd()%32;
   switch(k){
    case 0:add(POINT,id,rnd()%25,rnd()%25,200,0);break;
    case 1:add(FACE,id,rnd()%32,rnd()%32,rnd()%32,rnd());break;
    case 2:add(ERASE,id,0,0,0,0);break;
    case 3:add(MASK,id,rnd(),0,0,rnd());break;
    case 4:add(CAMERA,0,rnd()%4,rnd()%4,0,0);break;
    case 5:if(ref.p[id].op)f.r[f.h.n++]=ref.p[id];else add(ERASE,id,0,0,0,0);break;
    case 6:if(ref.t[id].op)f.r[f.h.n++]=ref.t[id];else add(ERASE,id,0,0,0,0);break;
    case 7:add(CAMERA,0,0,0,0,0);break;
    default:add(ERASE,(rnd()%16)?id:512,0,0,0,0);break;
   }
  }
  check(SIZE(&f),!(rnd()%29));
 }
}
int main(void)
{
 scene_flow_init(&flow,&slots[0],&slots[1]);scenarios();randomized();
 printf("Flow %u committed, %u rejected; %u copies, %u fallback scans, %u live-slot commits; Scene=%u B\n",frames,rejected,copies,scans,unchanged,(unsigned)sizeof(Scene));
 puts("Differential decoder, maximum packet, wrap, forward references, retry and rollback PASS");return 0;
}
