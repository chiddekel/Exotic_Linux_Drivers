#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include "core.h"
#include "stream_model.h"
#include "local_model.h"
static Engine local;
static Frame packet;
static Word pixels[PIXELS];
static struct stream_model model;
static struct stream_work work;
static RopWord backup[STREAM_SCRATCH/4];
static struct stream_report report;
static struct local_model lm;
static struct local_scene ls;
static RopWord local_backup[ATLAS_MAX_BYTES/4];
static struct rop_io local_io={&lm,lm_read,lm_write,lm_vread,lm_vwrite,lm_idle};
static struct fifo_link local_link={&local_io,0};
int main(int argc,char **argv){
 int fd=-1,stream=0,local_mode=0;
 unsigned n,count=0;
 FILE *out;
 if(argc!=3 || (strcmp(argv[1],"cpu") && strcmp(argv[1],"kernel") && strcmp(argv[1],"stream") && strcmp(argv[1],"local") && strcmp(argv[1],"direct") && strcmp(argv[1],"fused") && strcmp(argv[1],"atlas"))){
  fprintf(stderr,"bridge cpu|kernel|stream|local|direct|fused|atlas last.ppm < SCENE.PTK\n");return 1;
 }
 stream=!strcmp(argv[1],"stream");
 local_mode=!strcmp(argv[1],"atlas")?4:!strcmp(argv[1],"fused")?3:!strcmp(argv[1],"direct")?2:!strcmp(argv[1],"local");
 lm.direct=local_mode?local_mode-1:0;lm.drain=4;
 if(lm.direct==3&&atlas_select(ATLAS_DEFAULT_KIB,&lm.atlas))return 3;
 if(local_mode&&ls_open_mode(&local_link,&ls,LOCAL_BASE,DELTA_ALL,local_backup,lm.direct))return 3;
 if(!strcmp(argv[1],"kernel") && (fd=open("/dev/potok",O_RDWR))<0){perror("potok");return 1;}
 while((n=fread(&packet,1,8,stdin))!=0){
  if(n!=8 || packet.h.n>1024 || fread(packet.r,12,packet.h.n,stdin)!=packet.h.n) return 2;
  n=SIZE(&packet);
  if(fd<0){
   if(local_mode){
    if(scene_prepare(&local.scene,&local.next,&packet,n))return 3;
    if(ls_render(&local_link,&ls,&local.next,&work,packet.h.sky,&report))return 3;
    local.scene=local.next;
   } else if(stream){
    if(scene_prepare(&local.scene,&local.next,&packet,n))return 3;
    if(sm_render(&model,&local.next,&work,packet.h.sky,backup,local.image,DELTA_ALL,&report))return 3;
    local.scene=local.next;
   }else if(submit_frame(&local,&packet,n)) return 3;
  } else if(write(fd,&packet,n)!=(ssize_t)n){perror("write");return 3;}
  if(!strcmp(argv[2],"-")){
   if(local_mode&&ls_snapshot(&local_link,&ls,local.image))return 4;
   if(fd>=0 && read(fd,pixels,sizeof(pixels))!=sizeof(pixels)) return 4;
   if(fwrite(fd<0?local.image:pixels,1,sizeof(pixels),stdout)!=sizeof(pixels) || fflush(stdout)) return 5;
  }
  count++;
 }
 if(!count || ferror(stdin)) return 2;
 if(!strcmp(argv[2],"-")) return local_mode&&ls_close(&local_link,&ls,local_backup)?4:0;
 if(local_mode){if(ls_snapshot(&local_link,&ls,local.image)||ls_close(&local_link,&ls,local_backup))return 4;
  fprintf(stderr,"LOCAL frames=%u tiles=%u snapshots=%u CPU_read=%u CPU_write=%u ROP_fences=%u ROP_polls=%u ROP_waits=%u\n",ls.frames,ls.tiles,ls.snapshots,ls.aperture_read,ls.aperture_write,ls.rop.fences,ls.rop.polls,ls.rop.waits);
 }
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
