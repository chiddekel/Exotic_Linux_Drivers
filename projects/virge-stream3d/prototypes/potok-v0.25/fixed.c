/* Host-only exhaustive fixed-command reachability. */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "relation.h"
static unsigned q[65536],parent[65536],via[65536],depth[65536];
static unsigned char any[65536],isa[65536],slot[65536],slotisa[65536];
static const unsigned src[]={REL_S0,REL_S1,REL_D,REL_S0^REL_S1,REL_S0&REL_S1,REL_S0|REL_S1};
static unsigned count(const unsigned char *p)
{unsigned i,n=0;for(i=0;i<65536;i++)n+=p[i];return n;}
static void replay(unsigned v,unsigned code)
{
 unsigned path[64],n=0,i,j,u=v,out=0;
 while(u!=REL_D){assert(n<64);path[n++]=via[u];u=parent[u];}
 for(i=0;i<16;i++){
  unsigned a=i>>2&1,b=i>>1&1,d=i&1,s[]={a,b,d,a^b,a&b,a|b};
  for(j=n;j;j--)d=(code>>((i>>3)*4+s[path[j-1]]*2+d))&1;
  out|=d<<i;
 }
 assert(out==v);
}
static unsigned char packed[65536][12];
int main(void)
{
 unsigned masks[]={7,15,23,39,63},m,c,i,h,t,j,k,best,op,isaBest;
 for(m=0;m<5;m++){
  memset(any,0,sizeof any);memset(isa,0,sizeof isa);best=op=isaBest=0;
  for(c=0;c<256;c++){
   int allowed=c==0x16||c==0x61||c==0x66;
   memset(depth,255,sizeof depth);depth[REL_D]=0;q[0]=REL_D;t=1;
   for(h=0;h<t;h++){
    i=q[h];replay(i,c);any[i]=1;
    if(allowed)isa[i]=1;
    if(m>=1&&m<=3&&allowed&&depth[i]<=9&&(!packed[i][0]||depth[i]<packed[i][2])){
     unsigned u=i,r=depth[i];unsigned char *p=packed[i];memset(p,0,12);
     p[0]=m==1?0x66:m==2?0x88:0xee;p[1]=c;p[2]=r;
     while(r){unsigned id=via[u];p[2+r--]=id>=3?3:id;u=parent[u];}
    }
    if(m<4){slot[i]=1;if(allowed)slotisa[i]=1;}
    for(j=0;j<6;j++)if(masks[m]&(1u<<j)){
     k=rel_apply(c,REL_P,src[j],i)&65535;
     if(depth[k]!=~0u)continue;
     depth[k]=depth[i]+1;parent[k]=i;via[k]=j;q[t++]=k;
    }
   }
   if(t>best){best=t;op=c;}
   if(allowed&&t>isaBest)isaBest=t;
  }
  printf("mask=%u best=%02x states=%u union256=%u bestISA=%u unionISA=%u\n",masks[m],op,best,count(any),isaBest,count(isa));
 }
 printf("one selectable slot union256=%u unionISA=%u\n",count(slot),count(slotisa));
 {FILE *f=fopen("slots.bin","wb");unsigned n=0;assert(f);
  for(i=0;i<65536;i++)n+=packed[i][0]!=0;
  assert(fwrite(packed,12,65536,f)==65536);assert(!fclose(f));printf("bounded=%u\n",n);}
 return 0;
}
