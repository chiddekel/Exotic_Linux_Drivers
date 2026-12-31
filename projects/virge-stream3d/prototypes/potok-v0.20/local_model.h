#ifndef POTOK_LOCAL_MODEL_H
#define POTOK_LOCAL_MODEL_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <string.h>
#include "local_scene.h"
#define LOCAL_BASE 0x100000u
struct lm_entry { unsigned reg; RopWord val; };
struct local_model {
 RopWord vram[ATLAS_MAX_BYTES/4],regs[0x10000/4];
 struct atlas_plan atlas;
 unsigned direct,reads,writes,mmio,blits,draws,batch,skip,timeout,guard_fault;
 struct lm_entry q[FIFO_DEPTH];
 unsigned qhead,qcount,peak,drain,submitted_blits,stall_at,bad_at,bad_status;
 unsigned status_reads,drop_vwrite;
};
static RopWord *lm_ptr(struct local_model *m,unsigned addr)
{ assert(addr>=LOCAL_BASE&&addr<LOCAL_BASE+(m->direct>=3?m->atlas.bytes:m->direct?LS_DIRECT_SIZE:LS_SIZE)&&!(addr&3));return &m->vram[(addr-LOCAL_BASE)/4]; }
static void lm_execute(struct local_model *m,unsigned reg,RopWord val);
static RopWord lm_read(void *ctx,unsigned reg)
{
 struct local_model *m=ctx;
 if(reg==R_FUNC)return 0x11;
 if(reg==R_STATUS){
  unsigned n,quantum=m->drain?m->drain:4;
  m->status_reads++;m->batch=0;
  if(m->direct<2&&!m->drain)return m->timeout&&m->blits>=m->timeout?0:0x3000u;
  if(m->bad_at&&m->submitted_blits>=m->bad_at)return m->bad_status;
  if((m->stall_at&&m->submitted_blits>=m->stall_at)||(m->timeout&&m->blits>=m->timeout))return 0;
  for(n=0;n<quantum&&m->qcount;n++){
   struct lm_entry e=m->q[m->qhead];
   m->qhead=(m->qhead+1)%FIFO_DEPTH;m->qcount--;
   lm_execute(m,e.reg,e.val);
  }
  return ((FIFO_DEPTH-m->qcount)<<8)|(m->qcount?0:0x2000u);
 }
 return m->regs[reg/4];
}
static RopWord lm_vread(void *ctx,unsigned addr)
{ struct local_model *m=ctx;assert(!m->qcount);m->reads++;return *lm_ptr(m,addr); }
static void lm_vwrite(void *ctx,unsigned addr,RopWord w)
{ struct local_model *m=ctx;assert(!m->qcount);m->writes++;if(addr!=m->drop_vwrite)*lm_ptr(m,addr)=w; }
static void lm_triangle(struct local_model *m,RopWord val)
{
 int major,minor,dm,ds,y,n1,n2,n,x,left,right;
 unsigned addr,shift;RopWord c,*p;
 assert(m->regs[T_CMD/4]==TRI_CMD&&m->regs[T_CLIPX/4]==WIDTH-1&&m->regs[T_CLIPY/4]==HEIGHT-1);
 assert(m->regs[T_DST/4]==LOCAL_BASE+LS_INPUT&&m->regs[T_STRIDE/4]==(LS_PITCH<<16));
 assert(m->regs[R_CMD/4]==ROP_NOP);m->draws++;
 major=(int)m->regs[T_X02/4];minor=(int)m->regs[T_X01/4];
 dm=(int)m->regs[T_DX02/4];ds=(int)m->regs[T_DX01/4];
 y=m->regs[T_Y/4];n1=(val>>16)&2047;n2=val&2047;
 c=((m->regs[T_AR/4]>>10)&31)<<10;c|=((m->regs[T_GB/4]>>26)&31)<<5;c|=(m->regs[T_GB/4]>>10)&31;
 for(n=0;n<n1+n2;n++,y--){
  if(n==n1){minor=(int)m->regs[T_X12/4];ds=(int)m->regs[T_DX12/4];}
  left=(val>>31?major:minor)/TRI_FIXED;right=(val>>31?minor:major)/TRI_FIXED;
  for(x=left;x<right;x++)if(x>=0&&x<WIDTH&&y>=0&&y<HEIGHT){
   addr=LOCAL_BASE+LS_INPUT+y*LS_PITCH+x*2;
   shift=(addr&2)*8;p=lm_ptr(m,addr&~3u);
   *p=(*p&~(0xffffu<<shift))|(c<<shift);
  }
  major+=dm;minor+=ds;
 }
}
static void lm_bitblt(struct local_model *m,RopWord val)
{
 unsigned src,dst,sp,dp,w,h,x,y,bit,k,c;RopWord a,d,out,pat,*p;struct local_scene layout={0};
 layout.direct=m->direct;layout.atlas=m->atlas;
 assert(!val&&!m->regs[R_SXY/4]&&m->regs[R_PAT0/4]==~0u&&m->regs[R_PAT1/4]==~0u);
 assert((m->regs[R_CMD/4]&~(255u<<17))==(ROP_CMD&~(255u<<17)));
 src=m->regs[R_SRC/4];dst=m->regs[R_DST/4];
 sp=m->regs[R_STRIDE/4]&4095u;dp=m->regs[R_STRIDE/4]>>16;
 w=(m->regs[R_SIZE/4]>>16)+1;h=m->regs[R_SIZE/4]&65535u;
 assert(!(w&1)&&h&&w<=WIDTH&&h<=HEIGHT&&sp>=w*2&&dp>=w*2);
 assert(src>=LOCAL_BASE&&dst>=LOCAL_BASE&&!(src&7)&&!(dst&7));
 assert(ls_span_mode(&layout,src-LOCAL_BASE,src-LOCAL_BASE+(h-1)*sp+w*2,0));
 assert(ls_span_mode(&layout,dst-LOCAL_BASE,dst-LOCAL_BASE+(h-1)*dp+w*2,1));
 if(m->direct){assert(src-LOCAL_BASE+(h-1)*sp+w*2<=ls_end_bank(&layout));assert(dst-LOCAL_BASE+(h-1)*dp+w*2<=ls_end_bank(&layout));}
 m->blits++;if(m->skip==m->blits)return;
 c=(m->regs[R_CMD/4]>>17)&255;pat=m->regs[R_FG/4];
 if(c==0x0c)assert(m->direct&&src==LOCAL_BASE+LS_INPUT&&dst==LOCAL_BASE+LS_OUTPUT&&sp==LS_PITCH&&dp==LS_PITCH&&w==WIDTH&&h==HEIGHT);
 for(y=0;y<h;y++)for(x=0;x<w*2;x+=4){
  a=*lm_ptr(m,src+y*sp+x);p=lm_ptr(m,dst+y*dp+x);d=*p;out=0;
  for(bit=0;bit<32;bit++){
   k=(((pat>>bit)&1)<<2)|(((a>>bit)&1)<<1)|((d>>bit)&1);out|=((c>>k)&1u)<<bit;
  }
  *p=out;
 }
 if(m->guard_fault==m->blits)m->vram[0]^=1;
}
static void lm_execute(struct local_model *m,unsigned reg,RopWord val)
{
 m->regs[reg/4]=val;
 if(reg==T_COUNTS)lm_triangle(m,val);
 if(reg==R_DXY)lm_bitblt(m,val);
}
static void lm_write(void *ctx,unsigned reg,RopWord val)
{
 struct local_model *m=ctx;unsigned tail;
 m->mmio++;
 if(reg==R_DXY)m->submitted_blits++;
 if(m->direct<2&&!m->drain){assert(++m->batch<=16);lm_execute(m,reg,val);return;}
 assert(m->qcount<FIFO_DEPTH);
 tail=(m->qhead+m->qcount)%FIFO_DEPTH;
 m->q[tail]=(struct lm_entry){reg,val};
 m->qcount++;
 if(m->qcount>m->peak)m->peak=m->qcount;
}
static int lm_idle(void *ctx){(void)ctx;return 0;}
#endif
