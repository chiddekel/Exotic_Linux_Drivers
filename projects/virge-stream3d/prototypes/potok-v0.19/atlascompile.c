/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include "local_scene.h"
int main(void)
{
 static const unsigned budgets[]={336,348,360,372,384,420,444,512,600,744};
 struct atlas_plan p;unsigned i;
 puts("budget_KiB,scratch_KiB,tile_width,tile_height,tiles,phase_write_proxy,score");
 for(i=0;i<sizeof(budgets)/sizeof(budgets[0]);i++){
  if(atlas_select(budgets[i],&p))return 1;
  printf("%u,%u,%u,%u,%u,%u,%u\n",budgets[i],p.bytes/1024,p.w,p.h,p.tiles,p.phase_writes,p.score);
 }
 return 0;
}
