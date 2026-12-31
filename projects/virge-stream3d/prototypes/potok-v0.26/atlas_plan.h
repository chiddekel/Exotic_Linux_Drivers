#ifndef POTOK_ATLAS_PLAN_H
#define POTOK_ATLAS_PLAN_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Included after LS_* definitions. All dimensions preserve the 64x32
 * semantic period; atlas expansion is spatial replication, not new data. */
#define ATLAS_DEFAULT_KIB 384u
#define ATLAS_MAX_KIB 744u
#define ATLAS_DEFAULT_HORIZON 33u
#define ATLAS_MAX_HORIZON 65535u
#define ATLAS_MAX_BYTES (ATLAS_MAX_KIB*1024u)
struct atlas_plan {
 unsigned w,h,pitch,bank,bytes,tiles,phase_writes,score;
};
static int atlas_candidate_for(unsigned w,unsigned h,unsigned frames,struct atlas_plan *p)
{
 unsigned x,y,tw,th,lastw=0,lasth=0,writes=0,tiles=0;
 if(!frames||frames>ATLAS_MAX_HORIZON||w<ROP_WIDTH||w>WIDTH||w%ROP_WIDTH||h<ROP_HEIGHT||h>HEIGHT||h%ROP_HEIGHT)return -1;
 for(y=0;y<HEIGHT;y+=h)for(x=0;x<WIDTH;x+=w){
  tw=WIDTH-x<w?WIDTH-x:w;th=HEIGHT-y<h?HEIGHT-y:h;
  /* DST, trigger, occasional SIZE; phase-start SRC/CMD, worst-case stride. */
  writes+=2+(tw!=lastw||th!=lasth);lastw=tw;lasth=th;tiles++;
 }
 p->w=w;p->h=h;p->pitch=w*2;p->bank=p->pitch*h;
 p->bytes=LS_A+3*p->bank+ROP_PAGE;p->tiles=tiles;
 p->phase_writes=writes+3;
 /* Proxy points, bounded frame horizon: two tiled phases per frame.
  * FIFO term is lower bound on 16-entry reservations, not polling time.
  * Fixed per-frame transfers/fences retain their explicit cost;
  * cold C copy/XOR, VRAM footprint and CPU open/close are charged once. */
 p->score=frames*(16u*(2*tiles+2)+4u*(2*p->phase_writes+12)+
                8u*(2*((p->phase_writes+15)/16))+16u*2+
                (4*VRAM_FRAME_BYTES)/ROP_PAGE)
            + 2*p->bank/ROP_PAGE+ p->bytes/ROP_PAGE*6u;
 return 0;
}
static int atlas_candidate(unsigned w,unsigned h,struct atlas_plan *p)
{ return atlas_candidate_for(w,h,ATLAS_DEFAULT_HORIZON,p); }
static int atlas_select_for(unsigned budget_kib,unsigned frames,struct atlas_plan *best)
{
 unsigned w,h;struct atlas_plan p;int found=0;
 if(budget_kib<LS_DIRECT_SIZE/1024u||budget_kib>ATLAS_MAX_KIB)return -1;
 for(h=ROP_HEIGHT;h<=HEIGHT;h+=ROP_HEIGHT)for(w=ROP_WIDTH;w<=WIDTH;w+=ROP_WIDTH){
  if(atlas_candidate_for(w,h,frames,&p)||p.bytes>budget_kib*1024u)continue;
  if(!found||p.score<best->score||(p.score==best->score&&p.bytes<best->bytes)){
   *best=p;found=1;
  }
 }
 return found?0:-1;
}
static int atlas_select(unsigned budget_kib,struct atlas_plan *best)
{ return atlas_select_for(budget_kib,ATLAS_DEFAULT_HORIZON,best); }
#endif
