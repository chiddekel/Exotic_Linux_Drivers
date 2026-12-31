#include <stdio.h>
#include "potok.h"
static Frame frame;
static void begin_frame(Word seq,Word sky){
 frame.h.tag=MAGIC;frame.h.n=0;frame.h.sky=sky;frame.h.seq=seq;
}
static int emit_record(Word op,Word id,Coord a,Coord b,Coord c,Word color){
 Record *r;
 if(frame.h.n>=1024) return -1;
 r=frame.r+frame.h.n++;
 r->op=op;r->id=id;r->a=a;r->b=b;r->c=c;r->color=color;return 0;
}
static int end_frame(FILE *out){
 return fwrite(&frame,1,SIZE(&frame),out)==SIZE(&frame) && fflush(out)==0 ? 0:-1;
}
