#ifdef NDEBUG
#error Tests require assertions
#endif
#include <stdio.h>
#include <string.h>
#include <stdint.h>
static uint8_t tr[16][4][256];

static uint16_t q[65536];
static uint32_t dist[65536];
static unsigned src[4]={0xf0,0xcc,0x3c,0xaa};
static unsigned comp(unsigned u,unsigned s,unsigned d){
 unsigned o=0,k;
 for(k=0;k<8;k++)o|=((u>>((((s>>k)&1)<<1)|((d>>k)&1)))&1)<<k;
 return o;
}
static unsigned reach16(unsigned *codes,unsigned nc,unsigned mask,unsigned *maxd,unsigned hist[256]){
 unsigned h=0,t=1,f,k,c,n,g,d;
 memset(dist,255,sizeof dist);q[0]=0xaaaa;dist[0xaaaa]=0;*maxd=0;memset(hist,0,256*sizeof(unsigned));hist[0]=1;
 while(h<t){f=q[h++];d=dist[f]+1;for(k=0;k<4;k++)if(mask&(1u<<k))for(c=0;c<nc;c++){
 g=codes[c];n=tr[g&15][k][f&255]|((unsigned)tr[g>>4][k][f>>8]<<8);
 if(dist[n]==UINT32_MAX){dist[n]=d;q[t++]=n;hist[d]++;if(d>*maxd)*maxd=d;}
 }}
 return t;
}

#include <assert.h>
int main(void){
 unsigned a,b,s,d,m,hist[256],codes[3]={0x16,0x61,0x66},best=0,n,i;
 FILE *f=fopen("plans.bin","rb");assert(f);
 for(a=0;a<16;a++)for(s=0;s<4;s++)for(d=0;d<256;d++)tr[a][s][d]=comp(a,src[s],d);
 for(a=0;a<256;a++)for(b=a+1;b<256;b++){
  unsigned pair[]={a,b};
  n=reach16(pair,2,15,&m,hist);if(n>best)best=n;
 }
 assert(best==18097);
 assert(reach16(codes,3,15,&m,hist)==65536&&m==9);
 for(i=0;i<65536;i++){
  unsigned state=0xaaaa,len=0,j;unsigned char bytes[5];
  assert(fread(bytes,1,5,f)==5);
  for(j=0;j<10;j++){
   unsigned token=(bytes[j/2]>>(4*(j%2)))&15,op;
   if(!token)continue;
   assert(token<=12&&j==len);len++;
   op=codes[(token-1)/4];s=(token-1)%4;
   state=tr[op&15][s][state&255]|((unsigned)tr[op>>4][s][state>>8]<<8);
  }
  assert(state==i&&dist[i]==len);
 }
 assert(fgetc(f)==EOF);fclose(f);
 printf("PASS pairs=32640 best=%u plans=65536 max=%u\n",best,m);
 return 0;
}
