#ifndef POTOK_TEST_TRI_MODEL_H
#define POTOK_TEST_TRI_MODEL_H
#define BASE 0x180000u
struct mock {
 RopWord regs[0x10000/4],vram[ROP_SCRATCH/4];
 unsigned triggers,waits,batch,maxbatch,mode;
};
static RopWord reg_read(void *c,unsigned r)
{ struct mock *m=c;return r==R_FUNC?0x11:m->regs[r/4]; }
static RopWord vread(void *c,unsigned a)
{ struct mock *m=c;assert(a>=BASE&&a<BASE+ROP_SCRATCH&&!(a&3));return m->vram[(a-BASE)/4]; }
static void vwrite(void *c,unsigned a,RopWord v)
{ struct mock *m=c;assert(a>=BASE&&a<BASE+ROP_SCRATCH&&!(a&3));m->vram[(a-BASE)/4]=v; }
static void pixel(struct mock *m,int x,int y,RopWord c)
{
 unsigned a,shift;RopWord w;
 if(x<0||x>63||y<0||y>31)return;
 a=m->regs[T_DST/4]+y*(m->regs[T_STRIDE/4]>>16)+x*2;
 shift=(a&2)*8;a&=~3u;
 w=vread(m,a);vwrite(m,a,(w&~(0xffffu<<shift))|(c<<shift));
}
static void reg_write(void *c,unsigned r,RopWord v)
{
 struct mock *m=c;
 int major,minor,dm,ds,y,n1,n2,n,x,l,h;
 RopWord col;
 m->regs[r/4]=v;
 if(++m->batch>m->maxbatch)m->maxbatch=m->batch;
 if(r!=T_COUNTS)return;
 assert(m->regs[T_CMD/4]==TRI_CMD);
 assert(m->regs[T_CLIPX/4]==63&&m->regs[T_CLIPY/4]==31);
 assert(m->regs[T_DGBX/4]==0&&m->regs[T_DARY/4]==0);
 m->triggers++;
 if(m->mode==1||(m->mode==5&&m->triggers==8))return;
 major=(int)m->regs[T_X02/4];minor=(int)m->regs[T_X01/4];
 dm=(int)m->regs[T_DX02/4];ds=(int)m->regs[T_DX01/4];
 y=m->regs[T_Y/4];n1=(v>>16)&2047;n2=v&2047;
 col=((m->regs[T_AR/4]>>10)&31)<<10;
 col|=((m->regs[T_GB/4]>>26)&31)<<5;
 col|=(m->regs[T_GB/4]>>10)&31;
 for(n=0;n<n1+n2;n++,y--){
  if(n==n1){minor=(int)m->regs[T_X12/4];ds=(int)m->regs[T_DX12/4];}
  l=(v>>31?major:minor)/TRI_FIXED;h=(v>>31?minor:major)/TRI_FIXED;
  for(x=l;x<h;x++)pixel(m,x,y,col);
  major+=dm;minor+=ds;
 }
 if(m->mode==2&&m->triggers==1)m->vram[0]^=1;
 /* Deliberately model a destructive latch: on the next draw a full
  * packet repairs it, but a delta that skips it must fail the A/B. */
 if(m->mode==4)m->regs[T_DX02/4]=TRI_FIXED;

}
static int wait_idle(void *c)
{
 struct mock *m=c;m->batch=0;m->waits++;
 return m->mode==3&&m->triggers?-1:0;
}
static void reset(struct mock *m,unsigned mode)
{
 unsigned i;memset(m,0,sizeof(*m));m->mode=mode;
 for(i=0;i<ROP_SCRATCH/4;i++)m->vram[i]=i*17+9;
}
#endif
