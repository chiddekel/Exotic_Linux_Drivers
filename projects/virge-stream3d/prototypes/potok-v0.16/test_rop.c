/* Host model for command sequencing; not a ViRGE emulator. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include "rop.h"
#define BASE 0x100000u
struct model {
 RopWord v[ROP_SCRATCH/4],original[ROP_SCRATCH/4];
 unsigned regs[0x10000/4], writes, blits, waited, fail_wait;
 int skip_draw, bad_guard, disabled;
};
static struct model m;
static RopWord read_v(void *p,unsigned off){
 struct model *s=p;assert(off>=BASE && off<BASE+ROP_SCRATCH && !(off&3));return s->v[(off-BASE)/4];
}
static void write_v(void *p,unsigned off,RopWord v){
 struct model *s=p;assert(off>=BASE && off<BASE+ROP_SCRATCH && !(off&3));s->v[(off-BASE)/4]=v;
}
static RopWord read_r(void *p,unsigned reg){
 struct model *s=p;return s->regs[reg/4];
}
/* independent truth-table evaluation, one bit at a time */
static RopWord logic(unsigned code,RopWord pat,RopWord src,RopWord dst){
 unsigned b;RopWord r=0;
 for(b=0;b<32;b++){
  unsigned k=(((pat>>b)&1)<<2)|(((src>>b)&1)<<1)|((dst>>b)&1);
  r|=((code>>k)&1u)<<b;
 }
 return r;
}
static void write_r(void *p,unsigned reg,RopWord val){
 struct model *s=p;
 unsigned *r=s->regs;
 unsigned cmd,w,h,ss,ds,x,y;
 s->writes++;r[reg/4]=val;
 cmd=r[R_CMD/4];
 if(reg!=R_DXY || !(cmd&1))return;
 assert((cmd&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 assert(r[R_PAT0/4]==~0u && r[R_PAT1/4]==~0u);
 assert(r[R_SXY/4]==0 && val==0);
 w=(r[R_SIZE/4]>>16)+1;h=r[R_SIZE/4]&2047;
 assert(w==64 && h==32);
 ss=r[R_STRIDE/4]&4095;ds=r[R_STRIDE/4]>>16;
 assert(ss==128 && ds==128);
 s->blits++;
 if(s->skip_draw)return;
 for(y=0;y<h;y++)for(x=0;x<w*2;x+=4){
  unsigned a=r[R_SRC/4]+ss*y+x,b=r[R_DST/4]+ds*y+x;
  write_v(s,b,logic((cmd>>17)&255,r[R_FG/4],read_v(s,a),read_v(s,b)));
 }
 if(s->bad_guard)s->v[0]^=1;
}
static int wait_r(void *p){
 struct model *s=p;return ++s->waited==s->fail_wait ? -1:0;
}
static void reset(void){
 unsigned i;memset(&m,0,sizeof(m));
 m.regs[R_FUNC/4]=0x11;
 for(i=0;i<ROP_SCRATCH/4;i++)m.v[i]=m.original[i]=i^0xdeadbeefu;
}
int main(void){
 RopWord backup[ROP_SCRATCH/4];
 struct rop_report r;
 struct rop_io io={&m,read_r,write_r,read_v,write_v,wait_r};
 unsigned p,s,d;
 for(p=0;p<2;p++)for(s=0;s<2;s++)for(d=0;d<2;d++)
  assert((logic(0x6a,p,s,d)&1)==(d^(p&s)));
 reset();
 assert(rop_experiment(&io,BASE,backup,&r)==0);
 assert(r.restored && r.mismatches==0 && r.triggers==4 && m.blits==4);
 assert(r.reg_writes==16 && r.reg_writes==m.writes);
 assert(m.regs[R_CMD/4]==ROP_NOP);
 assert(!memcmp(m.v,m.original,sizeof(m.v)));
 reset();assert(rop_experiment(&io,ROP_CAP-ROP_PAGE,backup,&r)==ROP_BAD_RANGE && !m.writes);
 reset();m.regs[R_FUNC/4]=0;assert(rop_experiment(&io,BASE,backup,&r)==ROP_NOT_READY && !m.writes);
 reset();m.skip_draw=1;assert(rop_experiment(&io,BASE,backup,&r)==ROP_MISMATCH && r.restored && r.mismatches);
 assert(!memcmp(m.v,m.original,sizeof(m.v)));
 reset();m.bad_guard=1;assert(rop_experiment(&io,BASE,backup,&r)==ROP_MISMATCH && r.first_offset==0 && r.restored);
 reset();m.fail_wait=4;assert(rop_experiment(&io,BASE,backup,&r)==ROP_TIMEOUT && !r.restored && r.triggers==1);
 puts("PASS: ROP truth table, Autoexecute trace, guard, mismatch, bounds, timeout, backup/restore");
 return 0;
}
