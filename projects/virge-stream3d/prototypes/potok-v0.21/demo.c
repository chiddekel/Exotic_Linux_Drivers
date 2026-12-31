#include "game.h"
int main(void){
 int i;
 FILE *out=fopen("SCENE.PTK","wb");
 if(!out) return 1;
 begin_frame(0,0x1084);
 emit_record(RESET,0,0,0,0,0);
 emit_record(POINT,0,-100,-60,220,0);
 emit_record(POINT,1,100,-60,220,0);
 emit_record(POINT,2,0,105,300,0);
 emit_record(POINT,3,0,-15,125,0);
 emit_record(FACE,0,0,1,2,0x001f);
 emit_record(FACE,1,0,2,3,0x05bf);
 emit_record(FACE,2,1,2,3,0xfcc0);
 emit_record(FACE,3,0,1,3,0xf986);
 if(end_frame(out)) return 1;
 for(i=1;i<=32;i++){
  begin_frame((Word)i,0x1084);
  emit_record(CAMERA,0,(Coord)(i*2),0,0,0);
  if(i==16) emit_record(MASK,1,31,0,0,31);
  if(end_frame(out)) return 1;
 }
 return fclose(out)!=0;
}
