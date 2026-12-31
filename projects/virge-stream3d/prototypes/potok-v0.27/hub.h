#ifndef POTOK_HUB_H
#define POTOK_HUB_H
#include "redundant_resident.h"
struct hub_path { unsigned char count,source,code; };
#include "hub_table.h"
/* Private experiment. Never expose a raw opcode or address to callers. */
static int hub_move(struct fifo_link *l,struct red_epoch *s,unsigned target)
{
 unsigned h=s->c_valid?s->bank/17:16;const struct hub_path *p;int e;
 if(!s->active||s->faulted||target>=16||h>16)return ROP_BAD_RANGE;
 p=&hub_paths[h][target];
 if(!p->count)return 0;
 if(p->count>2||p->source>2)return ROP_BAD_RANGE;
#ifdef __KERNEL__
 if(p->count!=1||(p->code!=0xcc&&p->code!=0x66&&p->code!=0x88&&p->code!=0xee))return ROP_BAD_RANGE;
#endif
 s->ready=0;
 if(p->count==2){
  e=re_blit(l,s,RED_OFF_B,RED_OFF_C,0xcc);if(e)return e;
 }
 e=re_blit(l,s,p->count==2?RED_OFF_A:(1u+p->source)*ROP_PAGE,RED_OFF_C,p->code);
 if(e)return e;
 s->report.prep_blits+=p->count;s->bank=target*17;s->c_valid=1;return 0;
}
static int hub_demo(struct fifo_link *l,struct red_epoch *s,unsigned base,RopWord *backup)
{
 static const unsigned trace[]={12,6,12,8,12,14,12};
 unsigned i;int e=re_open(l,s,base,backup);if(e)return e;
 for(i=0;i<sizeof trace/sizeof trace[0];i++){
  e=hub_move(l,s,trace[i]);if(e)return e;
  e=re_verify(l,s);if(e)return e;
 }
 return re_close(l,s);
}
#endif
