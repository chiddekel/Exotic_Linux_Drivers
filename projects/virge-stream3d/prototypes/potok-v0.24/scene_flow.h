#ifndef POTOK_SCENE_FLOW_H
#define POTOK_SCENE_FLOW_H
/* SPDX-License-Identifier: GPL-2.0-only */
#include "scene.h"
/* The two RAM slots already belong to Engine. Only the live pointer
 * denotes committed state. Decode/commit are serialized by the caller. */
struct scene_flow { Scene *live,*spare; };
struct scene_ticket { Scene *view; unsigned changed,copied,scanned; Word seq; };
static void scene_flow_init(struct scene_flow *p,Scene *a,Scene *b)
{ p->live=a;p->spare=b; }
static int scene_record_same(const Record *a,const Record *b)
{
 return a->op==b->op&&a->id==b->id&&a->a==b->a&&a->b==b->b&&a->c==b->c&&a->color==b->color;
}
/* A POINT is only inserted/replaced, never removed except by RESET.
 * Every old face therefore stays valid. A newly submitted FACE whose
 * references already exist is valid by construction. A forward reference
 * preserves old ABI behavior by triggering the original final check.
 * On a rejected frame the live slot, sequence and output ticket stay intact. */
static int scene_flow_prepare(struct scene_flow *p,const Frame *f,unsigned bytes,struct scene_ticket *out)
{
 Scene *s=p->live;unsigned i,dirty=0,copied=0,unresolved=0;
 if(bytes<8||f->h.tag!=MAGIC||!f->h.n||f->h.n>1024||bytes!=SIZE(f))return -1;
 if(f->r[0].op==RESET){s=p->spare;memset(s,0,sizeof(*s));dirty=1;}
 else if(!s->ready||(Word)(s->seq+1)!=f->h.seq)return -1;
 for(i=0;i<f->h.n;i++){
  Record r=f->r[i];Record *dst;unsigned kind=0;
  switch(r.op){
  case RESET:if(i)return -1;continue;
  case POINT:
   if(r.id>=256)return -1;
   dst=&s->p[r.id];
   break;
  case FACE:
   if(r.id>=512||(Word)r.a>=256||(Word)r.b>=256||(Word)r.c>=256)return -1;
   dst=&s->t[r.id];
   break;
  case ERASE:
   if(r.id>=512)return -1;
   dst=&s->t[r.id];if(!dst->op)continue;
   dirty=1;kind=1;break;
  case CAMERA:
   dst=&s->cam;
   break;
  case MASK:
   if(r.id>=512||!s->t[r.id].op)return -1;
   dst=&s->t[r.id];r.color&=(Word)r.a;if(!r.color)continue;
   dirty=1;kind=2;break;
  default:return -1;
  }
  /* Same raw record need not be written. It is already validated in
   * the live slot, so an identical FACE needs no reference test. */
  if(s==p->live&&!kind&&scene_record_same(dst,&r))continue;
  if(!dirty){
   if(r.op==POINT||r.op==FACE)dirty=!dst->op||dst->a!=r.a||dst->b!=r.b||dst->c!=r.c||(r.op==FACE&&dst->color!=r.color);
   else if(r.op==CAMERA)dirty=dst->a!=r.a||dst->b!=r.b||dst->c!=r.c;
  }
  if(r.op==FACE&&!unresolved)unresolved=!s->p[r.a].op||!s->p[r.b].op||!s->p[r.c].op;
  if(s==p->live){
   *p->spare=*s;s=p->spare;copied=1;
   dst=r.op==POINT?&s->p[r.id]:r.op==CAMERA?&s->cam:&s->t[r.id];
  }
  if(kind==1)dst->op=0;
  else if(kind==2)dst->color^=r.color;
  else *dst=r;
 }
 if(unresolved)for(i=0;i<512;i++){
  Record t=s->t[i];
  if(t.op&&(!s->p[t.a].op||!s->p[t.b].op||!s->p[t.c].op))return -1;
 }
 /* The renderer needs ready, not seq. Never touch live until render
  * succeeds; the sequence can advance without copying the scene. */
 if(s!=p->live){s->ready=1;s->seq=f->h.seq;}
 *out=(struct scene_ticket){s,dirty,copied,unresolved,f->h.seq};
 return 0;
}
static void scene_flow_commit(struct scene_flow *p,const struct scene_ticket *t)
{
 if(t->view!=p->live){p->spare=p->live;p->live=t->view;}
 p->live->seq=t->seq;p->live->ready=1;
}
#endif
