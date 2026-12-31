#ifndef POTOK_TEMPORAL_H
#define POTOK_TEMPORAL_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Conservative dirty atlas tiles: no pixel reads, no hashes/collisions.
 * Unchanged faces retain their relative painter order. Changed faces
 * can affect only their old/new projected bounds. */
#define TEMP_MAX_TILES ((WIDTH/ROP_WIDTH)*((HEIGHT+ROP_HEIGHT-1)/ROP_HEIGHT))
struct temporal_state {
 Scene previous;
 Word sky;
 unsigned valid,geometry_frames,reused_geometry,full_output,partial_output,reused_output;
 unsigned dirty_tiles,skipped_tiles,output_pixels;
};
struct temporal_mask {
 unsigned char dirty[TEMP_MAX_TILES];
 unsigned tw,th,nx,ny,count,geometry;
};
static void temp_mark(struct temporal_mask *m,unsigned i)
{ if(!m->dirty[i]){m->dirty[i]=1;m->count++;} }
static void temp_all(struct temporal_mask *m)
{ unsigned i;for(i=0;i<m->nx*m->ny;i++)temp_mark(m,i); }
static int temp_bbox(void *ctx,const struct tri_vertex *v,Word color)
{
 struct temporal_mask *m=ctx;
 int i,x0=v[0].x,x1=x0,y0=v[0].y,y1=y0;
 unsigned x,y;
 (void)color;
 for(i=1;i<3;i++){
  if(v[i].x<x0)x0=v[i].x;
  if(v[i].x>x1)x1=v[i].x;
  if(v[i].y<y0)y0=v[i].y;
  if(v[i].y>y1)y1=v[i].y;
 }
 /* Include one pixel of edge rounding margin, then clamp. */
 if(x0>0)x0--;
 if(y0>0)y0--;
 if(x1<WIDTH-1)x1++;
 if(y1<HEIGHT-1)y1++;
 for(y=(unsigned)y0/m->th;y<=(unsigned)y1/m->th;y++)
  for(x=(unsigned)x0/m->tw;x<=(unsigned)x1/m->tw;x++)temp_mark(m,y*m->nx+x);
 return 0;
}
static int temp_face(const Scene *s,unsigned id,struct stream_point *v,Word *color)
{
 Record f=s->t[id],p;int i,k;
 if(!f.op)return 0;
 if(f.op!=FACE)return -1;
 for(i=0;i<3;i++){
  k=i==0?f.a:i==1?f.b:f.c;
  if(k<0||k>=256||!s->p[k].op)return -1;
  p=s->p[k];v[i]=(struct stream_point){p.a-s->cam.a,p.b-s->cam.b,p.c-s->cam.c};
 }
 *color=stream_rgb555(f.color);return 1;
}
static int temp_plan(const struct temporal_state *t,const Scene *s,Word sky,
                     unsigned tw,unsigned th,struct temporal_mask *m)
{
 unsigned i,j;int a,b,changed,e;
 struct stream_point av[3],bv[3];Word ac=0,bc=0;struct stream_stats st={0};
 memset(m,0,sizeof(*m));m->tw=tw;m->th=th;m->nx=(WIDTH+tw-1)/tw;m->ny=(HEIGHT+th-1)/th;
 if(!t->valid||stream_rgb555(t->sky)!=stream_rgb555(sky)){m->geometry=1;temp_all(m);return 0;}
 for(i=0;i<512;i++){
  a=temp_face(&t->previous,i,av,&ac);b=temp_face(s,i,bv,&bc);
  if(a<0||b<0)return ROP_BAD_RANGE;
  changed=a!=b;
  if(a&&b){
   changed=ac!=bc;
   for(j=0;j<3;j++)if(av[j].x!=bv[j].x||av[j].y!=bv[j].y||av[j].z!=bv[j].z)changed=1;
  }
  if(!changed)continue;
  m->geometry=1;
  if(a){e=stream_emit_face(av,av+1,av+2,ac,temp_bbox,m,&st);if(e)return e;}
  if(b){e=stream_emit_face(bv,bv+1,bv+2,bc,temp_bbox,m,&st);if(e)return e;}
 }
 return 0;
}
/* f(D)=((D & ~P) XOR B) & (A XOR B).
 * Compare f(0) and its D coefficient, bitwise; equivalent for every D. */
static int temp_bank_changed(const struct life_state *r)
{
 unsigned i;RopWord c0,c1,b0,b1;
 if(!r||!r->pending)return 0;
 for(i=0;i<LIFE_WORDS;i++){
  b0=r->resident[1][i];b1=r->wanted[1][i];
  c0=r->resident[0][i]^b0;c1=r->wanted[0][i]^b1;
  if((b0&c0)!=(b1&c1)||((c0^c1)&~ROP_PATTERN))return 1;
 }
 return 0;
}
#endif
