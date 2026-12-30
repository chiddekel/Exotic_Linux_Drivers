#include <stdio.h>
#include "isa_plan.h"
#include "test_red_model.h"
static unsigned cost(const struct red_plan *p,unsigned *cmd)
{
 unsigned j,c=0xcc,s=RED_D,w=0;*cmd=0;
 for(j=0;j<p->count;j++){
  *cmd+=c!=p->step[j].code;w+=s!=p->step[j].source;
  c=p->step[j].code;s=p->step[j].source;
 }
 return w+*cmd;
}
int main(void)
{
 FILE *files[3];struct red_plan p[3],example[3];struct red_report r;
 unsigned i,j,cmd[3],w[3],sum[3]={0},totalcmd[3]={0},best=0,target=0;
 unsigned char bytes[5];static RopWord out[3][1024];
 files[0]=fopen("plans.bin","rb");files[1]=fopen("stable.bin","rb");files[2]=fopen("balanced.bin","rb");
 for(i=0;i<65536;i++){
  for(j=0;j<3;j++){
   assert(files[j]&&fread(bytes,1,5,files[j])==5&&!isa_decode(i,bytes,p+j));
   assert(p[j].count==p[0].count);
   w[j]=cost(p+j,cmd+j);sum[j]+=w[j];totalcmd[j]+=cmd[j];
  }
  assert(cmd[1]<=cmd[0]&&cmd[1]<=cmd[2]&&w[2]<=w[0]&&w[2]<=w[1]);
  if(w[0]-w[2]>best){best=w[0]-w[2];target=i;memcpy(example,p,sizeof p);}
 }
 assert(best);
 for(j=0;j<3;j++){
  assert(fgetc(files[j])==EOF);fclose(files[j]);reset();memcpy(orig,m.vram,sizeof orig);
  assert(!red_experiment(&link,RB,example+j,backup,NULL,out[j],&r));
  assert(!memcmp(orig,m.vram,sizeof orig)&&r.rel.restored&&r.plan_writes==example[j].count+cost(example+j,cmd+j));
  assert(!memcmp(out[0],out[j],sizeof out[0]));
  printf("catalog %u CMD=%u SRC=%u sum=%u example=%04x MMIO=%u\n",j,totalcmd[j],sum[j]-totalcmd[j],sum[j],target,m.writes);
 }
 return 0;
}
