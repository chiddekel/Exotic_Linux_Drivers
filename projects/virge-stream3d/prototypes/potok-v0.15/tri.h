#ifndef POTOK_TRI_H
#define POTOK_TRI_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* DB019-B: S3D untextured Gouraud, RGB555, no Z, bottom-to-top. */
#include "rop.h"
enum {
 T_DST=0xb4d8,T_CLIPX=0xb4dc,T_CLIPY=0xb4e0,T_STRIDE=0xb4e4,
 T_CMD=0xb500,T_DGBX=0xb53c,T_DARX=0xb540,T_DGBY=0xb544,T_DARY=0xb548,
 T_GB=0xb54c,T_AR=0xb550,T_DX12=0xb560,T_X12=0xb564,
 T_DX01=0xb568,T_X01=0xb56c,T_DX02=0xb570,T_X02=0xb574,
 T_Y=0xb578,T_COUNTS=0xb57c
};
#define TRI_NOP (31u<<27)
#define TRI_CMD ((1u<<31)|(3u<<24)|(7u<<20)|(1u<<2)|(1u<<1)|1u)
#define TRI_FIXED 1048576
struct tri_vertex { int x,y; };
struct tri_regs { RopWord dx12,x12,dx01,x01,dx02,x02,y,counts; };
struct tri_report { unsigned writes,triggers,mismatches,red,green; int restored; };
static int tri_before(struct tri_vertex a,struct tri_vertex b)
{ return a.y>b.y || (a.y==b.y && a.x<b.x); }
static RopWord tri_slope(struct tri_vertex a,struct tri_vertex b)
{ return a.y==b.y?0:(RopWord)((b.x-a.x)*TRI_FIXED/(a.y-b.y)); }
/* Bounded to scratch geometry, so all products fit signed 32-bit.
 * Tie-break on X gives deterministic encoding independent of input order. */
static int tri_build_view(const struct tri_vertex *v,struct tri_regs *r,unsigned width,unsigned height)
{
 struct tri_vertex p[3],tmp;
 int i,j,area;
 if(!width||width>320||!height||height>240)return -1;
 for(i=0;i<3;i++){
  if(v[i].x<0 || (unsigned)v[i].x>=width || v[i].y<0 || (unsigned)v[i].y>=height) return -1;
  p[i]=v[i];
 }
 for(i=0;i<3;i++)for(j=i+1;j<3;j++)if(!tri_before(p[i],p[j])){
  tmp=p[i];p[i]=p[j];p[j]=tmp;
 }
 area=(p[1].x-p[0].x)*(p[0].y-p[2].y)
      -(p[2].x-p[0].x)*(p[0].y-p[1].y);
 if(!area)return -1;
 r->dx12=tri_slope(p[1],p[2]);r->x12=p[1].x*TRI_FIXED;
 r->dx01=tri_slope(p[0],p[1]);r->x01=p[0].x*TRI_FIXED;
 r->dx02=tri_slope(p[0],p[2]);r->x02=p[0].x*TRI_FIXED;
 r->y=p[0].y;
 r->counts=(area>0?0x80000000u:0u)|((RopWord)(p[0].y-p[1].y)<<16)
          |(RopWord)(p[1].y-p[2].y);
 return 0;
}
static int tri_build(const struct tri_vertex *v,struct tri_regs *r)
{ return tri_build_view(v,r,64,32); }
static void tri_write(struct rop_io *io,struct tri_report *r,unsigned reg,RopWord val)
{ io->write_reg(io->ctx,reg,val);r->writes++; }
/* Canonical ordered register packet. Last word is a side-effect,
 * never a cacheable value. No pointer into a packed struct. */
