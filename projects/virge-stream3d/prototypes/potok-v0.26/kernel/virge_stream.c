// SPDX-License-Identifier: GPL-2.0-only
#include <linux/module.h>
#include <linux/fs.h>
#include <linux/miscdevice.h>
#include <linux/vmalloc.h>
#include <linux/mutex.h>
#include <linux/sched.h>
#include <linux/uaccess.h>
#include <linux/capability.h>
#include <linux/ioctl.h>
#include "../core.h"
#include "../scene_flow.h"
#include "pci_probe.h"
static DEFINE_MUTEX(lock);
static Engine *engine;
static Frame *packet;
static struct scene_flow flow;
static int acquire(struct inode *ino,struct file *fp)
{
 int result=0;
 if(!capable(CAP_SYS_ADMIN)) return -EPERM;
 mutex_lock(&lock);
 if(engine) result=-EBUSY;
 else {
  engine=vmalloc(sizeof(*engine));
  packet=vmalloc(sizeof(*packet));
  if(!engine || !packet){
   vfree(engine);vfree(packet);engine=NULL;packet=NULL;result=-ENOMEM;
  } else {
   memset(engine,0,sizeof(*engine));
   scene_flow_init(&flow,&engine->scene,&engine->next);
   if(scene_resident){
    result=vg_scene_session(0,NULL);
    if(result){vfree(engine);vfree(packet);engine=NULL;packet=NULL;}
   }
  }
 }
 mutex_unlock(&lock);return result;
}
static int drop(struct inode *ino,struct file *fp)
{
 mutex_lock(&lock);if(scene_resident)vg_scene_session(2,NULL);vfree(engine);vfree(packet);engine=NULL;packet=NULL;
 mutex_unlock(&lock);return 0;
}
static ssize_t send_frame(struct file *fp,const char __user *p,size_t n,loff_t *off)
{
 ssize_t result=n;unsigned changed=0;
 if(n<8 || n>sizeof(*packet)) return -EINVAL;
 mutex_lock(&lock);
 if(copy_from_user(packet,p,n)) result=-EFAULT;
 else if(scene_local==8){
  struct scene_ticket ticket;
  if(scene_flow_prepare(&flow,packet,n,&ticket))result=-EINVAL;
  else {
   int e=vg_scene_render(ticket.view,packet->h.sky,engine->depth,ticket.changed);
   if(e)result=e;else scene_flow_commit(&flow,&ticket);
  }
 }
 else if(scene_hw){
  if(scene_prepare_delta(&engine->scene,&engine->next,packet,n,scene_local==7?&changed:0)) result=-EINVAL;
  else {
   int e=vg_scene_render(&engine->next,packet->h.sky,engine->depth,changed);
   if(e)result=e;
   else {engine->scene=engine->next;if(!scene_resident)memcpy(engine->image,engine->depth,sizeof(engine->image));}
  }
 }
 else if(submit_frame(engine,packet,n)) result=-EINVAL;
 mutex_unlock(&lock);return result;
}
static ssize_t snapshot(struct file *fp,char __user *p,size_t n,loff_t *off)
{
 ssize_t result=sizeof(engine->image);
 if(n<sizeof(engine->image)) return -EINVAL;
 mutex_lock(&lock);
 if(!(scene_local==8?flow.live->ready:engine->scene.ready)) result=-EAGAIN;
 else if(scene_resident){
  int e=vg_scene_session(1,engine->image);
  if(e)result=e;
  else if(copy_to_user(p,engine->image,sizeof(engine->image)))result=-EFAULT;
 }
 else if(copy_to_user(p,engine->image,sizeof(engine->image))) result=-EFAULT;
 mutex_unlock(&lock);return result;
}
/* Stage an atomic batch in RAM. The next valid Frame commits it. */
static long relation_ioctl(struct file *fp,unsigned int cmd,unsigned long arg)
{
 struct life_batch batch;long e;
 if(cmd!=POTOK_LIFE_IOCTL)return -ENOTTY;
 if(scene_local<5)return -EOPNOTSUPP;
 mutex_lock(&lock);
 if(!engine)e=-ENODEV;
 else if(copy_from_user(&batch,(void __user *)arg,sizeof(batch)))e=-EFAULT;
 else e=vg_scene_stage(&batch);
 mutex_unlock(&lock);return e;
}
static const struct file_operations ops={
 .owner=THIS_MODULE,.open=acquire,.release=drop,.write=send_frame,.read=snapshot,.unlocked_ioctl=relation_ioctl,.llseek=no_llseek
};
static struct miscdevice dev={.minor=MISC_DYNAMIC_MINOR,.name="potok",.fops=&ops};
static int __init start(void)
{
 int err;
 if(scene_local>8 || (scene_local&&(!scene_hw||!scene_resident)) || (scene_resident&&!scene_hw) || delta_test>2 || fifo_test>3 || scene_hw>3 || texture_test>2 || relation_test>3 || dual_test>1 || rrs_test>2 || redundant_test>6 || ((rop_test || tri_test || delta_test || fifo_test || scene_hw || texture_test || relation_test || dual_test || rrs_test || redundant_test) && !hardware) ||
    ((unsigned)rop_test+(unsigned)tri_test+(delta_test!=0)+(fifo_test!=0)+(scene_hw!=0)+(texture_test!=0)+(relation_test!=0)+(dual_test!=0)+(rrs_test!=0)+(redundant_test!=0)>1)) return -EINVAL;
 err=misc_register(&dev);
 if(err)return err;
 if(hardware){
  err=pci_register_driver(&virge_driver);
  if(err){misc_deregister(&dev);return err;}
 }
 return 0;
}
static void __exit stop(void){if(hardware)pci_unregister_driver(&virge_driver);misc_deregister(&dev);}
module_init(start);
module_exit(stop);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("POTOK 0.26 reference CPU and experimental ViRGE register scheduler");
