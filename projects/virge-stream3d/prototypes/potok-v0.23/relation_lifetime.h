#ifndef POTOK_RELATION_LIFETIME_H
#define POTOK_RELATION_LIFETIME_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* Fixed-width x86 little-endian control ABI: no pointers or native longs. */
#define LIFE_WORDS (ROP_PAGE/4u)
#define LIFE_PATCH_MAX 32u
#define LIFE_RESET 1u
#define LIFE_EVICT_C 2u
struct life_patch { RopWord bank,word,value; };
struct life_batch { RopWord count,flags;struct life_patch patch[LIFE_PATCH_MAX]; };
#define POTOK_LIFE_IOCTL _IOW('P',0x20,struct life_batch)
typedef char life_batch_size[sizeof(struct life_batch)==392?1:-1];
struct life_state {
 RopWord wanted[2][LIFE_WORDS],resident[2][LIFE_WORDS];
 unsigned pending,evict,refreshes,noops,retained,patched,rebuilt,evictions;
 unsigned logical_ab,logical_c,upload_bytes,verify_bytes;
};
static RopWord life_default(unsigned bank,unsigned i)
{ return rel_data((bank?RED_OFF_B:RED_OFF_A)+i*4); }
static void life_init(struct life_state *r)
{
 unsigned b,i;memset(r,0,sizeof(*r));
 for(b=0;b<2;b++)for(i=0;i<LIFE_WORDS;i++)r->resident[b][i]=r->wanted[b][i]=life_default(b,i);
}
/* All entries are checked before changing wanted; duplicates are last-wins. */
static int life_stage(struct life_state *r,const struct life_batch *batch)
{
 unsigned b,i;
 if(!r||!batch||batch->count>LIFE_PATCH_MAX||(batch->flags&~(LIFE_RESET|LIFE_EVICT_C)))return ROP_BAD_RANGE;
 for(i=0;i<batch->count;i++)if(batch->patch[i].bank>1||batch->patch[i].word>=LIFE_WORDS)return ROP_BAD_RANGE;
 if(batch->flags&LIFE_RESET)for(b=0;b<2;b++)for(i=0;i<LIFE_WORDS;i++)r->wanted[b][i]=life_default(b,i);
 for(i=0;i<batch->count;i++)r->wanted[batch->patch[i].bank][batch->patch[i].word]=batch->patch[i].value;
 r->evict|=!!(batch->flags&LIFE_EVICT_C);r->pending=1;
 return 0;
}
enum { LIFE_KEEP, LIFE_PATCH, LIFE_REBUILD };
/* Conservative proxy: verified PCI traffic (8 B per dword) weighted
 * four times local bytes; rebuild charges two full rectangles + 128
 * points for commands, rather than assuming a measured PCI/GPU rate. */
static unsigned life_strategy(unsigned changed,unsigned bank,unsigned valid,unsigned evict)
{
 if(!valid||evict)return LIFE_REBUILD;
 if(!changed)return LIFE_KEEP;
 return 32u*changed*(bank/ROP_PAGE)<=2u*bank+128u?LIFE_PATCH:LIFE_REBUILD;
}
#endif
