/* A comparator made of blits: D = ROP3(P,S,D), one blit for each bit of precision. */
#include <stdio.h>
static unsigned rop(unsigned c,unsigned p,unsigned s,unsigned d){unsigned k,r=0;
 for(k=0;k<8;k++)if(c>>k&1)r|=(k&4?p:~p)&(k&2?s:~s)&(k&1?d:~d);return r;}
int main(void){unsigned n,bad=0,all=0,a,k,b;
 for(n=1;n<=8;n++)for(a=0;a<1u<<n;a++)for(k=0;k<1u<<n;k++){unsigned d=0;
  for(b=0;b<n;b++)d=rop(0xe8,k>>b&1?~0u:0,a>>b&1?~0u:0,d);
  all++;bad+=(d&1)!=(a+k>=1u<<n);bad+=d!=0&&d!=~0u;}
 printf("MAJ comparator: %u cases, %u wrong\n",all,bad);return bad!=0;}
