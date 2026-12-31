#include <stdio.h>
#include "isa_plan.h"
#include "test_red_model.h"
static RopWord out[2][1024];
int main(void)
{
 FILE *f=fopen("balanced.bin","rb");
 const struct red_plan *plans[]={&slot_and,&slot_or};
 unsigned i,j;unsigned char bytes[5];struct red_plan p;struct red_report r;
 assert(f);
 for(i=0;i<2;i++){
  unsigned build=i?0xee:0x88;
  assert(!fseek(f,5L*plans[i]->target,SEEK_SET)&&fread(bytes,1,5,f)==5);
  assert(!isa_decode(plans[i]->target,bytes,&p));
  for(j=0;j<2;j++){
   reset();memcpy(orig,m.vram,sizeof orig);
   assert(!slot_experiment(j?build:0x66,&link,RB,j?plans[i]:&p,backup,NULL,out[j],&r));
   assert(r.rel.verified&&r.rel.restored&&!memcmp(orig,m.vram,sizeof orig));
   printf("target=%04x build=%02x prep=%u plan=%u writes=%u polls=%u read=%u upload=%u\n",
    p.target,j?build:0x66,r.prep_blits,r.plan_blits,m.writes,r.rel.fifo.polls,r.cpu_read_bytes,r.cpu_write_bytes);
  }
  assert(!memcmp(out[0],out[1],sizeof out[0]));
  reset();assert(slot_experiment(build,&link,RB,plans[1-i],backup,NULL,NULL,&r)==ROP_BAD_RANGE&&!m.writes&&!m.uploads);
  m.fault=1;assert(slot_experiment(build,&link,RB,plans[i],backup,NULL,NULL,&r)==ROP_TIMEOUT&&!r.rel.restored);
 }
 fclose(f);f=fopen("slots.bin","rb");assert(f);
 for(i=0;i<65536;i++){
  unsigned char rec[12];assert(fread(rec,1,12,f)==12);if(!rec[0])continue;
  p.profile=RED_ISA;p.mask=15;p.target=i;p.count=rec[2];assert(p.count<=9);
  for(j=0;j<p.count;j++){p.step[j].code=rec[1];p.step[j].source=rec[3+j];}
  assert(!slot_verify(&p,rec[0]));
 }
 fclose(f);return 0;
}