#define TRI_PARAMS 13u
struct tri_packet { RopWord values[TRI_PARAMS],trigger; };
static const unsigned tri_offsets[TRI_PARAMS]={
 T_DGBX,T_DARX,T_DGBY,T_DARY,T_GB,T_AR,T_DX12,T_X12,
 T_DX01,T_X01,T_DX02,T_X02,T_Y
};
static int tri_pack_view(const struct tri_vertex *v,unsigned red,unsigned green,unsigned blue,
                    struct tri_packet *p,unsigned width,unsigned height)
{
 struct tri_regs t;
 if(tri_build_view(v,&t,width,height)||red>255||green>255||blue>255)return ROP_BAD_RANGE;
 p->values[0]=p->values[1]=p->values[2]=p->values[3]=0;
 p->values[4]=(green<<23)|(blue<<7);
 p->values[5]=(255u<<23)|(red<<7);
 p->values[6]=t.dx12;p->values[7]=t.x12;
 p->values[8]=t.dx01;p->values[9]=t.x01;
 p->values[10]=t.dx02;p->values[11]=t.x02;p->values[12]=t.y;
 p->trigger=t.counts;
 return 0;
}
static int tri_pack(const struct tri_vertex *v,unsigned red,unsigned green,unsigned blue,struct tri_packet *p)
{ return tri_pack_view(v,red,green,blue,p,64,32); }
static int tri_draw(struct rop_io *io,struct tri_report *r,const struct tri_vertex *v,
                    unsigned red,unsigned green,unsigned blue)
{
 struct tri_packet p;
 unsigned i;
 if(tri_pack(v,red,green,blue,&p))return ROP_BAD_RANGE;
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 for(i=0;i<TRI_PARAMS;i++)tri_write(io,r,tri_offsets[i],p.values[i]);
 tri_write(io,r,T_COUNTS,p.trigger);r->triggers++;
 return io->wait_idle(io->ctx)?ROP_TIMEOUT:0;
}
static int tri_experiment(struct rop_io *io,unsigned base,RopWord *backup,struct tri_report *r)
{
 static const struct tri_vertex a[3]={{8,26},{27,13},{8,4}};
 static const struct tri_vertex b[3]={{55,26},{36,13},{55,4}};
 unsigned i,x,y,k,p;
 RopWord value,expected;
 int result=0;
 *r=(struct tri_report){0};
 if(!rop_valid_base(base))return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u)return ROP_NOT_READY;
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 for(i=0;i<ROP_SCRATCH;i+=4)backup[i/4]=io->read_vram(io->ctx,base+i);
 for(i=0;i<ROP_SCRATCH;i+=4)
  io->write_vram(io->ctx,base+i,i>=ROP_PAGE&&i<2*ROP_PAGE?0:rop_seed(i));
 for(i=0;i<ROP_SCRATCH;i+=4){
  expected=i>=ROP_PAGE&&i<2*ROP_PAGE?0:rop_seed(i);
  if(io->read_vram(io->ctx,base+i)!=expected)r->mismatches++;
 }
 if(r->mismatches){result=ROP_MISMATCH;goto restore;}
 tri_write(io,r,T_CMD,TRI_NOP);
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 tri_write(io,r,T_DST,base+ROP_PAGE);
 tri_write(io,r,T_CLIPX,63u);
 /* X/Y clip: low half is right/bottom, high half left/top. */
 tri_write(io,r,T_CLIPY,31u);
 tri_write(io,r,T_STRIDE,128u<<16);
 tri_write(io,r,T_CMD,TRI_CMD);
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
 result=tri_draw(io,r,a,255,0,0);if(result)return result;
 result=tri_draw(io,r,b,0,255,0);if(result)return result;
 /* Guard checks plus interior probes, background outside both bounding
  * boxes, and color counts. Ignore rasterization edge convention. */
 for(i=0;i<ROP_SCRATCH;i+=4){
  value=io->read_vram(io->ctx,base+i);
  if(i<ROP_PAGE||i>=2*ROP_PAGE){
   if(value!=rop_seed(i))r->mismatches++;
   continue;
  }
  y=(i-ROP_PAGE)/128;x=((i-ROP_PAGE)%128)/2;
  for(k=0;k<2;k++,x++){
   p=(value>>(k*16))&0x7fffu;
   if(p==0x7c00)r->red++;else if(p==0x03e0)r->green++;
   else if(p)r->mismatches++;
   if((y<4||y>26||x<8||x>55||(x>27&&x<36))&&p)r->mismatches++;
   if(y>=12&&y<=16&&x>=11&&x<=16&&p!=0x7c00)r->mismatches++;
   if(y>=12&&y<=16&&x>=47&&x<=52&&p!=0x03e0)r->mismatches++;
   if((x<32&&p==0x03e0)||(x>=32&&p==0x7c00))r->mismatches++;
  }
 }
 if(r->red<100||r->red>300||r->green<100||r->green>300)r->mismatches++;
 if(r->mismatches)result=ROP_MISMATCH;
 tri_write(io,r,T_CMD,TRI_NOP);
 if(io->wait_idle(io->ctx))return ROP_TIMEOUT;
restore:
 for(i=0;i<ROP_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<ROP_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=backup[i/4])return ROP_RESTORE;
 r->restored=1;
 return result;
}
#endif
