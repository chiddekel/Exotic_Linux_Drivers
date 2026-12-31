#ifndef POTOK_RED_EPOCH_DEMO_H
#define POTOK_RED_EPOCH_DEMO_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "redundant_resident.h"
#include "redundant_plans.h"
/* Same diagnostic on host model and target. Work is one separate page
 * in ordinary RAM; session and backup are separately allocated. */
static int re_demo(struct fifo_link *l,struct red_epoch *s,unsigned base,RopWord *backup,RopWord *work)
{
 struct red_plan identity={REL_LIBRARY,15,REL_D,0,{{0,0}}};
 unsigned i;int e;
 e=re_open(l,s,base,backup);if(e)return e;
 e=re_run(l,s,&red_demo);if(e)return e;
 e=re_snapshot(l,s,0);if(e)return e;
 e=re_run(l,s,&red_demo);if(e)return e;
 for(i=0;i<RED_WORDS;i++)work[i]=s->d[i]^(i<16?0x5a5aa5a5u:0);
 e=re_update(l,s,0,0,work);if(e)return e;
 e=re_run(l,s,&red_demo);if(e)return e;
 e=re_snapshot(l,s,0);if(e)return e;
 e=re_run(l,s,&identity);if(e)return e;
 e=re_snapshot(l,s,0);if(e)return e;
 for(i=0;i<RED_WORDS;i++)work[i]=s->a[i]^(i<16?0x12345678u:0);
 e=re_update(l,s,work,0,0);if(e)return e;
 e=re_run(l,s,&red_demo);if(e)return e;
 return re_close(l,s);
}
#endif
