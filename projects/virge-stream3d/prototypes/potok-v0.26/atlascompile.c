/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "local_scene.h"
int main(int argc,char **argv)
{
 static const unsigned budgets[]={336,348,360,372,384,420,444,512,600,744};
 struct atlas_plan p;unsigned i,horizon=ATLAS_DEFAULT_HORIZON;
 if(argc>2)return 1;
 if(argc==2){char *end;unsigned long v=strtoul(argv[1],&end,10);if(*end||!v||v>ATLAS_MAX_HORIZON)return 1;horizon=(unsigned)v;}
 puts("budget_KiB,scratch_KiB,tile_width,tile_height,tiles,phase_write_proxy,score");
 for(i=0;i<sizeof(budgets)/sizeof(budgets[0]);i++){
  if(atlas_select_for(budgets[i],horizon,&p))return 1;
  printf("%u,%u,%u,%u,%u,%u,%u\n",budgets[i],p.bytes/1024,p.w,p.h,p.tiles,p.phase_writes,p.score);
 }
 return 0;
}
