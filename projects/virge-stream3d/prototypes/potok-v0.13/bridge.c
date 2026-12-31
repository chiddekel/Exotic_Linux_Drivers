#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "core.h"
#include "stream_model.h"
static Engine local;
static Frame packet;
static Word pixels[PIXELS];
static struct stream_model model;
static struct stream_work work;
static RopWord backup[STREAM_SCRATCH/4];
static struct stream_report report;
int main(int argc,char **argv){
 int fd=-1,stream=0;
 unsigned n,count=0;
 FILE *out;
 if(argc!=3 || (strcmp(argv[1],"cpu") && strcmp(argv[1],"kernel") && strcmp(argv[1],"stream"))){
  fprintf(stderr,"bridge cpu|kernel|stream last.ppm < SCENE.PTK\n");return 1;
 }
 stream=!strcmp(argv[1],"stream");
 if(!strcmp(argv[1],"kernel") && (fd=open("/dev/potok",O_RDWR))<0){perror("potok");return 1;}
 while((n=fread(&packet,1,8,stdin))!=0){
  if(n!=8 || packet.h.n>1024 || fread(packet.r,12,packet.h.n,stdin)!=packet.h.n) return 2;
  n=SIZE(&packet);
  if(fd<0){
   if(stream){
    if(scene_prepare(&local.scene,&local.next,&packet,n))return 3;
    if(sm_render(&model,&local.next,&work,packet.h.sky,backup,local.image,DELTA_ALL,&report))return 3;
    local.scene=local.next;
   }else if(submit_frame(&local,&packet,n)) return 3;
  } else if(write(fd,&packet,n)!=(ssize_t)n){perror("write");return 3;}
  if(!strcmp(argv[2],"-")){
   if(fd>=0 && read(fd,pixels,sizeof(pixels))!=sizeof(pixels)) return 4;
   if(fwrite(fd<0?local.image:pixels,1,sizeof(pixels),stdout)!=sizeof(pixels) || fflush(stdout)) return 5;
  }
  count++;
 }
 if(!count || ferror(stdin)) return 2;
 if(!strcmp(argv[2],"-")) return 0;
 if(fd<0) memcpy(pixels,local.image,sizeof(pixels));
 else if(read(fd,pixels,sizeof(pixels))!=sizeof(pixels)) return 4;
 out=fopen(argv[2],"wb");if(!out)return 5;
 fprintf(out,"P6\n320 240\n255\n");
 for(n=0;n<PIXELS;n++){
  unsigned v=pixels[n];
  fputc((v>>11)*255/31,out);fputc(((v>>5)&63)*255/63,out);fputc((v&31)*255/31,out);
 }
 fprintf(stderr,"%u frames\n",count);
 return fclose(out)!=0;
}
