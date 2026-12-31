#include <stdio.h>
#include "evolve.h"
#include "test_red_model.h"
static struct red_epoch s;
static RopWord changed[RED_WORDS];
static unsigned value(unsigned i,unsigned a,unsigned b)
{ return i==0?a^b:i==1?a&b:a|b; }
static unsigned minimum(unsigned from,unsigned to)
{
 unsigned code,src,i;
 if(from==to)return 0;
 for(code=0;code<256;code++)for(src=0;src<3;src++){
  for(i=0;i<16;i++){
   unsigned a=i>>2&1,b=i>>1&1,x=src==0?a:src==1?b:i&1;
   if(((code>>((i>>3)*4+x*2+value(from,a,b)))&1)!=value(to,a,b))break;
  }
  if(i==16)return 1;
 }
 return 2; /* copy A then combine B */
}
static void fresh(void)
{ reset();m.allow_gaps=1;memcpy(orig,m.vram,sizeof orig);memset(&s,0,sizeof s); }
int main(void)
{
 unsigned i,j,before,reads,uploads;
 for(i=0;i<3;i++){
  for(j=0;j<3;j++){
   fresh();assert(!re_open(&link,&s,RB,backup));
   assert(!re_slot(ev_codes[i],1,&link,&s,ev_plans[i]));
   before=m.blits;reads=m.reads;uploads=m.uploads;
   assert(!re_slot(ev_codes[j],1,&link,&s,ev_plans[j]));
   assert(m.blits-before==minimum(i,j)+2*(i!=j)&&reads==m.reads&&uploads==m.uploads);
   assert(!re_snapshot(&link,&s,0)&&!re_close(&link,&s)&&!memcmp(orig,m.vram,sizeof orig));
   printf("%u ",minimum(i,j));
  }
  puts("");
 }
 for(i=0;i<2;i++){
  fresh();assert(!ev_demo(&link,&s,RB,backup,i)&&!memcmp(orig,m.vram,sizeof orig));
  printf("evolve=%u blits=%u MMIO=%u polls=%u reads=%u writes=%u builds=%u\n",i,m.blits,m.writes,s.report.rel.fifo.polls,m.reads*4,m.uploads*4,s.c_builds);
 }
 fresh();assert(!re_open(&link,&s,RB,backup)&&!re_run(&link,&s,&slot_xor));
 memcpy(changed,s.a,sizeof changed);changed[0]^=1;
 assert(!re_update(&link,&s,changed,0,0)&&!s.c_valid);
 before=m.blits;assert(!re_slot(0x88,1,&link,&s,&slot_and)&&m.blits==before+4);
 assert(!re_close(&link,&s));
 fresh();assert(!re_open(&link,&s,RB,backup)&&!re_run(&link,&s,&slot_xor));
 m.skip=m.blits+1;assert(!re_slot(0xee,1,&link,&s,&slot_or));
 assert(re_snapshot(&link,&s,0)==ROP_MISMATCH&&s.faulted);
 fresh();assert(!re_open(&link,&s,RB,backup)&&!re_run(&link,&s,&slot_xor));
 m.fault=1;assert(re_slot(0x88,1,&link,&s,&slot_and)==ROP_TIMEOUT&&s.faulted);
 return 0;
}
