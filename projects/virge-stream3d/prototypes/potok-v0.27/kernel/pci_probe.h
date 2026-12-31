/* SPDX-License-Identifier: GPL-2.0-only */
/* S3 DB019-B, sections 15.1.2, 19.3, 22.1. */
#include <linux/pci.h>
#include <linux/io.h>
#include <linux/delay.h>
#include <linux/slab.h>
#include <linux/vmalloc.h>
#include "../stream_hw.h"
#include "../resident.h"
#include "../resident_scene.h"
#include "../rel_hw.h"
#include "../rel_plans.h"
#include "../dual_hw.h"
#include "../dual_plans.h"
#include "../rrs_hw.h"
#include "../rrs_plans.h"
#include "../grpo_plans.h"
#include "../redundant_hw.h"
#include "../isa_plan.h"
#include "../isa_demo.h"
#include "../redundant_plans.h"
#include "../red_epoch_demo.h"
#include "../evolve.h"
#include "../hub.h"
#include "../local_scene.h"
#define VIRGE_MMIO 0x1000000UL
static bool hardware, rop_test, tri_test, scene_resident;
static unsigned scene_local, scene_budget_kib=ATLAS_DEFAULT_KIB, scene_horizon=ATLAS_DEFAULT_HORIZON;
static unsigned scratch_base, delta_test, fifo_test, scene_hw, scene_base, texture_test, relation_test, dual_test, rrs_test, redundant_test;
module_param(hardware,bool,0400);
module_param(rop_test,bool,0400);
module_param(tri_test,bool,0400);
module_param(scratch_base,uint,0400);
module_param(delta_test,uint,0400);
module_param(fifo_test,uint,0400);
module_param(scene_hw,uint,0400);
module_param(scene_base,uint,0400);
module_param(scene_resident,bool,0400);
module_param(scene_local,uint,0400);
module_param(scene_budget_kib,uint,0400);
module_param(scene_horizon,uint,0400);
MODULE_PARM_DESC(scene_horizon,"Expected frame horizon for scene_local=5/6/7/8 (1-65535)");
MODULE_PARM_DESC(scene_budget_kib,"Atlas scratch limit in KiB (336-744, scene_local=4/5/6/7/8)");
MODULE_PARM_DESC(scene_local,"Local 3D-to-ROP: 0 off, 1 tiled X (340 KiB), 2 direct output, 3 grouped direct (336 KiB), 4 adaptive atlas, 5 temporal residency, 6 dirty output tiles, 7 natural TRC, 8 lazy transactional flow; requires scene_hw and scene_resident");
MODULE_PARM_DESC(scene_resident,"Keep offscreen frame in VRAM until explicit read/close (requires scene_hw)");
module_param(texture_test,uint,0400);
module_param(relation_test,uint,0400);
module_param(dual_test,uint,0400);
module_param(rrs_test,uint,0400);
module_param(redundant_test,uint,0400);
MODULE_PARM_DESC(redundant_test,"1=single redundant plan, 2=resident bank epoch diagnostic, 3=compiled ISA tile, 4=AND slot, 5=OR slot, 6=evolving bank, 7=A hub");
MODULE_PARM_DESC(rrs_test,"1=greedy RRS, 2=global GRPO diagnostic");
MODULE_PARM_DESC(dual_test,"Two-bank local ROP diagnostic: 1=compiled plan");
MODULE_PARM_DESC(relation_test,"Offline-compiled ROP relation: 1=fixed 0x6a, 2=restricted library, 3=composite");
MODULE_PARM_DESC(texture_test,"Resident texture diagnostic: 1=manual UV hypothesis, 2=86Box v6.0 UV profile");
MODULE_PARM_DESC(scene_hw,"Experimental scene backend: 1=full, 2=gradients, 3=all delta");
MODULE_PARM_DESC(scene_base,"Explicit unused aligned 160, 340 or 336 KiB VRAM span");
MODULE_PARM_DESC(fifo_test,"Opt-in A/B asynchronous FIFO diagnostic: 1=full, 2=gradients, 3=all");
MODULE_PARM_DESC(delta_test,"A/B 3D delta diagnostic: 1=gradients, 2=all 13 parameters");
MODULE_PARM_DESC(hardware,"Bind unclaimed 5333:5631");
MODULE_PARM_DESC(tri_test,"Opt-in scratch VRAM 3D triangle diagnostic");
MODULE_PARM_DESC(rop_test,"Opt-in destructive scratch VRAM ROP diagnostic");
MODULE_PARM_DESC(scratch_base,"Explicit unused aligned VRAM region (size depends on diagnostic) within first 2 MiB");
struct virge_mapping {
 void __iomem *mmio,*scratch;
 unsigned base;
 RopWord *scene_backup;
 struct stream_work *work;
 int poisoned;
 struct resident_scene residency;
 struct local_scene local_pipe;
 struct life_state *life;
 struct temporal_state *temporal;
};
static DEFINE_MUTEX(scene_device_lock);
static struct virge_mapping *scene_device;
static RopWord vg_rd(void *ctx,unsigned reg)
{
 struct virge_mapping *m=ctx;
 return readl(m->mmio+reg);
}
static void vg_wr(void *ctx,unsigned reg,RopWord value)
{
 struct virge_mapping *m=ctx;
 writel(value,m->mmio+reg);
}
static RopWord vg_vr(void *ctx,unsigned off)
{
 struct virge_mapping *m=ctx;
 return readl(m->scratch+(off-m->base));
}
static void vg_vw(void *ctx,unsigned off,RopWord value)
{
 struct virge_mapping *m=ctx;
 writel(value,m->scratch+(off-m->base));
}
static int vg_idle(void *ctx)
{
 unsigned i;
 for(i=0;i<1000;i++){
  RopWord s=vg_rd(ctx,R_STATUS);
  if(s==~0u) return -EIO;
  if((s&0x3f00u)==0x3000u) return 0; /* idle bit 13 + 16 free FIFO slots */
  udelay(10);
 }
 return -ETIMEDOUT;
}
static void vg_fifo_pause(void *ctx)
{ (void)ctx;udelay(10); }
static int vg_scene_session(int action,Word *out)
{
 struct virge_mapping *m;
 struct rop_io io;
 struct fifo_link fl;
 int e;
 mutex_lock(&scene_device_lock);
 m=scene_device;
 if(!m){e=-ENODEV;goto done;}
 if(m->poisoned){e=-EIO;goto done;}
 io=(struct rop_io){m,vg_rd,vg_wr,vg_vr,vg_vw,vg_idle};
 fl=(struct fifo_link){&io,vg_fifo_pause};
 if(scene_local){
  if(action==0)e=ls_open_ex(&fl,&m->local_pipe,m->base,
     scene_hw==1?0:(scene_hw==2?DELTA_GRADIENTS:DELTA_ALL),m->scene_backup,scene_local>=7?4:scene_local-1,scene_budget_kib,m->life,scene_local>=5?scene_horizon:ATLAS_DEFAULT_HORIZON,m->temporal);
  else if(action==1)e=ls_snapshot(&fl,&m->local_pipe,out);
  else {
   e=ls_close(&fl,&m->local_pipe,m->scene_backup);
   if(!e)pr_info("POTOK LOCAL frames=%u tiles=%u C=%u ROP=%u ROP_MMIO=%u TRI_MMIO=%u snapshots=%u frame_read=%u CPU_read=%u CPU_write=%u ROP_fences=%u ROP_polls=%u ROP_waits=%u grouped=%u busy_grants=%u phase_fences=%u rect_bytes=%u atlas=%ux%u scratch=%u\n",
       m->local_pipe.frames,m->local_pipe.tiles,m->local_pipe.c_builds,m->local_pipe.rop.triggers,
       m->local_pipe.rop.writes,m->local_pipe.tri.writes,m->local_pipe.snapshots,
       m->local_pipe.frame_read,m->local_pipe.aperture_read,m->local_pipe.aperture_write,m->local_pipe.rop.fences,m->local_pipe.rop.polls,m->local_pipe.rop.waits,
       m->local_pipe.grouped_blits,m->local_pipe.rop.busy_grants,m->local_pipe.phase_fences,m->local_pipe.rop_rect_bytes,ls_tw(&m->local_pipe),ls_th(&m->local_pipe),ls_extent(&m->local_pipe));
   if(!e&&m->life)pr_info("POTOK LIFE refresh=%u noops=%u keep=%u patch=%u rebuild=%u evict=%u upload=%u verify=%u\n",
       m->life->refreshes,m->life->noops,m->life->retained,m->life->patched,m->life->rebuilt,m->life->evictions,m->life->upload_bytes,m->life->verify_bytes);
   if(!e&&scene_local>=7)pr_info("POTOK TRC idle=%u geometry=%u ROP=%u\n",m->local_pipe.natural_idle,m->local_pipe.natural_geometry,m->local_pipe.natural_rop);
   if(!e&&m->temporal)pr_info("POTOK TEMP geometry=%u reused_geometry=%u full=%u partial=%u reused_output=%u dirty=%u skipped=%u pixels=%u\n",
       m->temporal->geometry_frames,m->temporal->reused_geometry,m->temporal->full_output,m->temporal->partial_output,m->temporal->reused_output,
       m->temporal->dirty_tiles,m->temporal->skipped_tiles,m->temporal->output_pixels);
  }
 }else if(action==0)e=rs_open(&fl,&m->residency,m->base,
     scene_hw==1?0:(scene_hw==2?DELTA_GRADIENTS:DELTA_ALL),m->scene_backup);
 else if(action==1)e=rs_snapshot(&fl,&m->residency,out);
 else {
  e=rs_close(&fl,&m->residency,m->scene_backup);
  if(!e)pr_info("POTOK resident frames=%u snapshots=%u clear_bytes=%u image_read_bytes=%u\n",
       m->residency.frames,m->residency.snapshots,m->residency.clear_bytes,m->residency.read_bytes);
 }
 if(e){m->poisoned=1;e=-EIO;pr_err("POTOK resident session failed; reboot isolated guest\n");}
done:
 mutex_unlock(&scene_device_lock);
 return e;
}
static int vg_scene_stage(const struct life_batch *batch)
{
 struct virge_mapping *m;int e;
 mutex_lock(&scene_device_lock);m=scene_device;
 if(!m)e=-ENODEV;
 else if(m->poisoned)e=-EIO;
 else e=ls_stage(&m->local_pipe,batch)?-EINVAL:0;
 mutex_unlock(&scene_device_lock);return e;
}
static int vg_scene_render(const Scene *s,Word sky,Word *out,unsigned changed)
{
 struct virge_mapping *m;
 struct rop_io io;
 struct fifo_link fl;
 struct stream_report report;
 int e;
 mutex_lock(&scene_device_lock);
 m=scene_device;
 if(!m){e=-ENODEV;goto done;}
 if(m->poisoned){e=-EIO;goto done;}
 io=(struct rop_io){m,vg_rd,vg_wr,vg_vr,vg_vw,vg_idle};
 fl=(struct fifo_link){&io,vg_fifo_pause};
 if(scene_local>=7)e=ls_render_natural(&fl,&m->local_pipe,s,m->work,sky,&report,changed);
 else if(scene_local)e=ls_render(&fl,&m->local_pipe,s,m->work,sky,&report);
 else if(scene_resident)e=rs_render(&fl,&m->residency,s,m->work,sky,&report);
 else e=stream_hw_render(&fl,m->base,s,m->work,sky,m->scene_backup,out,
     scene_hw==1?0:(scene_hw==2?DELTA_GRADIENTS:DELTA_ALL),&report);
 if(e){m->poisoned=1;pr_err("POTOK scene failed=%d; backend poisoned, reboot test guest\n",e);e=-EIO;}
done:
 mutex_unlock(&scene_device_lock);
 return e;
}
static int virge_probe(struct pci_dev *p,const struct pci_device_id *id)
{
 struct virge_mapping *m;
 struct rop_report report;
 struct tri_report tr;
 struct delta_report dr;
 struct fifo_report fr;
 struct resident_report rr;
 struct rel_report lr;
 struct dual_report du;
 struct red_report red;
 struct red_epoch *epoch;
 RopWord *epoch_work;
 struct fifo_link fl;
 struct rop_io io;
 RopWord *backup,*reference;
 u16 command;
 u32 status;
 unsigned scene_size=scene_local>=2?LS_DIRECT_SIZE:scene_local?LS_SIZE:STREAM_SCRATCH;
 struct atlas_plan plan;
 int err;
 (void)id;
 if(!(pci_resource_flags(p,0)&IORESOURCE_MEM) ||
    pci_resource_len(p,0)<VIRGE_MMIO+0x10000) return -ENODEV;
 if(pci_read_config_word(p,PCI_COMMAND,&command)) return -EIO;
 if(!(command&PCI_COMMAND_MEMORY)) return -EOPNOTSUPP;
 /* Don't run concurrent DMA or enable bus mastering. */
 if((rop_test || tri_test || delta_test || fifo_test || texture_test) && ((command&PCI_COMMAND_MASTER)||!rop_valid_base(scratch_base))) return -EINVAL;
 if(scene_local>=4){
  if(atlas_select_for(scene_budget_kib,scene_local>=5?scene_horizon:ATLAS_DEFAULT_HORIZON,&plan))return -EINVAL;
  scene_size=plan.bytes;
 }
 if(scene_hw && ((command&PCI_COMMAND_MASTER)||!ls_valid_extent(scene_base,scene_size)))return -EINVAL;
 if(relation_test && ((command&PCI_COMMAND_MASTER)||!rel_valid_base(scratch_base)))return -EINVAL;
 if((dual_test||rrs_test) && ((command&PCI_COMMAND_MASTER)||!dual_valid_base(scratch_base)))return -EINVAL;
 if(redundant_test && ((command&PCI_COMMAND_MASTER)||!red_valid_base(scratch_base)))return -EINVAL;
 err=pci_request_region(p,0,"potok");
 if(err) return err;
 m=kzalloc(sizeof(*m),GFP_KERNEL);
 if(!m){err=-ENOMEM;goto region;}
 m->mmio=ioremap(pci_resource_start(p,0)+VIRGE_MMIO,0x10000);
 if(!m->mmio){err=-ENOMEM;goto free_mapping;}
 status=vg_rd(m,R_STATUS);
 if(status==~0u){err=-EIO;goto unmap;}
 pci_set_drvdata(p,m);
 dev_info(&p->dev,"POTOK PCI diagnostic status=%08x\n",status);
 if(scene_hw){
  m->base=scene_base;
  m->scratch=ioremap(pci_resource_start(p,0)+m->base,scene_size);
  m->scene_backup=vmalloc(scene_size);
  m->work=vmalloc(sizeof(*m->work));
  if(scene_local>=5)m->life=vmalloc(sizeof(*m->life));
  if(scene_local==6)m->temporal=vmalloc(sizeof(*m->temporal));
  if(!m->scratch||!m->scene_backup||!m->work||(scene_local>=5&&!m->life)||(scene_local==6&&!m->temporal)){err=-ENOMEM;goto scene_fail;}
  mutex_lock(&scene_device_lock);
  if(scene_device){mutex_unlock(&scene_device_lock);err=-EBUSY;goto scene_fail;}
  scene_device=m;
  mutex_unlock(&scene_device_lock);
  dev_info(&p->dev,"POTOK scene backend mapped; mode=%u base=%x bytes=%u\n",scene_hw,scene_base,scene_size);
  return 0;
 }
 if(redundant_test){
  m->base=scratch_base;
  m->scratch=ioremap(pci_resource_start(p,0)+m->base,RED_SCRATCH);
  backup=vmalloc(RED_SCRATCH);
  if(!m->scratch||!backup){vfree(backup);dev_err(&p->dev,"REDUNDANT NOT RUN: allocation failed\n");return 0;}
  io=(struct rop_io){m,vg_rd,vg_wr,vg_vr,vg_vw,vg_idle};
  fl=(struct fifo_link){&io,vg_fifo_pause};
  if(redundant_test==2||redundant_test==6||redundant_test==7){
   epoch=vmalloc(sizeof(*epoch));epoch_work=redundant_test==2?vmalloc(ROP_PAGE):NULL;
   if(!epoch||(redundant_test==2&&!epoch_work)){vfree(epoch);vfree(epoch_work);vfree(backup);dev_err(&p->dev,"RED-EPOCH NOT RUN: allocation failed\n");return 0;}
   memset(epoch,0,sizeof(*epoch));
   err=redundant_test==7?hub_demo(&fl,epoch,m->base,backup):redundant_test==6?ev_demo(&fl,epoch,m->base,backup,1):re_demo(&fl,epoch,m->base,backup,epoch_work);
   dev_info(&p->dev,"RED-EPOCH %s result=%d runs=%u reuses=%u c_builds=%u x_resets=%u snapshots=%u dirty_words=%u blits=%u writes=%u cpu_read=%u cpu_write=%u restored=%d verified=%d\n",
       err?"FAIL":"PASS",err,epoch->runs,epoch->reuses,epoch->c_builds,epoch->x_resets,epoch->snapshots,epoch->changed_words,epoch->report.rel.fifo.triggers,epoch->report.rel.fifo.writes,epoch->report.cpu_read_bytes,epoch->report.cpu_write_bytes,epoch->report.rel.restored,epoch->report.rel.verified);
   if(err)dev_err(&p->dev,"RED-EPOCH failed: stop and reboot isolated guest\n");
   vfree(epoch_work);vfree(epoch);vfree(backup);return 0;
  }
  if(redundant_test==4||redundant_test==5){
   err=slot_experiment(redundant_test==4?0x88:0xee,&fl,m->base,
       redundant_test==4?&slot_and:&slot_or,backup,NULL,NULL,&red);
  }else if(redundant_test==3){
   struct red_plan plan;
   err=isa_decode(ISA_TARGET,isa_bytes,&plan);
   if(err){vfree(backup);return -EINVAL;}
   err=red_experiment(&fl,m->base,&plan,backup,NULL,NULL,&red);
  }else err=red_experiment(&fl,m->base,&red_demo,backup,NULL,NULL,&red);
  dev_info(&p->dev,"REDUNDANT %s result=%d prep=%u plan=%u prep_writes=%u plan_writes=%u total_writes=%u cpu_read=%u cpu_write=%u checked=%u coverage=%04x mismatches=%u restored=%d verified=%d\n",
       err?"FAIL":"PASS",err,red.prep_blits,red.plan_blits,red.prep_writes,red.plan_writes,red.rel.fifo.writes,red.cpu_read_bytes,red.cpu_write_bytes,red.rel.checked,red.rel.coverage,red.rel.mismatches,red.rel.restored,red.rel.verified);
  if(err)dev_err(&p->dev,"REDUNDANT failed: stop and reboot isolated guest\n");
  vfree(backup);return 0;
 }
 if(dual_test||rrs_test){
  m->base=scratch_base;
  m->scratch=ioremap(pci_resource_start(p,0)+m->base,DUAL_SCRATCH);
  backup=vmalloc(DUAL_SCRATCH);
  if(!m->scratch||!backup){vfree(backup);dev_err(&p->dev,"DUAL NOT RUN: allocation failed\n");return 0;}
  io=(struct rop_io){m,vg_rd,vg_wr,vg_vr,vg_vw,vg_idle};
  fl=(struct fifo_link){&io,vg_fifo_pause};
  err=rrs_test?rrs_experiment(&fl,m->base,rrs_test==2?&grpo_demo:&rrs_demo,backup,&du):dual_experiment(&fl,m->base,&dual_demo_plan,backup,&du);
  dev_info(&p->dev,"%s %s result=%d blits=%u writes=%u src=%u dst=%u code=%u checked=%u coverage=%04x mismatches=%u restored=%d verified=%d\n",
       rrs_test==2?"GRPO":rrs_test?"RRS":"DUAL",err?"FAIL":"PASS",err,du.rel.fifo.triggers,du.rel.fifo.writes,du.rel.source_writes,du.dst_writes,du.rel.code_writes,du.rel.checked,du.rel.coverage,du.rel.mismatches,du.rel.restored,du.rel.verified);
  if(err)dev_err(&p->dev,"DUAL failed: stop and reboot isolated guest\n");
  vfree(backup);return 0;
 }
 if(relation_test){
  m->base=scratch_base;
  m->scratch=ioremap(pci_resource_start(p,0)+m->base,REL_SCRATCH);
  backup=vmalloc(REL_SCRATCH);
  if(!m->scratch||!backup){vfree(backup);dev_err(&p->dev,"RELATION NOT RUN: allocation failed\n");return 0;}
  io=(struct rop_io){m,vg_rd,vg_wr,vg_vr,vg_vw,vg_idle};
  fl=(struct fifo_link){&io,vg_fifo_pause};
  err=rel_experiment(&fl,m->base,relation_test==1?&rel_fixed_plan:(relation_test==2?&rel_library_plan:&rel_composite_plan),backup,&lr);
  dev_info(&p->dev,"RELATION %s profile=%u result=%d blits=%u writes=%u code_writes=%u source_writes=%u checked=%u coverage=%04x mismatches=%u first_offset=%x restored=%d verified=%d\n",
       err?"FAIL":"PASS",relation_test,err,lr.fifo.triggers,lr.fifo.writes,
       lr.code_writes,lr.source_writes,lr.checked,lr.coverage,lr.mismatches,lr.first_offset,lr.restored,lr.verified);
  if(err==ROP_TIMEOUT||err==FIFO_STATUS_ERROR)
   dev_err(&p->dev,"RELATION status/timeout: stop and reboot isolated guest\n");
  vfree(backup);return 0;
 }
 if(!rop_test && !tri_test && !delta_test && !fifo_test && !texture_test) return 0;
 m->base=scratch_base;
 m->scratch=ioremap(pci_resource_start(p,0)+m->base,ROP_SCRATCH);
 backup=kmalloc(ROP_SCRATCH,GFP_KERNEL);
 if(!m->scratch || !backup){
  kfree(backup);dev_err(&p->dev,"Diagnostic NOT RUN: scratch/backup allocation failed\n");return 0;
 }
 io=(struct rop_io){m,vg_rd,vg_wr,vg_vr,vg_vw,vg_idle};
 if(texture_test){
  reference=vmalloc(ROP_PAGE);
  if(!reference){kfree(backup);dev_err(&p->dev,"TEXTURE NOT RUN: reference allocation failed\n");return 0;}
  fl=(struct fifo_link){&io,vg_fifo_pause};
  err=resident_experiment(&fl,m->base,backup,reference,
      texture_test==1?TEX_DOC_SCALE:TEX_86BOX_SCALE,&rr);
  dev_info(&p->dev,"TEXTURE %s profile=%u result=%d uploads=%u/%u bytes=%u/%u hits=%u triggers=%u/%u probes=%u compared_dwords=%u mismatches=%u restored=%d verified=%d\n",
       err?"FAIL":"PASS",texture_test,err,rr.full.uploads,rr.resident.uploads,
       rr.full.upload_bytes,rr.resident.upload_bytes,rr.resident.hits,
       rr.full.fifo.triggers,rr.resident.fifo.triggers,rr.probes,rr.compared_dwords,
       rr.mismatches,rr.restored,rr.verified);
  if(err==ROP_TIMEOUT||err==FIFO_STATUS_ERROR)
   dev_err(&p->dev,"TEXTURE status/timeout: reboot isolated guest; do not touch VRAM\n");
  vfree(reference);kfree(backup);return 0;
 }
 if(fifo_test){
  reference=vmalloc(FIFO_REF_BYTES);
  if(!reference){kfree(backup);dev_err(&p->dev,"FIFO NOT RUN: reference allocation failed\n");return 0;}
  fl=(struct fifo_link){&io,vg_fifo_pause};
  err=fifo_experiment(&fl,m->base,backup,reference,
      fifo_test==1?0:(fifo_test==2?DELTA_GRADIENTS:DELTA_ALL),&fr);
  dev_info(&p->dev,"FIFO %s mode=%u result=%d full=%u queued=%u triggers=%u/%u submitted=%u completed=%u compared_dwords=%u mismatches=%u phase=%u restored=%d verified=%d\n",
       err?"FAIL":"PASS",fifo_test,err,fr.full_writes,fr.async.writes,fr.full_triggers,
       fr.async.triggers,fr.submitted,fr.completed,fr.compared_dwords,fr.mismatches,fr.failed_phase,fr.restored,fr.verified);
  dev_info(&p->dev,"FIFO waits=%u fences=%u polls=%u busy_grants=%u full_draw_waits=%u\n",
       fr.async.waits,fr.async.fences,fr.async.polls,fr.async.busy_grants,fr.full_draw_waits);
  if(err==ROP_TIMEOUT||err==FIFO_STATUS_ERROR)
   dev_err(&p->dev,"FIFO status/timeout: state uncertain; stop and reboot isolated guest.\n");
  vfree(reference);kfree(backup);return 0;
 }
 if(delta_test){
  reference=vmalloc(DELTA_REF_BYTES);
  if(!reference){kfree(backup);dev_err(&p->dev,"DELTA NOT RUN: reference allocation failed\n");return 0;}
  err=delta_experiment(&io,m->base,backup,reference,
                       delta_test==1?DELTA_GRADIENTS:DELTA_ALL,&dr);
  dev_info(&p->dev,"DELTA %s mode=%u result=%d full=%u delta=%u saved=%u triggers=%u/%u compared_dwords=%u mismatches=%u failed_step=%u restored=%d verified=%d\n",
       err?"FAIL":"PASS",delta_test,err,dr.full_writes,dr.delta_writes,dr.skipped,
       dr.full_triggers,dr.delta_triggers,dr.compared_dwords,dr.mismatches,dr.failed_step,dr.restored,dr.verified);
  dev_info(&p->dev,"DELTA batches full=%u,%u,%u,%u,%u delta=%u,%u,%u,%u,%u\n",
       dr.full_batch[0],dr.full_batch[1],dr.full_batch[2],dr.full_batch[3],dr.full_batch[4],
       dr.delta_batch[0],dr.delta_batch[1],dr.delta_batch[2],dr.delta_batch[3],dr.delta_batch[4]);
  if(err==ROP_TIMEOUT)dev_err(&p->dev,"DELTA timeout: state invalid, reboot isolated guest.\n");
  vfree(reference);kfree(backup);return 0;
 }
 if(tri_test){
  err=tri_experiment(&io,m->base,backup,&tr);
  dev_info(&p->dev,"TRI %s result=%d writes=%u triggers=%u red=%u green=%u mismatches=%u restored=%d\n",
      err?"FAIL":"PASS",err,tr.writes,tr.triggers,tr.red,tr.green,tr.mismatches,tr.restored);
  if(err==ROP_TIMEOUT)dev_err(&p->dev,"TRI timeout: reboot isolated test guest.\n");
  kfree(backup);return 0;
 }
 err=rop_experiment(&io,m->base,backup,&report);
 dev_info(&p->dev,"ROP %s result=%d writes=%u triggers=%u readbacks=%u mismatches=%u restored=%d\n",
   err?"FAIL":"PASS",err,report.reg_writes,report.triggers,report.readbacks,report.mismatches,report.restored);
 if(report.mismatches)
  dev_err(&p->dev,"first mismatch scratch +%x expected=%08x found=%08x\n",
    report.first_offset,report.expected,report.found);
 if(err==ROP_TIMEOUT)
  dev_err(&p->dev,"ROP timeout: scratch and engine state uncertain. Stop and reboot test guest.\n");
 kfree(backup);
 /* Keep resource claimed until explicit unload, even if experiment fails. */
 return 0;
scene_fail:
 vfree(m->scene_backup);vfree(m->work);vfree(m->life);vfree(m->temporal);
 if(m->scratch)iounmap(m->scratch);
 pci_set_drvdata(p,NULL);
unmap:
 iounmap(m->mmio);
free_mapping:
 kfree(m);
region:
 pci_release_region(p,0);
 return err;
}
static void virge_remove(struct pci_dev *p)
{
 struct virge_mapping *m=pci_get_drvdata(p);
 mutex_lock(&scene_device_lock);
 if(scene_device==m)scene_device=NULL;
 if(m->residency.active||m->local_pipe.active)dev_warn(&p->dev,"Removing active resident epoch: VRAM not restored; reboot guest\n");
 vfree(m->scene_backup);vfree(m->work);vfree(m->life);vfree(m->temporal);
 if(m->scratch)iounmap(m->scratch);
 iounmap(m->mmio);
 kfree(m);
 mutex_unlock(&scene_device_lock);
 pci_release_region(p,0);
}
static const struct pci_device_id virge_ids[]={
 {PCI_DEVICE(0x5333,0x5631)}, {0,}
};
static struct pci_driver virge_driver={
 .name="potok-virge",.id_table=virge_ids,
 .probe=virge_probe,.remove=virge_remove
};
