#include <stdio.h>
#include "isa_plan.h"
#include "isa_demo.h"
#include "test_red_model.h"
int main(void)
{
 struct red_plan p;struct red_report r;unsigned i,j,seen=0;
 unsigned char b[5],bad[5]={1,1,0,0,0};
 FILE *f=fopen("balanced.bin","rb");assert(f);
 for(i=0;i<65536;i++){
  assert(fread(b,1,5,f)==5&&!isa_decode(i,b,&p));
  if(i==ISA_TARGET)assert(!memcmp(b,isa_bytes,5));
  if(seen&(1u<<p.count))continue;
  seen|=1u<<p.count;reset();memcpy(orig,m.vram,sizeof orig);
  assert(!red_experiment(&link,RB,&p,backup,NULL,NULL,&r));
  assert(r.rel.verified&&r.rel.restored&&m.blits==p.count+3&&!memcmp(orig,m.vram,sizeof orig));
 }
 assert(seen==1023&&fgetc(f)==EOF);fclose(f);
 assert(isa_decode(0,bad,&p));memset(bad,0x11,5);assert(isa_decode(0,bad,&p));
 for(j=13;j<=15;j++){memset(bad,0,5);bad[0]=j;assert(isa_decode(0,bad,&p));}
 assert(isa_decode(ISA_TARGET^1,isa_bytes,&p));
 assert(!isa_decode(ISA_TARGET,isa_bytes,&p));reset();
 assert(!red_experiment(&link,RB,&p,backup,NULL,NULL,&r));
 printf("ISA target=%04x prep=%u plan=%u MMIO=%u read=%u write=%u\n",p.target,r.prep_blits,r.plan_blits,m.writes,r.cpu_read_bytes,r.cpu_write_bytes);
 reset();p.step[0].code=0xcc;
 assert(red_experiment(&link,RB,&p,backup,NULL,NULL,&r)==ROP_BAD_RANGE&&!m.writes&&!m.uploads);
 assert(!isa_decode(ISA_TARGET,isa_bytes,&p));m.fault=1;
 assert(red_experiment(&link,RB,&p,backup,NULL,NULL,&r)==ROP_TIMEOUT&&!r.rel.restored);
 puts("ISA 65536 plans, depths 0..9, invalid tokens, whitelist and timeout PASS");return 0;
}
