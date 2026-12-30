/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "relation.h"
/* Four independent inputs P,A,B,D. D is also preserved as immutable
 * source; X is the accumulator, initially D. C=A XOR B. */
static const unsigned src[]={REL_S0,REL_S1,REL_D,REL_S0^REL_S1};
static unsigned short queue[65536],parent[65536];
static unsigned char dist[65536],code[65536],source[65536];
static unsigned search(unsigned mask)
{
 unsigned h=0,t=1,f,s,c,n;
 memset(dist,255,sizeof(dist));queue[0]=REL_D;dist[REL_D]=0;
 while(h<t){
  f=queue[h++];if(dist[f]==5)continue;
  for(s=0;s<4;s++)if(mask&(1u<<s))for(c=0;c<256;c++){
   n=rel_apply(c,REL_P,src[s],f)&65535u;
   if(dist[n]!=255)continue;
   dist[n]=dist[f]+1;parent[n]=f;code[n]=c;source[n]=s;queue[t++]=n;
  }
 }
 return t;
}
static void verify(unsigned n)
{
 unsigned p[5],i,j,k,x,v[4],r=0,f=n,len=dist[n];
 assert(len<=5);
 for(i=len;i;i--){p[i-1]=f;f=parent[f];}
 assert(f==REL_D);
 for(i=0;i<16;i++){
  v[0]=(i>>2)&1;v[1]=(i>>1)&1;v[2]=i&1;v[3]=v[0]^v[1];x=v[2];
  for(j=0;j<len;j++){k=(((i>>3)&1)<<2)|(v[source[p[j]]]<<1)|x;x=(code[p[j]]>>k)&1;}
  r|=x<<i;
 }
 assert(r==n);
}
int main(void)
{
 unsigned masks[]={3,11,7,15},i,j,n,max;
 static const unsigned expected[]={23104,33856,57600,65536};
 for(i=0;i<4;i++){
  n=search(masks[i]);assert(n==expected[i]);max=0;
  for(j=0;j<n;j++){verify(queue[j]);if(dist[queue[j]]>max)max=dist[queue[j]];}
  printf("mask=%u reachable=%u/65536 max_depth=%u verified=%u\n",masks[i],n,max,n);
 }
 return 0;
}
