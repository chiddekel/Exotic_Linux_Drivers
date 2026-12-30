/* SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <string.h>
#include <assert.h>
#include "stream_model.h"
#include "resident_scene.h"
static struct stream_model model,refmodel;
static Scene scene,next;
static Frame frame;
static struct stream_work work;
static RopWord backup[STREAM_SCRATCH/4],refbackup[STREAM_SCRATCH/4],orig[STREAM_SCRATCH/4];
static Word out[PIXELS],ref[PIXELS];
int main(void)
{
 struct rop_io io={&model,sm_read,sm_write,sm_vread,sm_vwrite,sm_idle};
 struct fifo_link l={&io,0};
 struct resident_scene s={0};
 struct stream_report r;
 FILE *f=fopen("SCENE.PTK","rb");
 unsigned i,frames=0;
 assert(f);
 for(i=0;i<STREAM_SCRATCH/4;i++)model.vram[i]=i*31+123;
 memcpy(orig,model.vram,sizeof(orig));
 assert(!rs_open(&l,&s,MODEL_BASE,DELTA_ALL,backup));
 assert(rs_snapshot(&l,&s,out)==ROP_BAD_RANGE);
 while(fread(&frame.h,1,8,f)==8){
  assert(frame.h.n<=1024&&fread(frame.r,12,frame.h.n,f)==frame.h.n);
  assert(!scene_apply(&scene,&next,&frame,SIZE(&frame)));
  assert(!rs_render(&l,&s,&scene,&work,frame.h.sky,&r));
  frames++;
 }
 fclose(f);
 assert(frames==33&&s.frames==33&&!s.snapshots&&!s.read_bytes);
 assert(!rs_snapshot(&l,&s,out));
 assert(!sm_render(&refmodel,&scene,&work,frame.h.sky,refbackup,ref,DELTA_ALL,&r));
 assert(!memcmp(out,ref,sizeof(out))&&s.snapshots==1&&s.read_bytes==VRAM_FRAME_BYTES);
 printf("Resident scene: %u frames, one image readback, %u -> %u B image read, clear %u B\n",
    frames,frames*VRAM_FRAME_BYTES,s.read_bytes,s.clear_bytes);
 assert(!rs_close(&l,&s,backup)&&!s.active&&!memcmp(orig,model.vram,sizeof(orig)));
 assert(rs_snapshot(&l,&s,out)==ROP_BAD_RANGE);
 assert(!rs_open(&l,&s,MODEL_BASE,0,backup));model.mode=2;model.draws=0;
 assert(rs_render(&l,&s,&scene,&work,frame.h.sky,&r)==ROP_MISMATCH);
 assert(s.faulted&&!s.ready&&rs_close(&l,&s,backup)==DELTA_FAULT);
 puts("Resident scene lifecycle, final image equivalence, guard failure and blocked restore PASS");
 return 0;
}
