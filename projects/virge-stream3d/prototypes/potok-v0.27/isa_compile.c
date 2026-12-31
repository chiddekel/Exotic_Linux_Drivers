/* Offline compiler, C99. Source order A,B,X,D fixes BFS ties. */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#ifdef NDEBUG
#error Tests require assertions
#endif
enum { N=65536, D=0xaaaa };
static uint16_t lo[1024],hi[1024],queue[N],parent[N],action[N];
static int depth[N],optimal[N];
static unsigned small[]={0x16,0x61,0x66};
typedef struct { unsigned n; uint16_t op[10]; } Plan;
static Plan chosen[N];
typedef struct { unsigned passes,cmd,src,x,d,both,hist[11]; } Stats;

static void init(void)
{
 unsigned src[]={0xf0f0,0xcccc,0xf0f0^0xcccc,D},k,i;
 for(k=0;k<1024;k++)for(i=0;i<16;i++){
  unsigned b=((i>>3)<<2)|(((src[k%4]>>i)&1)<<1);
  lo[k]|=((k/4>>b)&1)<<i;
  hi[k]|=((k/4>>(b+1))&1)<<i;
 }
}
static unsigned search(const unsigned *codes,unsigned count,unsigned limit,unsigned mask)
{
 unsigned list[1024],n=0,i,j,h,t=1;
 for(i=0;i<count;i++)for(j=0;j<4;j++)if(mask&(1u<<j))list[n++]=4*codes[i]+j;
 for(i=0;i<N;i++)depth[i]=-1;
 queue[0]=D;depth[D]=0;
 for(h=0;h<t;h++){
  unsigned v=queue[h],next=depth[v]+1;
  if(next>limit)break;
  for(i=0;i<n;i++){
   unsigned k=list[i],w=(lo[k]&~v)|(hi[k]&v);
   if(depth[w]>=0)continue;
   parent[w]=v;action[w]=k;depth[w]=next;queue[t++]=w;
   if(t==N)return t;
  }
 }
 return t;
}
static Plan decode(unsigned v)
{
 Plan p={0};unsigned j;
 assert(depth[v]>=0&&depth[v]<=10);
 p.n=depth[v];
 for(j=p.n;j;j--){p.op[j-1]=action[v];v=parent[v];}
 assert(v==D);return p;
}
static void check(unsigned v,const Plan *p,Stats *stats)
{
 unsigned i,j,x=0,d=0,last=1024;
 for(i=0;i<16;i++){
  unsigned a=i>>2&1,b=i>>1&1,s[]={a,b,a^b,i&1},acc=i&1;
  for(j=0;j<p->n;j++){
   unsigned k=p->op[j];
   acc=(k/4>>((i>>3)*4+2*s[k%4]+acc))&1;
  }
  assert(acc==((v>>i)&1));
 }
 for(j=0;j<p->n;j++){
  unsigned k=p->op[j];
  stats->cmd+=last/4!=k/4;stats->src+=!j||last%4!=k%4;
  x|=k%4==2;d|=k%4==3;last=k;
 }
 stats->hist[p->n]++;stats->passes+=p->n;
 stats->x+=x;stats->d+=d;stats->both+=x&&d;
}
static void report(unsigned *codes,unsigned count,FILE *out)
{
 Stats s={0};unsigned i,j;
 assert(search(codes,count,N,15)==N);
 for(i=0;i<N;i++){
  Plan p=decode(i);check(i,&p,&s);
  if(out){
   unsigned char bytes[5]={0};
   chosen[i]=p;optimal[i]=depth[i];
   for(j=0;j<p.n;j++){
    unsigned k=p.op[j],idx=0;
    while(idx<count&&codes[idx]!=k/4)idx++;
    assert(idx<count&&idx<3);
    bytes[j/2]|=(1+4*idx+k%4)<<(4*(j%2));
   }
   if(fwrite(bytes,1,5,out)!=5)exit(EXIT_FAILURE);
  }
 }
 printf("codes=%u",count);
 if(count<256)for(i=0;i<count;i++)printf(" %02x",codes[i]);
 printf("\nhist");
 for(i=0;i<11;i++)if(s.hist[i])printf(" %u:%u",i,s.hist[i]);
 printf("\npasses=%u cmd=%u src=%u needsX=%u needsD=%u both=%u mean=%.9f meanWrites=%.9f\n",
 s.passes,s.cmd,s.src,s.x,s.d,s.both,s.passes/(double)N,(s.passes+s.cmd+s.src)/(double)N);
}
#include "schedule.h"
int main(void)
{
 unsigned all[256],lib[36],alpha[]={1,4,5,6,9,10},trial[256],masks[]={11,7,3};
 unsigned i,j,k,n,best=0,count=256;Stats s={0};FILE *out;
 init();
 for(i=0;i<256;i++){
  all[i]=i;
  for(j=i+1;j<256;j++){
   unsigned pair[]={i,j};
   n=search(pair,2,N,15);if(n>best)best=n;
  }
 }
 printf("pairs=32640 best=%u\n",best);assert(best<N);
 for(i=3;i<=15;i+=4)printf("mask=%u reachable=%u\n",i,search(all,256,N,i));
 for(i=0;i<36;i++)lib[i]=16*alpha[i/6]+alpha[i%6];
 out=fopen("plans.bin","wb");if(!out)return EXIT_FAILURE;
 report(small,3,out);if(fclose(out))return EXIT_FAILURE;
 schedule(1,"stable.bin");schedule(0,"balanced.bin");
 report(all,256,NULL);report(lib,36,NULL);
 for(i=0;i<count;){
  for(j=k=0;j<count;j++)if(j!=i)trial[k++]=all[j];
  if(search(trial,k,4,15)==N){memcpy(all,trial,k*sizeof(*trial));count=k;}
  else i++;
 }
 for(i=0;i<count;i++){
  for(j=k=0;j<count;j++)if(j!=i)trial[k++]=all[j];
  assert(search(trial,k,4,15)<N);
 }
 report(all,count,NULL);
 for(i=0;i<3;i++){
  search(small,3,N,masks[i]);
  for(j=0;j<N;j++)if(depth[j]==optimal[j])chosen[j]=decode(j);
 }
 for(i=0;i<N;i++)check(i,&chosen[i],&s);
 printf("alternate xCount=%u dCount=%u bothCount=%u commands=%u sourceWrites=%u\n",s.x,s.d,s.both,s.cmd,s.src);
 return 0;
}
