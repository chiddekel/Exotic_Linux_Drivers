/* SPDX-License-Identifier: GPL-2.0-only */
/* Chapter 148: offline truth-table compilation and phase experiment.
 * This is a CPU reference, NOT a measurement/emulation of ViRGE. */
#include <stdio.h>
#include <assert.h>
typedef unsigned int Bits;
typedef unsigned char Code;
static Code compile_rop(unsigned (*fn)(unsigned,unsigned,unsigned))
{
 unsigned i,r=0;
 for(i=0;i<8;i++)r|=(fn(i>>2,(i>>1)&1,i&1)&1)<<i;
 return (Code)r;
}
static unsigned interaction(unsigned p,unsigned s,unsigned d){return d^(p&s);}
static Bits apply_rop(Code code,Bits p,Bits s,Bits d)
{
 Bits result=0;
 unsigned i;
 for(i=0;i<8;i++)if(code&(1u<<i))
  result|=(i&4?p:~p)&(i&2?s:~s)&(i&1?d:~d);
 return result;
}
int main(void)
{
 static unsigned short pattern[64],source[64],initial[64],out[8][64];
 unsigned i,j,k,phase,bit,x,y,index,unique=0;
 Code code=compile_rop(interaction);
 assert(code==0x6a);
 /* Falsifiable reference: 256 truth tables, all 8 inputs. */
 for(i=0;i<256;i++)for(j=0;j<8;j++)
  assert((apply_rop((Code)i,(j&4)?~0u:0,(j&2)?~0u:0,(j&1)?~0u:0)&1)==((i>>j)&1));
 for(i=0;i<64;i++){
  pattern[i]=(unsigned short)((i*7919u)^0xa53cu);
  source[i]=(unsigned short)((i*3391u)^0x5aa5u);
  initial[i]=(unsigned short)(i*97u);
 }
 /* Only phase changes; source and initial destination held constant.
  * Each 8x8 output is a separate trial, no feedback across phases. */
 for(phase=0;phase<8;phase++){
  for(i=0;i<64;i++){
   x=i%8;y=i/8;index=y*8+((x+phase)&7);
   out[phase][i]=(unsigned short)apply_rop(code,pattern[index],source[i],initial[i]);
   assert(out[phase][i]==(unsigned short)(initial[i]^(pattern[index]&source[i])));
   assert((unsigned short)apply_rop(code,pattern[index],source[i],out[phase][i])==initial[i]);
   for(bit=0;bit<16;bit++)
    assert(((out[phase][i]>>bit)&1)==interaction((pattern[index]>>bit)&1,(source[i]>>bit)&1,(initial[i]>>bit)&1));
  }
  for(j=0;j<phase;j++){for(k=0;k<64&&out[phase][k]==out[j][k];k++);if(k==64)break;}
  if(j==phase)unique++;
 }
 assert(unique==8);
 printf("ROP phase model: code %02x, 2048 truth-table cases, %u distinct phase outputs, reversible XOR\n",code,unique);
 return 0;
}
