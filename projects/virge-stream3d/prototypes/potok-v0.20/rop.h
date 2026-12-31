#ifndef POTOK_ROP_H
#define POTOK_ROP_H
/* SPDX-License-Identifier: GPL-2.0-only */
/* DB019-B sections 19.3 and 22.1, offsets relative to new MMIO. */
typedef unsigned int RopWord;
typedef char rop_word_size[sizeof(RopWord)==4?1:-1];
enum {
 R_STATUS=0x8504, R_FUNC=0x850c, R_SRC=0xa4d4, R_DST=0xa4d8,
 R_STRIDE=0xa4e4, R_PAT0=0xa4e8, R_PAT1=0xa4ec,
 R_BG=0xa4f0, R_FG=0xa4f4, R_CMD=0xa500,
 R_SIZE=0xa504,R_SXY=0xa508,R_DXY=0xa50c
};
#define ROP_PAGE 4096u
#define ROP_SCRATCH (4u*ROP_PAGE)
#define ROP_CAP (2u*1024u*1024u)
#define ROP_WIDTH 64u
#define ROP_HEIGHT 32u
#define ROP_PITCH (ROP_WIDTH*2u)
#define ROP_PATTERN 0x5aa55aa5u
#define ROP_NOP (15u<<27)
#define ROP_CMD ((0x6au<<17)|(3u<<25)|(1u<<8)|(1u<<5)|(1u<<2)|1u)
#define ROP_OK 0
#define ROP_BAD_RANGE -1
#define ROP_NOT_READY -2
#define ROP_TIMEOUT -3
#define ROP_MISMATCH -4
#define ROP_RESTORE -5

/* All addresses in VRAM callbacks are absolute offsets within the aperture.
 * wait_idle must drain FIFO and wait for idle, with a bounded timeout. */
struct rop_io {
 void *ctx;
 RopWord (*read_reg)(void *,unsigned);
 void (*write_reg)(void *,unsigned,RopWord);
 RopWord (*read_vram)(void *,unsigned);
 void (*write_vram)(void *,unsigned,RopWord);
 int (*wait_idle)(void *);
};
struct rop_report {
 unsigned reg_writes, triggers, readbacks, mismatches;
 unsigned first_offset;
 RopWord expected, found;
 int restored;
};
static int rop_valid_base(unsigned base)
{
 return base>=ROP_PAGE && !(base&(ROP_PAGE-1)) && base<=ROP_CAP-ROP_SCRATCH;
}
static RopWord rop_seed(unsigned offset)
{
 /* Different values at each dword, including guards. Unsigned wrap intended. */
 return 0x7f39a5c3u ^ (offset*0x9e3779b9u);
}
static void rop_write(struct rop_io *io,struct rop_report *r,unsigned reg,RopWord value)
{
 io->write_reg(io->ctx,reg,value);r->reg_writes++;
}
static int rop_verify(struct rop_io *io,unsigned base,unsigned parity,struct rop_report *r)
{
 unsigned i;
 for(i=0;i<ROP_SCRATCH;i+=4){
  RopWord expected=rop_seed(i), actual;
  if(parity && i>=2*ROP_PAGE && i<3*ROP_PAGE)
   expected ^= ROP_PATTERN & rop_seed(i-ROP_PAGE);
  actual=io->read_vram(io->ctx,base+i);r->readbacks++;
  if(actual!=expected){
   if(!r->mismatches){r->first_offset=i;r->expected=expected;r->found=actual;}
   r->mismatches++;
  }
 }
 return r->mismatches ? ROP_MISMATCH : ROP_OK;
}
/* Caller supplies scratch backup in ordinary RAM (16 KiB).
 * On timeout contents become indeterminate: do not race a stuck engine.
 * Registers remain modified, with AE disabled on successful completion. */
static int rop_experiment(struct rop_io *io,unsigned base,RopWord *backup,struct rop_report *r)
{
 unsigned i;
 int result=ROP_OK;
 *r=(struct rop_report){0};
 if(!rop_valid_base(base)) return ROP_BAD_RANGE;
 if((io->read_reg(io->ctx,R_FUNC)&0x11u)!=0x11u) return ROP_NOT_READY;
 if(io->wait_idle(io->ctx)) return ROP_TIMEOUT;
 for(i=0;i<ROP_SCRATCH;i+=4) backup[i/4]=io->read_vram(io->ctx,base+i);
 for(i=0;i<ROP_SCRATCH;i+=4) io->write_vram(io->ctx,base+i,rop_seed(i));
 /* Flush and verify aperture before sending a command. */
 if(rop_verify(io,base,0,r)){result=ROP_MISMATCH;goto restore;}
 /* Clear previous Autoexecute without starting a blit. */
 rop_write(io,r,R_CMD,ROP_NOP);
 if(io->wait_idle(io->ctx)) return ROP_TIMEOUT;
 /* All 10 setup writes fit within a drained 16-entry FIFO. */
 rop_write(io,r,R_SRC,base+ROP_PAGE);
 rop_write(io,r,R_DST,base+2*ROP_PAGE);
 rop_write(io,r,R_STRIDE,(ROP_PITCH<<16)|ROP_PITCH);
 rop_write(io,r,R_PAT0,~0u);
 rop_write(io,r,R_PAT1,~0u);
 rop_write(io,r,R_BG,ROP_PATTERN);
 rop_write(io,r,R_FG,ROP_PATTERN);
 rop_write(io,r,R_SIZE,((ROP_WIDTH-1)<<16)|ROP_HEIGHT);
 rop_write(io,r,R_SXY,0);
 rop_write(io,r,R_CMD,ROP_CMD);
 if(io->wait_idle(io->ctx)) return ROP_TIMEOUT;
 /* 3 executions, each after a drain, no pixel transfers between them.
  * Even number restores original data; odd toggles the mask. */
 for(i=0;i<3;i++){
  rop_write(io,r,R_DXY,0);r->triggers++;
  if(io->wait_idle(io->ctx)) return ROP_TIMEOUT;
 }
 result=rop_verify(io,base,1,r);
 if(!result){
  rop_write(io,r,R_DXY,0);r->triggers++;
  if(io->wait_idle(io->ctx)) return ROP_TIMEOUT;
  result=rop_verify(io,base,0,r);
 }
 rop_write(io,r,R_CMD,ROP_NOP);
 if(io->wait_idle(io->ctx)) return ROP_TIMEOUT;
restore:
 for(i=0;i<ROP_SCRATCH;i+=4)io->write_vram(io->ctx,base+i,backup[i/4]);
 for(i=0;i<ROP_SCRATCH;i+=4)
  if(io->read_vram(io->ctx,base+i)!=backup[i/4]) return ROP_RESTORE;
 r->restored=1;
 return result;
}
#endif
