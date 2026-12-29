/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "delta.h"
#include "test_tri_model.h"
int main(void)
{
 static struct mock m;
 static RopWord backup[ROP_SCRATCH/4],orig[ROP_SCRATCH/4];
 struct rop_io io={&m,reg_read,reg_write,vread,vwrite,wait_idle};
 struct tri_report r;
 struct tri_regs t,u;
 struct tri_vertex a[3]={{8,26},{27,13},{8,4}},b[3]={{8,4},{8,26},{27,13}};
 struct tri_vertex flat[3]={{10,20},{20,20},{15,5}},line[3]={{1,1},{2,2},{3,3}};
 assert(!tri_build(a,&t));assert(t.counts==0x800d0009u);
 assert((int)t.dx01==19*TRI_FIXED/13&&t.dx02==0);
 assert(!tri_build(b,&u)&&!memcmp(&t,&u,sizeof(t)));
 assert(!tri_build(flat,&t)&&!(t.counts&0x07ff0000u));
 flat[1].y=5;assert(!tri_build(flat,&t)&&!(t.counts&2047));
 assert(tri_build(line,&t));a[0].x=-1;assert(tri_build(a,&t));
 reset(&m,0);memcpy(orig,m.vram,sizeof(orig));
 assert(tri_experiment(&io,BASE,backup,&r)==0);
 assert(r.restored&&r.triggers==2&&r.writes==35&&m.maxbatch<=16);
 assert(!memcmp(orig,m.vram,sizeof(orig)));
 printf("TRI model PASS: %u writes, %u triggers, %u red, %u green, max batch %u\n",r.writes,r.triggers,r.red,r.green,m.maxbatch);
 reset(&m,1);assert(tri_experiment(&io,BASE,backup,&r)==ROP_MISMATCH&&r.restored);
 reset(&m,2);assert(tri_experiment(&io,BASE,backup,&r)==ROP_MISMATCH&&r.restored);
 reset(&m,3);assert(tri_experiment(&io,BASE,backup,&r)==ROP_TIMEOUT&&!r.restored);
 reset(&m,0);assert(tri_experiment(&io,0,backup,&r)==ROP_BAD_RANGE&&!m.waits);
 puts("TRI fault checks PASS");
 {
  static RopWord ref[DELTA_REF_BYTES/4];
  struct delta_report d;
  struct delta_shadow sh;
  unsigned i;
  reset(&m,0);
  assert(!delta_experiment(&io,BASE,backup,ref,DELTA_GRADIENTS,&d));
  assert(d.verified&&d.restored&&d.full_triggers==5&&d.delta_triggers==5);
  assert(d.full_writes==77&&d.delta_writes==61&&d.skipped==16);
  assert(d.compared_dwords==DELTA_REF_BYTES/4&&m.maxbatch<=16);
  printf("DELTA gradients: %u -> %u writes\n",d.full_writes,d.delta_writes);
  reset(&m,0);
  assert(!delta_experiment(&io,BASE,backup,ref,DELTA_ALL,&d));
  assert(d.verified&&d.restored&&!memcmp(orig,m.vram,sizeof(orig)));
  assert(d.full_writes==77&&d.delta_writes==40&&d.skipped==37);
  assert(d.delta_batch[0]==14&&d.delta_batch[1]==8&&d.delta_batch[2]==1
      &&d.delta_batch[3]==2&&d.delta_batch[4]==8);
  assert(d.full_triggers==5&&d.delta_triggers==5&&m.triggers==10&&m.maxbatch<=16);
  printf("DELTA all: %u -> %u writes, batches",d.full_writes,d.delta_writes);
  for(i=0;i<DELTA_STEPS;i++)printf(" %u",d.delta_batch[i]);
  printf(", compared %u dwords\n",d.compared_dwords);
  reset(&m,4);
  assert(delta_experiment(&io,BASE,backup,ref,DELTA_ALL,&d)==ROP_MISMATCH);
  assert(!d.verified&&d.restored&&d.failed_step==1&&d.mismatches);
  reset(&m,5);
  assert(delta_experiment(&io,BASE,backup,ref,DELTA_ALL,&d)==ROP_MISMATCH);
  assert(d.restored&&d.failed_step==2&&!d.verified);
  reset(&m,1);
  assert(delta_experiment(&io,BASE,backup,ref,DELTA_ALL,&d)==ROP_MISMATCH&&d.restored);
  reset(&m,2);
  assert(delta_experiment(&io,BASE,backup,ref,DELTA_ALL,&d)==ROP_MISMATCH&&d.restored);
  reset(&m,3);
  assert(delta_experiment(&io,BASE,backup,ref,DELTA_ALL,&d)==ROP_TIMEOUT&&!d.restored);
  reset(&m,0);
  assert(delta_experiment(&io,BASE,backup,ref,0,&d)==ROP_BAD_RANGE&&!m.waits);
  assert(delta_experiment(&io,0,backup,ref,DELTA_ALL,&d)==ROP_BAD_RANGE&&!m.waits);
  /* Force a timeout after submitting, then reject future work. */
  reset(&m,3);r=(struct tri_report){0};assert(!delta_setup(&io,BASE,&r));
  delta_begin(&sh,DELTA_ALL);
  assert(delta_submit(&io,&r,&sh,b,256,0,0)==ROP_BAD_RANGE&&!sh.valid);
  assert(delta_submit(&io,&r,&sh,b,255,0,0)==ROP_TIMEOUT);
  assert(sh.faulted&&!sh.valid);
  i=r.writes;
  assert(delta_submit(&io,&r,&sh,b,255,0,0)==DELTA_FAULT&&r.writes==i);
  puts("DELTA failure and invalidation checks PASS");
 }
 {
  static struct mock full,optimized;
  struct rop_io fio={&full,reg_read,reg_write,vread,vwrite,wait_idle};
  struct rop_io dio={&optimized,reg_read,reg_write,vread,vwrite,wait_idle};
  struct delta_shadow sh;
  struct tri_report f={0},d={0};
  struct tri_vertex v[3];
  struct tri_regs temp;
  unsigned i,j,random=12345,red=0,green=0,blue=0,done=0,snapshot;
  reset(&full,0);reset(&optimized,0);
  assert(!delta_setup(&fio,BASE,&f)&&!delta_setup(&dio,BASE,&d));
  delta_begin(&sh,DELTA_ALL);
  for(i=0;i<1000;i++){
   if(i%4!=3){
    for(j=0;j<3;j++){
     random=1664525u*random+1013904223u;v[j].x=(random>>16)%64;
     random=1664525u*random+1013904223u;v[j].y=(random>>16)%32;
    }
    random=1664525u*random+1013904223u;
    red=(random>>24)&255;green=(random>>16)&255;blue=(random>>8)&255;
   }
   if(tri_build(v,&temp))continue;
   memset(full.vram+ROP_PAGE/4,0,ROP_PAGE);
   memset(optimized.vram+ROP_PAGE/4,0,ROP_PAGE);
   assert(!tri_draw(&fio,&f,v,red,green,blue));
   snapshot=d.writes;
   assert(!delta_submit(&dio,&d,&sh,v,red,green,blue));
   if(i%4==3)assert(d.writes-snapshot==1);
   assert(!memcmp(full.vram,optimized.vram,sizeof(full.vram)));
   done++;
  }
  assert(done>900&&f.triggers==done&&d.triggers==done&&d.writes<f.writes);
  printf("DELTA varied geometry: %u matching draws (%u -> %u writes)\n",done,f.writes,d.writes);
  delta_begin(&sh,DELTA_ALL);
  snapshot=d.writes;
  assert(!delta_submit(&dio,&d,&sh,v,red,green,blue)&&d.writes-snapshot==14);
  assert(sizeof(sh)==64);

 }
 return 0;
}
