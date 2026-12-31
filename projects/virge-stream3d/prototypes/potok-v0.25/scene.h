#ifndef POTOK_SCENE_H
#define POTOK_SCENE_H
#include "potok.h"
typedef struct { Record p[256],t[512],cam; Word seq; int ready; } Scene;
static int scene_prepare_delta(const Scene *current,Scene *s,const Frame *f,unsigned bytes,unsigned *changed)
{
 unsigned i,dirty=0;
 if(bytes<8 || f->h.tag!=MAGIC || !f->h.n || f->h.n>1024 || bytes!=SIZE(f)) return -1;
 if(f->r[0].op==RESET){memset(s,0,sizeof(*s));dirty=1;}
 else {
  if(!(*current).ready || (Word)((*current).seq+1)!=f->h.seq) return -1;
  *s=(*current);
 }
 for(i=0;i<f->h.n;i++){
  Record r=f->r[i];
  switch(r.op){
  case RESET: if(i) return -1; break;
  case POINT: if(r.id>=256) return -1;
   if(changed&&!dirty){Record *p=&s->p[r.id];dirty=!p->op||p->a!=r.a||p->b!=r.b||p->c!=r.c;}
   s->p[r.id]=r;break;
  case FACE:
   if(r.id>=512 || (Word)r.a>=256 || (Word)r.b>=256 || (Word)r.c>=256) return -1;
   if(changed&&!dirty){Record *t=&s->t[r.id];dirty=!t->op||t->a!=r.a||t->b!=r.b||t->c!=r.c||t->color!=r.color;}
   s->t[r.id]=r;break;
  case ERASE: if(r.id>=512) return -1;if(changed&&!dirty)dirty=!!s->t[r.id].op;s->t[r.id].op=0;break;
  case CAMERA: if(changed&&!dirty)dirty=s->cam.a!=r.a||s->cam.b!=r.b||s->cam.c!=r.c;s->cam=r;break;
  case MASK:
   if(r.id>=512 || !s->t[r.id].op) return -1;
   if(changed&&!dirty)dirty=!!(r.color & (Word)r.a);
   s->t[r.id].color^=(Word)(r.color & (Word)r.a);break;
  default:return -1;
  }
 }
 for(i=0;i<512;i++){
  Record t=s->t[i];
  if(t.op && (!s->p[t.a].op || !s->p[t.b].op || !s->p[t.c].op)) return -1;
 }
 s->ready=1;s->seq=f->h.seq;if(changed)*changed=dirty;
 return 0;
}

static int scene_prepare(const Scene *current,Scene *s,const Frame *f,unsigned bytes)
{ return scene_prepare_delta(current,s,f,bytes,0); }

static int scene_apply(Scene *current,Scene *s,const Frame *f,unsigned bytes)
{ if(scene_prepare(current,s,f,bytes))return -1;*current=*s;return 0; }
#endif
