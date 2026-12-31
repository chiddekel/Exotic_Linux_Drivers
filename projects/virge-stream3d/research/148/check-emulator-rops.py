import re,sys
s=open(sys.argv[1],errors='replace').read()
i=s.index('#define ROPMIX(');j=i
while True:
    k=s.index('\n',j)
    if not s[j:k].rstrip().endswith('\\'):break
    j=k+1
print('#include <stdio.h>\n#include <stdint.h>\n#include <stdlib.h>')
print(s[i:k])
print('''int main(void){unsigned c,t,i,bad=0;for(c=0;c<256;c++){int wrong=0;for(t=0;t<200;t++){
uint32_t D=rand()*2654435761u,P=rand()*2246822519u,S=rand()*3266489917u,out=0,r=0;
ROPMIX(c,D,P,S,out);
for(i=0;i<8;i++)if(c>>i&1)r|=(i&4?P:~P)&(i&2?S:~S)&(i&1?D:~D);
wrong|=r!=out;}if(wrong){bad++;printf("ROP %02x differs\\n",c);}}
printf("emulator: %u of 256 ROPs differ from the truth table\\n",bad);return 0;}''')
