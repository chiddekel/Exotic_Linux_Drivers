#include <stdio.h>
#include "hub.h"
#include "test_red_model.h"
static struct red_epoch s;
static void fresh(void){
 reset();m.allow_gaps=1;memcpy(orig,m.vram,sizeof orig);memset(&s,0,sizeof s);
}
/* Scalar oracle includes both possible old bits for an unknown bank. */
static int possible(unsigned h,unsigned t){
 unsigned code,k,i;
 for(k=0;k<3;k++)for(code=0;code<256;code++){
  for(i=0;i<32;i++){
   unsigned ab=i>>1&3,v=h==16?i>>4:(h>>ab)&1;
   unsigned src=k==0?ab>>1:k==1?ab&1:i&1;
   if(((code>>(((i>>3&1)<<2)+2*src+v))&1)!=((t>>ab)&1))break;
  }
  if(i==32)return 1;
 }
 return 0;
}
int main(void){
 unsigned h,t,n,before,reads,uploads,counts[3]={0};
 for(h=0;h<=16;h++)for(t=0;t<16;t++){
  fresh();assert(!re_open(&link,&s,RB,backup));
  if(h!=16)assert(!hub_move(&link,&s,h));
  before=m.blits;reads=m.reads;uploads=m.uploads;
  assert(!hub_move(&link,&s,t));
  n=h==t?0:possible(h,t)?1:2;
  assert(m.blits-before==n&&m.reads==reads&&m.uploads==uploads);
  if(h<16)counts[n]++;
  assert(!re_close(&link,&s)&&!memcmp(orig,m.vram,sizeof orig));
 }
 printf("Hub keep=%u one=%u two=%u + 16 cold PASS\n",counts[0],counts[1],counts[2]);
 fresh();assert(!hub_demo(&link,&s,RB,backup)&&!memcmp(orig,m.vram,sizeof orig));
 printf("A demo blits=%u MMIO=%u polls=%u\n",m.blits,m.writes,s.report.rel.fifo.polls);
 fresh();assert(!re_open(&link,&s,RB,backup));
 assert(!hub_move(&link,&s,6)&&!re_verify(&link,&s));
 assert(!hub_move(&link,&s,8)&&!re_verify(&link,&s));
 assert(!hub_move(&link,&s,14)&&!re_verify(&link,&s));
 assert(!re_close(&link,&s));printf("Direct blits=%u MMIO=%u\n",m.blits,m.writes);
 fresh();assert(!re_open(&link,&s,RB,backup));
 assert(hub_move(&link,&s,16)==ROP_BAD_RANGE);
 assert(!hub_move(&link,&s,12));m.skip=m.blits+1;
 assert(!hub_move(&link,&s,6)&&re_verify(&link,&s)==ROP_MISMATCH&&s.faulted);
 fresh();assert(!re_open(&link,&s,RB,backup)&&!hub_move(&link,&s,12));
 m.fault=1;assert(hub_move(&link,&s,8)==ROP_TIMEOUT&&s.faulted&&!s.c_valid);
 return 0;
}
