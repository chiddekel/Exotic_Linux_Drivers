#ifndef POTOK_EVOLVE_H
#define POTOK_EVOLVE_H
#include "redundant_resident.h"
static const struct red_plan slot_xor={RED_ISA,15,0x9696,1,{{0x66,RED_C}}};
static const struct red_plan *const ev_plans[]={&slot_xor,&slot_and,&slot_or};
static const unsigned ev_codes[]={0x66,0x88,0xee};
static int ev_demo(struct fifo_link *l,struct red_epoch *s,unsigned base,RopWord *backup,int evolve)
{
 static const unsigned char trace[]={0,1,2,0,2,1,0,0};
 unsigned i,k;int e=re_open(l,s,base,backup);if(e)return e;
 for(i=0;i<sizeof trace;i++){
  k=trace[i];e=re_slot(ev_codes[k],evolve,l,s,ev_plans[k]);if(e)return e;
  e=re_snapshot(l,s,0);if(e)return e;
 }
 return re_close(l,s);
}
#endif
