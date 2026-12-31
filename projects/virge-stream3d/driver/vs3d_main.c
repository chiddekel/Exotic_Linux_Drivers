// SPDX-License-Identifier: GPL-2.0
/* ViRGE Stream3D kernel module: owns the S3 ViRGE 86C325, feeds validated command
 * buffers to it (command DMA ring or paced MMIO), and reports when frames are complete. */
#include <linux/delay.h>
#include <linux/dma-mapping.h>
#include <linux/fs.h>
#include <linux/hrtimer.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/math64.h>
#include <linux/miscdevice.h>
#include <linux/mm.h>
#include <linux/module.h>
#include <linux/mutex.h>
#include <linux/pci.h>
#include <linux/sched.h>
#include <linux/uaccess.h>
#include <linux/vmalloc.h>
#include <linux/wait.h>
#include "vs3d_core.h"
#include "vs3d_fb.h"
#include "vs3d_mode.h"

#define NAME "vs3d"
#define RING_BYTES 0x10000
#define RING_DW (RING_BYTES / 4)
#define REFILL_DW 4096			/* at most 16 KiB per refill, with interrupt */
#define PROLOGUE_DW 14
#define MAX_FRAME_BYTES (VS3D_MAX_CMD_BYTES + 4 * (PROLOGUE_DW + VS3D_MAX_OPS * VS3D_OP_DW))
#define WATCHDOG (2 * HZ)

static bool test_stall;
module_param(test_stall, bool, 0400);
MODULE_PARM_DESC(test_stall, "allow VS3D_TEST_STALL (slow-device emulator only)");

static bool no_irq;
module_param(no_irq, bool, 0400);
MODULE_PARM_DESC(no_irq, "do not use the interrupt; a timer replaces it");

/* The card takes a new start address at a retrace, but the data book does not say whether that
 * is before or after the interrupt. So the address is written only far away from both. */
#define PERIOD_NS 16600000		/* of the 320x240 mode */
#define FLIP_AFTER_NS 2000000
#define FLIP_BEFORE_NS 500000
/* Without the interrupt a retrace is seen at the next timer tick, 4 ms late with HZ=250. */
#define FLIP_BEFORE_TIMER_NS (NSEC_PER_SEC / HZ + 1000000)
#define VBLANK_LOST_NS 50000000

enum { F_FREE, F_FILLING, F_HELD, F_READY, F_ACTIVE };

struct frame {
	u32 *cmd;		/* blits, driver prologue, the validated copy, blits */
	u32 n, pos;
	u32 head, tail;		/* where the copy begins and ends */
	struct vs3d_op op[VS3D_MAX_OPS];
	u32 ops;
	u32 fence, flags, pace;
	int state;
	u32 after_flip;		/* guest: number of the flip that must be on the screen first */
	bool given;		/* the card has every command; only then it can be complete */
	u64 textures;
	struct vs3d_motion motion;
};

struct vs3d {
	struct pci_dev *pdev;
	void __iomem *vram, *mm;
	struct vs3d_ring ring;
	dma_addr_t ring_dma;
	bool have_irq, opened, mode_set, guest, dead, closing;
	struct vgastate text;

	struct mutex ioctl;	/* one ioctl at a time; WAIT does not take it */
	spinlock_t lock;	/* everything below, also from interrupts */
	wait_queue_head_t wq;
	struct hrtimer timer;
	bool timer_on, in_timer;
	struct frame frame[2], *active;
	u32 enables, enabled_status;
	u32 last_fence, done_fence, bad_from, bad_to;
	u32 front, buf_fence[2];
	/* Display clock, from the first VS3D_SUBMIT_CLOCK to the end of the mode. */
	bool clock;
	u32 vblank, shown;	/* number of the last retrace; of the one that showed the last frame */
	u64 vblank_at, clock_at;	/* time of the last retrace, 0: none seen yet; of the start */
	u32 flip_fence, flip_pace;	/* complete, not on the screen yet; 0: none */
	u64 flip_since, flip_at;	/* frame complete; address written, 0: not yet */
	/* Wide mode: how the picture in each buffer moves while it is on the screen. */
	struct vs3d_wide wide;
	struct vs3d_motion motion[2], next_motion;
	struct vs3d_op next_op[VS3D_MAX_OPS];
	u32 next_ops, next_after;	/* all; of them, after the triangles */
	u64 next_textures;
	u32 motion_from[2];	/* number of its first retrace; counts from the flip */
	u32 view_for;		/* the view of this retrace is written */
	/* Guest flips are numbered: ordered by the program, written to the card when the frame before
	 * them is complete, shown after the next retrace. Only one may wait to be written. */
	u32 guest_ordered, guest_written, guest_shown;
	u32 guest_start, guest_fence;	/* of the ordered one */
	u64 guest_flip_at;	/* the address was written */
	/* Colours on their way: given by the guest, ordered with a flip, written with it, on the card */
	struct vs3d_palette pal_next, pal_ordered, pal_written, pal_card;
	bool pal_given, pal_with_order, pal_with_write, pal_known;
	struct vs3d_wait hist[8];
	struct vs3d_stats stats;
	u32 progress[4];
	unsigned long progress_at;
};

static struct vs3d *dev;	/* one card */

static const u32 buf_offset[2] = { VS3D_BUF0, VS3D_BUF1 };

static u64 now_ns(void) { return ktime_to_ns(ktime_get()); }
static u32 rd32(struct vs3d *d, u32 reg) { return readl(d->mm + reg); }
static void wr32(struct vs3d *d, u32 reg, u32 v) { writel(v, d->mm + reg); }

static u32 status(struct vs3d *d)
{
	d->stats.status_reads++;
	return rd32(d, SUBSYS);
}

static u32 pitch(const struct vs3d *d) { return VS3D_PITCH + 4 * d->wide.margin; }

/* Shows a buffer from the next retrace on. */
static void show(struct vs3d *d, u32 i, u32 step)
{
	const struct vs3d_motion *m = &d->motion[i];

	if (d->wide.margin || d->wide.hud || d->wide.zoom)
		vs3d_mode_view(d->mm, &d->wide, buf_offset[i], m->pan + (s32)step * m->pan_step,
			       m->zoom + (s32)step * m->zoom_step);
	else
		vs3d_mode_flip(buf_offset[i]);
}

static void set_enables(struct vs3d *d, u32 en)
{
	u32 st;

	if (!d->have_irq)
		return;
	en |= d->clock ? EN_VSY : 0;
	st = (en & EN_3DD ? ST_3DD : 0) | (en & EN_CDD ? ST_CDD : 0) | (en & EN_VSY ? ST_VSY : 0);
	/* Forget old events of a source that is switched on; the caller re-checks the state. */
	wr32(d, SUBSYS, S3D_ENABLE | en | (st & ~d->enabled_status));
	d->enables = en;
	d->enabled_status = st;
}

static bool engine_quiet(struct vs3d *d)
{
	u32 st;

	if (rd32(d, CDMA_READ) >> 2 != d->ring.wr)
		return false;
	st = status(d);
	return ST_SLOTS(st) == 16 && (st & ST_IDLE);
}

static struct frame *oldest(struct vs3d *d)
{
	struct frame *f = NULL;
	int i;

	for (i = 0; i < 2; i++)
		if (d->frame[i].state >= F_HELD &&
		    (!f || (s32)(d->frame[i].fence - f->fence) < 0))
			f = &d->frame[i];
	return f;
}

/* When the address of the waiting frame may be written: 0 now, otherwise ns to wait. Before the
 * retrace that is too early for the pace the answer is "after that retrace". */
static s64 flip_delay(struct vs3d *d)
{
	s64 age = now_ns() - d->vblank_at;
	s64 last = PERIOD_NS - (d->have_irq ? FLIP_BEFORE_NS : FLIP_BEFORE_TIMER_NS);

	if (!d->vblank_at)
		return PERIOD_NS;
	if (age < FLIP_AFTER_NS)
		return FLIP_AFTER_NS - age;
	if (age > last || (s32)(d->vblank + 1 - d->shown - d->flip_pace) < 0)
		return max_t(s64, PERIOD_NS + FLIP_AFTER_NS - age, NSEC_PER_MSEC);
	return 0;
}

/* The card shows, or may still show, another buffer than the guest wants. */
static bool guest_busy(struct vs3d *d)
{
	return d->guest_ordered != d->guest_shown;
}

/* The picture on the screen moves, and its next position is not written yet. */
static bool view_wanted(struct vs3d *d)
{
	u32 i = d->flip_fence ? !d->front : d->front, next = d->vblank + 1;

	return d->clock && d->vblank_at && !d->flip_at && d->view_for != next &&
	       (d->motion[i].pan_step || d->motion[i].zoom_step) && next - d->motion_from[i] <= VS3D_MAX_PACE;
}

/* ns until the address may be written for the next retrace, or for the one after it */
static s64 view_delay(struct vs3d *d)
{
	s64 age = now_ns() - d->vblank_at;

	if (age < FLIP_AFTER_NS)
		return FLIP_AFTER_NS - age;
	if (age > PERIOD_NS - (d->have_irq ? FLIP_BEFORE_NS : FLIP_BEFORE_TIMER_NS))
		return max_t(s64, PERIOD_NS + FLIP_AFTER_NS - age, NSEC_PER_MSEC);
	return 0;
}

static void try_view(struct vs3d *d)
{
	u32 i = d->flip_fence ? !d->front : d->front;

	if (!view_wanted(d) || view_delay(d))
		return;
	d->view_for = d->vblank + 1;
	d->stats.views++;
	show(d, i, d->view_for - d->motion_from[i]);
}

static ktime_t timer_period(struct vs3d *d)
{
	struct frame *f = d->active;
	bool view = view_wanted(d);
	s64 flip = d->flip_fence && !d->flip_at ? flip_delay(d) : LLONG_MAX;

	if (d->clock && !d->have_irq)	/* also while a frame draws, or retraces are seen late */
		return ktime_set(0, NSEC_PER_MSEC);
	if (view)
		flip = min(flip, view_delay(d));
	if (flip != LLONG_MAX)
		return ktime_set(0, clamp_t(s64, flip, 50000, 10 * NSEC_PER_MSEC));
	if (d->flip_fence || d->guest_written != d->guest_shown)	/* the interrupt comes first, unless it gets lost */
		return ktime_set(0, 25 * NSEC_PER_MSEC);
	if (f && (f->flags & VS3D_SUBMIT_DMA) && f->pos < f->n)
		return ktime_set(0, NSEC_PER_MSEC);
	if (f && (d->guest || f->tail < f->n))	/* a frame may end with a blit, for which no interrupt comes */
		return ktime_set(0, NSEC_PER_MSEC);
	if (f && (f->flags & VS3D_SUBMIT_IRQ))
		return ktime_set(0, 10 * NSEC_PER_MSEC);
	return ktime_set(0, 100 * NSEC_PER_MSEC);
}

static void arm_timer(struct vs3d *d)
{
	/* A callback that has not decided yet (timer_on) sees the new state and restarts. */
	if (d->in_timer || (d->timer_on && hrtimer_try_to_cancel(&d->timer) < 0))
		return;
	hrtimer_start(&d->timer, timer_period(d), HRTIMER_MODE_REL);
	d->timer_on = true;
}

static void try_flip(struct vs3d *d)
{
	if (!d->flip_fence || d->flip_at)
		return;
	/* With a very slow timer the window may never be met. A frame must not wait forever. */
	if (flip_delay(d) && now_ns() - d->flip_since < (d->flip_pace + 4) * (u64)PERIOD_NS)
		return;
	show(d, d->front, 0);
	d->flip_at = now_ns();
}

/* The display has ended: an address written well before that is in use from now on. */
static void vblank(struct vs3d *d)
{
	u64 t = now_ns();
	u32 n = 1;

	if (d->vblank_at)	/* count also those that nobody saw */
		n = max_t(u32, 1, div_u64(t - d->vblank_at + PERIOD_NS / 2, PERIOD_NS));
	d->vblank += n;
	d->vblank_at = t;
	if (d->guest_written != d->guest_shown && t - d->guest_flip_at >= FLIP_BEFORE_NS / 2) {
		d->guest_shown = d->guest_written;
		if (d->pal_with_write)
			vs3d_mode_palette(d->pal_written.rgb, d->pal_card.rgb, !d->pal_known);
		d->pal_known |= d->pal_with_write;
		d->pal_with_write = false;
		wake_up_all(&d->wq);
	}
	if (d->flip_at && t - d->flip_at >= FLIP_BEFORE_NS / 2) {
		struct vs3d_wait *h = &d->hist[d->flip_fence & 7];

		if (h->fence == d->flip_fence) {
			h->t_shown = t;
			h->vblank = d->vblank;
		}
		d->shown = d->vblank;
		d->motion_from[d->front] = d->vblank;
		d->flip_fence = 0;
		d->flip_at = 0;
		wake_up_all(&d->wq);
	}
}

/* Without the interrupt, and in case one gets lost. */
static void poll_vblank(struct vs3d *d)
{
	if (!d->clock)
		return;
	if (!d->have_irq && (rd32(d, SUBSYS) & ST_VSY)) {
		wr32(d, SUBSYS, S3D_ENABLE | ST_VSY);
		vblank(d);
	} else if ((d->flip_fence && now_ns() - max3(d->vblank_at, d->flip_at, d->clock_at) > VBLANK_LOST_NS) ||
		   (d->guest_written != d->guest_shown && now_ns() - d->guest_flip_at > VBLANK_LOST_NS)) {
		d->stats.vblanks_lost++;
		vblank(d);
	}
}

/* Selects the buffer that the guest has ordered, but never one that is still being drawn. */
static void try_guest_flip(struct vs3d *d)
{
	if (d->guest_written == d->guest_ordered || (s32)(d->done_fence - d->guest_fence) < 0)
		return;
	poll_vblank(d);		/* an old one must not count */
	vs3d_mode_flip(d->guest_start);
	d->guest_flip_at = now_ns();
	d->guest_written = d->guest_ordered;
	if (d->pal_with_order) {
		d->pal_written = d->pal_ordered;
		d->pal_with_order = false;
		d->pal_with_write = true;
	}
	wake_up_all(&d->wq);
}

static void start_clock(struct vs3d *d)
{
	if (d->clock)
		return;
	d->clock = true;
	d->vblank = d->shown + VS3D_MAX_PACE;	/* the first frame need not wait for its pace */
	d->vblank_at = 0;
	d->clock_at = now_ns();
	if (d->have_irq)
		set_enables(d, d->enables);
	else
		wr32(d, SUBSYS, S3D_ENABLE | ST_VSY);
}

static void stop_clock(struct vs3d *d)
{
	d->clock = false;
	d->guest_written = d->guest_shown = d->guest_ordered;
	d->flip_fence = 0;
	d->flip_at = 0;
}

static u32 *put_ops(struct vs3d *d, struct frame *f, u32 *p, u32 flags)
{
	u32 i;

	for (i = 0; i < f->ops; i++)
		if ((f->op[i].flags & VS3D_OP_AFTER) == flags)
			p = vs3d_op_write(p, &f->op[i], buf_offset[d->front], buf_offset[!d->front], pitch(d));
	return p;
}

/* Only now it is known which buffer is the frame before. */
static void start(struct vs3d *d, struct frame *f)
{
	u32 back = !d->front, *p = put_ops(d, f, f->cmd, 0);

	/* The blits left other values in the registers of the triangles, and autoexecute on. */
	*p++ = PKT(BLT_CMD_SET, 2);
	*p++ = BLT_NOP;
	*p++ = 0;
	*p++ = PKT(Z_BASE, 6);
	*p++ = 0;
	*p++ = buf_offset[back];
	*p++ = VS3D_WIDTH + 2 * d->wide.margin - 1;
	*p++ = VS3D_HEIGHT - d->wide.hud - 1;
	*p++ = pitch(d) << 16 | 2 << VS3D_TEX_LOG2;
	*p++ = pitch(d);
	*p++ = PKT(CMD_SET, 3);
	*p++ = CMD_NOP;
	*p++ = 0;
	*p++ = 0;
	put_ops(d, f, f->cmd + f->tail, VS3D_OP_AFTER);
	f->state = F_ACTIVE;
	f->pos = d->guest ? f->head : 0;	/* a guest sets everything itself */
	f->given = false;
	d->active = f;
	d->buf_fence[back] = f->fence;
	d->motion[back] = f->motion;
	d->progress_at = jiffies;
	d->hist[f->fence & 7].t_start = now_ns();
	arm_timer(d);
}

static void released(struct vs3d *d, struct frame *f)
{
	f->given = true;
	d->hist[f->fence & 7].t_released = now_ns();
	/* The engine is "done" after every triangle that it finishes early, so with DMA this
	 * interrupt waits until the ring is empty; see kick(). */
	if (!(f->flags & VS3D_SUBMIT_IRQ))
		set_enables(d, 0);
	else
		set_enables(d, f->flags & VS3D_SUBMIT_DMA ? EN_CDD : EN_3DD);
}

static void refill(struct vs3d *d, struct frame *f)
{
	u64 t = now_ns();
	u32 rd = rd32(d, CDMA_READ) >> 2, pos;

	if (f->pos && f->pos != f->tail && rd == d->ring.wr)
		d->stats.ring_empty++;
	pos = vs3d_ring_fill(&d->ring, rd, f->cmd, f->pos, f->pos < f->tail ? f->tail : f->n,
			   d->have_irq ? REFILL_DW : RING_DW);	/* the timer comes too seldom */
	if (pos != f->pos) {
		f->pos = pos;
		wmb();
		wr32(d, CDMA_WRITE, d->ring.wr << 2 | CDMA_WPU);
		if (pos == f->n)
			released(d, f);
		else if (!(d->enables & EN_CDD))
			set_enables(d, EN_CDD);
	}
	d->stats.refill_ns += now_ns() - t;
}

static void finish(struct vs3d *d, struct frame *f, int by)
{
	struct vs3d_wait *h = &d->hist[f->fence & 7];

	h->t_done = now_ns();
	h->done_by = by;
	if (!d->guest) {
		d->front = !d->front;
		if (f->flags & VS3D_SUBMIT_CLOCK) {
			d->flip_fence = f->fence;
			d->flip_pace = f->pace;
			d->flip_since = now_ns();
			d->flip_at = 0;
		} else {
			show(d, d->front, 0);
		}
	}
	d->done_fence = f->fence;
	d->active = NULL;
	f->state = F_FREE;
	set_enables(d, 0);
	if (d->flip_fence) {
		try_flip(d);
		arm_timer(d);
	}
	d->stats.frames++;
	if (by == VS3D_BY_IRQ)
		d->stats.done_irq++;
	else if (by == VS3D_BY_TIMER)
		d->stats.done_timer++;
	else
		d->stats.done_poll++;
	wake_up_all(&d->wq);
}

/* Moves everything forward that can move. Called with d->lock held. */
static void kick(struct vs3d *d, int by)
{
	if (!d->dead) {
		poll_vblank(d);
		try_flip(d);
		try_view(d);
	}
	for (;;) {
		struct frame *f = d->active;

		if (d->dead)
			return;
		try_guest_flip(d);
		if (!f) {
			f = oldest(d);
			if (!f || f->state != F_READY || d->closing)
				return;
			if (d->flip_fence || (s32)(f->after_flip - d->guest_shown) > 0)
				return;		/* its buffer is still on the screen */
			start(d, f);
		}
		if ((f->flags & VS3D_SUBMIT_DMA) && f->pos < f->n) {
			/* 86Box 6.0 starts a blit while other threads still draw the triangles before
			 * it, and a real card was not tested: the last blits wait for the engine. */
			if (f->pos == f->tail) {
				if ((d->enables & EN_CDD) && rd32(d, CDMA_READ) >> 2 == d->ring.wr)
					set_enables(d, EN_3DD);
				if (!engine_quiet(d) || !engine_quiet(d))
					return;
			}
			refill(d, f);
		}
		if (!f->given)
			return;
		if ((d->enables & EN_CDD) && rd32(d, CDMA_READ) >> 2 == d->ring.wr)
			set_enables(d, EN_3DD);
		if (!engine_quiet(d) || !engine_quiet(d))
			return;
		finish(d, f, by);
		if (guest_busy(d))
			arm_timer(d);
	}
}

static void dma_off(struct vs3d *d)
{
	wr32(d, CDMA_ENABLE, 0);
	d->ring.wr = 0;
}

/* Returns false if the card may still read system memory. */
static bool bus_master_off(struct vs3d *d)
{
	u16 cmd;

	pci_clear_master(d->pdev);
	pci_read_config_word(d->pdev, PCI_COMMAND, &cmd);
	return !(cmd & PCI_COMMAND_MASTER);
}

static void engine_reset(struct vs3d *d, const char *why)
{
	struct frame *f = d->active;
	int i;

	dev_err(&d->pdev->dev,
		"%s: reset. fence %u, %u of %u dwords given, ring read %#x write %#x, status %#x\n",
		why, f ? f->fence : 0, f ? f->pos : 0, f ? f->n : 0,
		rd32(d, CDMA_READ), d->ring.wr << 2, rd32(d, SUBSYS));
	if (f && f->pos) {
		const u32 *c = f->cmd;
		u32 p = 0;

		while (p + PKT_LEN(c[p]) + 1 < f->pos)
			p += PKT_LEN(c[p]) + 1;
		dev_err(&d->pdev->dev, "last packet: dword %d, register %#x, %u values, first %#x\n",
			p - f->head, PKT_REG(c[p]), PKT_LEN(c[p]), c[p + 1]);
	}
	stop_clock(d);
	set_enables(d, 0);
	dma_off(d);
	bus_master_off(d);
	wr32(d, SUBSYS, S3D_RESET | ST_ALL);
	udelay(10);
	wr32(d, SUBSYS, S3D_ENABLE | ST_ALL);
	d->bad_from = d->done_fence + 1;
	d->bad_to = d->last_fence;
	d->active = NULL;
	for (i = 0; i < 2; i++)
		if (d->frame[i].state >= F_HELD)
			d->frame[i].state = F_FREE;
	d->dead = true;
	d->stats.resets++;
	wake_up_all(&d->wq);
}

static void watchdog(struct vs3d *d)
{
	u32 p[4];

	if (!d->active || d->dead)
		return;
	p[0] = rd32(d, CDMA_READ);
	p[1] = ST_SLOTS(status(d));
	p[2] = d->active->pos;
	p[3] = d->active->fence;
	if (memcmp(p, d->progress, sizeof(p))) {
		memcpy(d->progress, p, sizeof(p));
		d->progress_at = jiffies;
	} else if (time_after(jiffies, d->progress_at + WATCHDOG)) {
		engine_reset(d, "engine makes no progress");
	}
}

static enum hrtimer_restart timer_fn(struct hrtimer *t)
{
	struct vs3d *d = container_of(t, struct vs3d, timer);
	enum hrtimer_restart ret = HRTIMER_NORESTART;
	unsigned long flags;

	spin_lock_irqsave(&d->lock, flags);
	d->in_timer = true;
	kick(d, VS3D_BY_TIMER);
	watchdog(d);
	d->in_timer = false;
	if ((d->active || d->flip_fence || guest_busy(d) || view_wanted(d)) && !d->closing && !d->dead) {
		/* not hrtimer_forward(): without high resolution it adds a whole tick */
		hrtimer_set_expires(t, ktime_add(ktime_get(), timer_period(d)));
		ret = HRTIMER_RESTART;
	} else {
		d->timer_on = false;
	}
	spin_unlock_irqrestore(&d->lock, flags);
	return ret;
}

static irqreturn_t irq_fn(int irq, void *arg)
{
	struct vs3d *d = arg;
	u32 st;

	spin_lock(&d->lock);
	if (!d->enabled_status || !(st = rd32(d, SUBSYS) & d->enabled_status)) {
		spin_unlock(&d->lock);
		return IRQ_NONE;
	}
	wr32(d, SUBSYS, S3D_ENABLE | d->enables | st);
	d->stats.interrupts++;
	if (st & ST_VSY)
		vblank(d);
	kick(d, VS3D_BY_IRQ);
	if ((st & ST_VSY) && view_wanted(d) && !d->closing && !d->dead)
		arm_timer(d);
	spin_unlock(&d->lock);
	return IRQ_HANDLED;
}

/* 1 done, 0 not yet, -EIO lost in a reset, -EINVAL never submitted */
static int fence_state(struct vs3d *d, u32 fence)
{
	if (!fence || (s32)(fence - d->last_fence) > 0)
		return -EINVAL;
	if (d->bad_from && (s32)(fence - d->bad_from) >= 0 && (s32)(fence - d->bad_to) <= 0)
		return -EIO;
	return (s32)(fence - d->done_fence) <= 0;
}

static int poll_kick(struct vs3d *d)
{
	unsigned long flags;

	spin_lock_irqsave(&d->lock, flags);
	kick(d, VS3D_BY_POLL);
	watchdog(d);
	spin_unlock_irqrestore(&d->lock, flags);
	return 1;
}

static int wait_fence(struct vs3d *d, u32 fence, bool irq, unsigned timeout_ms)
{
	unsigned long end = jiffies + msecs_to_jiffies(timeout_ms);
	u64 t = now_ns();
	int ret;

	if (irq) {
		long left = wait_event_interruptible_timeout(d->wq, fence_state(d, fence),
							     msecs_to_jiffies(timeout_ms));
		ret = left < 0 ? left : fence_state(d, fence);
	} else {
		while (!(ret = fence_state(d, fence))) {
			poll_kick(d);
			if (signal_pending(current)) {
				ret = -ERESTARTSYS;
				break;
			}
			if (time_after(jiffies, end))
				break;
			cond_resched();
		}
	}
	d->stats.wait_ns += now_ns() - t;
	return ret < 0 ? ret : ret ? 0 : -ETIMEDOUT;
}

static int have_free(struct vs3d *d)
{
	return d->dead || d->frame[0].state == F_FREE || d->frame[1].state == F_FREE;
}

/* Paced submission: bursts of the reported free slots, one status read per burst. */
static int feed_paced(struct vs3d *d, struct frame *f)
{
	struct vs3d_shadow shadow = { { 0 } };	/* the frame before may have been anybody's */
	const char *why = "S3d FIFO stays full";
	u32 slots = 0, skipped = 0, st;
	u64 t = now_ns();

	while (f->pos < f->n) {
		u32 h = f->cmd[f->pos++], reg = PKT_REG(h), len = PKT_LEN(h);

		for (; len; len--, reg += 4) {
			if ((f->flags & VS3D_SUBMIT_DELTA) &&
			    !vs3d_shadow_write(&shadow, reg, f->cmd[f->pos])) {
				f->pos++;
				skipped++;
				continue;
			}
			while (!slots) {
				st = status(d);
				if (vs3d_bad_status(st)) {
					why = "the card gives no valid status";
					goto hung;
				}
				slots = ST_SLOTS(st);
				if (!slots && time_after(jiffies, d->progress_at + WATCHDOG))
					goto hung;
				if (slots)
					d->progress_at = jiffies;
			}
			slots--;
			wr32(d, reg, f->cmd[f->pos++]);
			if (reg == TY01_Y12 && (f->flags & VS3D_SUBMIT_SYNC)) {
				do {
					st = status(d);
					if (time_after(jiffies, d->progress_at + WATCHDOG))
						goto hung;
				} while (ST_SLOTS(st) != 16 || !(st & ST_IDLE));
				d->progress_at = jiffies;
			}
		}
		if (d->dead)
			return -EIO;
		cond_resched();
	}
	d->stats.paced_ns += now_ns() - t;
	d->stats.reg_skipped += skipped;
	spin_lock_irq(&d->lock);
	if (!d->dead) {
		released(d, f);
		kick(d, VS3D_BY_POLL);
	}
	spin_unlock_irq(&d->lock);
	return d->dead ? -EIO : 0;
hung:
	spin_lock_irq(&d->lock);
	if (!d->dead)
		engine_reset(d, why);
	spin_unlock_irq(&d->lock);
	return -EIO;
}

static void wait_retrace(void)
{
	unsigned long end = jiffies + HZ / 10;

	while (vs3d_mode_in_retrace() && time_before(jiffies, end))
		cond_resched();
	while (!vs3d_mode_in_retrace() && time_before(jiffies, end))
		cond_resched();
}

static void forget_ops(struct vs3d *d)
{
	d->next_ops = d->next_after = 0;
	d->next_textures = 0;
}

static int do_submit(struct vs3d *d, struct vs3d_submit *s)
{
	u64 t = now_ns(), t0;
	struct vs3d_check c;
	struct vs3d_wait *h;
	struct frame *f;
	u32 n = s->bytes / 4;
	unsigned long end;
	long left;
	int ret = 0;

	if ((s->bytes & 3) || (s->flags & ~127u) ||
	    ((s->flags & VS3D_SUBMIT_DELTA) && ((s->flags & VS3D_SUBMIT_DMA) || d->guest)) ||
	    ((s->flags & VS3D_SUBMIT_CLOCK) &&
	     (!(s->flags & VS3D_SUBMIT_DMA) || d->guest || !s->pace || s->pace > VS3D_MAX_PACE)) ||
	    (!(s->flags & VS3D_SUBMIT_DMA) && (s->flags & VS3D_SUBMIT_HOLD)) ||
	    ((s->flags & VS3D_SUBMIT_DMA) && (s->flags & VS3D_SUBMIT_SYNC)))
		return -EINVAL;
	if (s->bytes > VS3D_MAX_CMD_BYTES)
		return -E2BIG;
	if (d->dead)
		return -EIO;
	if (!d->mode_set)
		return -ENXIO;

	/* Wait for a queue entry; paced frames also wait until the card is free. */
	t0 = now_ns();
	left = msecs_to_jiffies(s->timeout_ms);
	end = jiffies + left;
	while (!ret && !have_free(d)) {
		mutex_unlock(&d->ioctl);
		left = wait_event_interruptible_timeout(d->wq, have_free(d), left);
		mutex_lock(&d->ioctl);
		/* Another thread may have taken the entry: go on with the time that is left. */
		if (left < 0)
			ret = left;
		else if (!left && !have_free(d))
			ret = -ETIMEDOUT;
	}
	d->stats.wait_ns += now_ns() - t0;
	/* Without the lock, so that another thread can RELEASE the frame this one waits for. */
	while (!ret && !(s->flags & VS3D_SUBMIT_DMA) && !d->dead &&
	       (d->last_fence != d->done_fence || d->flip_fence || guest_busy(d))) {
		u32 fence = d->last_fence;

		left = end - jiffies;
		if (left <= 0) {
			ret = -ETIMEDOUT;
			break;
		}
		if (fence == d->done_fence) {	/* complete, but its buffer is not on the screen */
			ret = wait_event_interruptible_timeout(d->wq, !d->flip_fence && !guest_busy(d), left);
			ret = ret < 0 ? ret : 0;
			continue;
		}
		mutex_unlock(&d->ioctl);
		ret = wait_fence(d, fence, s->flags & VS3D_SUBMIT_IRQ, jiffies_to_msecs(left));
		mutex_lock(&d->ioctl);
		if (ret == -EIO && !d->dead)	/* that frame was thrown away: no obstacle */
			ret = 0;
	}
	if (ret)
		return ret;
	if (d->dead)
		return -EIO;
	if (!d->mode_set)		/* RESTORE_MODE ran during the wait */
		return -ENXIO;
	if (d->guest && !n)		/* no prologue either: nothing would ever complete */
		return -EINVAL;

	f = d->frame[0].state == F_FREE ? &d->frame[0] : &d->frame[1];
	if (f->state != F_FREE)
		return -ETIMEDOUT;
	/* Paced frames end with the interrupt of the last triangle, which would be too early. */
	if (d->next_after && !(s->flags & VS3D_SUBMIT_DMA))
		return -EINVAL;
	f->head = PROLOGUE_DW + (d->next_ops - d->next_after) * VS3D_OP_DW;
	if (copy_from_user(f->cmd + f->head, (void __user *)(unsigned long)s->cmds, s->bytes))
		return -EFAULT;
	if (d->guest ? vs3d_validate_guest(f->cmd + f->head, n, &c) :
		       vs3d_validate(f->cmd + f->head, n, &c)) {
		s->err_code = c.code;
		s->err_dword = c.dword;
		s->err_reg = c.reg;
		s->err_value = c.value;
		s->err_min = c.min;
		s->err_max = c.max;
		return -EINVAL;
	}

	spin_lock_irq(&d->lock);
	if ((s->flags & VS3D_SUBMIT_DMA) && d->last_fence && !d->active)
		d->stats.late_copies++;
	if (!++d->last_fence)
		d->last_fence = 1;
	s->fence = f->fence = d->last_fence;
	f->flags = s->flags;
	f->pace = s->pace;
	f->motion = d->next_motion;
	memset(&d->next_motion, 0, sizeof(d->next_motion));
	/* The guest saw its own retrace, not the one of the monitor, and may already clear the
	 * buffer that is still on the screen. The commands wait for that, the program does not. */
	f->after_flip = d->guest_ordered;
	if (s->flags & VS3D_SUBMIT_CLOCK)
		start_clock(d);
	f->tail = f->head + n;
	f->n = f->tail + d->next_after * VS3D_OP_DW;
	f->pos = 0;
	f->textures = c.textures | d->next_textures;
	f->ops = d->next_ops;
	memcpy(f->op, d->next_op, d->next_ops * sizeof(f->op[0]));
	forget_ops(d);
	d->stats.cmd_bytes += s->bytes;
	h = &d->hist[f->fence & 7];
	memset(h, 0, sizeof(*h));
	h->fence = f->fence;
	h->flags = s->flags;
	h->t_submit = t;
	h->t_queued = now_ns();
	if (s->flags & VS3D_SUBMIT_DMA) {
		f->state = s->flags & VS3D_SUBMIT_HOLD ? F_HELD : F_READY;
		kick(d, VS3D_BY_POLL);
	} else {
		start(d, f);
	}
	spin_unlock_irq(&d->lock);
	return s->flags & VS3D_SUBMIT_DMA ? 0 : feed_paced(d, f);
}

static bool flip_room(struct vs3d *d)
{
	return d->dead || d->guest_written == d->guest_ordered;
}

/* The guest wants to show another buffer. Everything it has submitted so far belongs to it. */
static int do_guest_flip(struct vs3d *d, u32 start)
{
	long left;

	if (!d->mode_set || !d->guest)
		return -ENXIO;
	if (start >= VS3D_VRAM_BYTES)
		return -EINVAL;
	/* The watchdog ends a hung engine earlier than this. */
	left = wait_event_interruptible_timeout(d->wq, flip_room(d), 10 * HZ);
	if (left < 0)
		return left;
	if (!flip_room(d))
		return -ETIMEDOUT;
	if (d->dead)
		return -EIO;
	spin_lock_irq(&d->lock);
	start_clock(d);
	d->guest_start = start;
	d->guest_fence = d->last_fence;
	d->guest_ordered++;
	if (d->pal_given) {
		d->pal_ordered = d->pal_next;
		d->pal_given = false;
		d->pal_with_order = true;
	}
	kick(d, VS3D_BY_POLL);
	arm_timer(d);
	spin_unlock_irq(&d->lock);
	return 0;
}

static int do_release(struct vs3d *d, u32 fence)
{
	int i, ret = -EINVAL;

	spin_lock_irq(&d->lock);
	if (d->dead)
		ret = -EIO;
	for (i = 0; i < 2; i++)
		if (d->frame[i].state == F_HELD && d->frame[i].fence == fence) {
			d->frame[i].state = F_READY;
			kick(d, VS3D_BY_POLL);
			ret = 0;
		}
	spin_unlock_irq(&d->lock);
	return ret;
}

static int do_wait(struct vs3d *d, struct vs3d_wait *w)
{
	u32 fence = w->fence;
	int ret = wait_fence(d, fence, w->flags & VS3D_WAIT_IRQ, w->timeout_ms);

	if (ret)
		return ret;
	spin_lock_irq(&d->lock);
	if (d->hist[fence & 7].fence == fence)
		*w = d->hist[fence & 7];
	spin_unlock_irq(&d->lock);
	if (w->flags & VS3D_SUBMIT_VSYNC)
		wait_retrace();
	return 0;
}

static int do_upload(struct vs3d *d, struct vs3d_upload *u)
{
	void __iomem *dst;
	bool used = false;
	u32 st;
	int i;

	if (u->slot >= VS3D_TEX_SLOTS)
		return -EINVAL;
	if (d->dead)
		return -EIO;
	if (!d->mode_set || d->guest)
		return -ENXIO;
	/* No frame can start using the slot during the copy: SUBMIT and RELEASE need d->ioctl,
	 * and frames that are already queued without a hold count as using it. */
	spin_lock_irq(&d->lock);
	for (i = 0; i < 2; i++)
		if (d->frame[i].state >= F_READY && (d->frame[i].textures >> u->slot & 1))
			used = true;
	spin_unlock_irq(&d->lock);
	if (used)
		return -EBUSY;
	dst = d->vram + VS3D_TEX_BASE + u->slot * VS3D_TEX_BYTES;
	st = status(d);
	u->busy = !(st & ST_IDLE);
	if (copy_from_user((void __force *)dst, (void __user *)(unsigned long)u->data,
			   VS3D_TEX_BYTES))
		return -EFAULT;
	/* A read is held until the command FIFO is empty (sec. 15.3), so S3d commands given
	 * from now on see the whole texture. */
	readl(dst);
	st = status(d);
	u->busy |= !(st & ST_IDLE) << 1;
	return 0;
}

static int do_readback(struct vs3d *d, struct vs3d_readback *r)
{
	void __user *to = (void __user *)(unsigned long)r->data;
	int i, y, ret, moving = VS3D_HEIGHT - (d->wide.zoom ? 0 : d->wide.hud);
	u32 at;

	if (!d->mode_set)
		return -ENXIO;
	if (!r->fence) {
		if (d->active || oldest(d))
			return -EBUSY;
		return copy_to_user(to, (void __force *)d->vram, VS3D_VRAM_BYTES) ? -EFAULT : 0;
	}
	if (d->guest)
		return -ENXIO;
	ret = wait_fence(d, r->fence, true, 5000);
	if (ret)
		return ret;
	for (i = 0; i < 2; i++) {
		if (d->buf_fence[i] != r->fence)
			continue;
		for (y = 0; y < VS3D_HEIGHT; y++) {	/* fixed lines of the CRTC: from address 0 */
			at = y < moving ? buf_offset[i] + y * pitch(d) + 2 * d->wide.margin : (y - moving) * pitch(d);
			if (copy_to_user(to + y * VS3D_PITCH, (void __force *)(d->vram + at), VS3D_PITCH))
				return -EFAULT;
		}
		if (d->buf_fence[i] == r->fence)
			return 0;
	}
	return -ESTALE;		/* a later frame was drawn over it */
}

/* Card quiet, no interrupts, no timer, no DMA. Afterwards system memory may be freed if the
 * return value is true. */
static bool quiesce(struct vs3d *d)
{
	unsigned long end = jiffies + WATCHDOG;
	bool off;

	spin_lock_irq(&d->lock);
	d->closing = true;
	spin_unlock_irq(&d->lock);
	while (d->active && !d->dead && time_before(jiffies, end)) {
		poll_kick(d);
		schedule_timeout_uninterruptible(1);
	}
	spin_lock_irq(&d->lock);
	if (d->active && !d->dead)
		engine_reset(d, "client left while the engine was busy");
	stop_clock(d);
	set_enables(d, 0);
	spin_unlock_irq(&d->lock);
	if (d->have_irq)
		synchronize_irq(d->pdev->irq);
	hrtimer_cancel(&d->timer);
	dma_off(d);
	off = bus_master_off(d);
	spin_lock_irq(&d->lock);
	d->timer_on = false;
	d->frame[0].state = d->frame[1].state = F_FREE;
	if (d->last_fence != d->done_fence) {	/* held, queued or reset: never drawn */
		d->bad_from = d->done_fence + 1;
		d->bad_to = d->last_fence;
		d->done_fence = d->last_fence;
	}
	wake_up_all(&d->wq);
	spin_unlock_irq(&d->lock);
	return off;
}

/* Replaces the motion of the next frame, or of one that is waiting, drawn or on the screen. */
static int do_motion(struct vs3d *d, const struct vs3d_motion *m)
{
	const s32 value[] = { m->pan, m->pan_step, m->zoom, m->zoom_step };
	int i, ret = -EINVAL;

	if (!d->mode_set || d->guest)
		return -ENXIO;
	if (m->pad)
		return -EINVAL;
	for (i = 0; i < ARRAY_SIZE(value); i++)		/* not abs(): it leaves INT_MIN negative */
		if (value[i] < -256 * VS3D_WIDTH || value[i] > 256 * VS3D_WIDTH)
			return -EINVAL;
	if (!m->fence) {
		d->next_motion = *m;
		return 0;
	}
	spin_lock_irq(&d->lock);
	for (i = 0; i < 2; i++) {
		if (d->frame[i].state >= F_HELD && d->frame[i].fence == m->fence) {
			d->frame[i].motion = *m;
			ret = 0;
		}
		if (d->buf_fence[i] == m->fence) {
			d->motion[i] = *m;
			d->motion_from[i] = d->vblank + 1;
			d->view_for = d->vblank;	/* write the coming one again */
			ret = 0;
		}
	}
	if (!ret && !d->dead) {
		try_view(d);
		if (view_wanted(d))
			arm_timer(d);
	}
	spin_unlock_irq(&d->lock);
	return ret;
}

static int do_relate(struct vs3d *d, struct vs3d_relate *r)
{
	u32 i;

	r->bad = 0;
	if (!d->mode_set || d->guest)
		return -ENXIO;
	forget_ops(d);
	if (r->n > VS3D_MAX_OPS)
		return -E2BIG;
	if (copy_from_user(d->next_op, (void __user *)(unsigned long)r->ops, r->n * sizeof(d->next_op[0])))
		return -EFAULT;
	for (i = 0; i < r->n; i++) {
		if (vs3d_op_check(&d->next_op[i], VS3D_WIDTH + 2 * d->wide.margin,
				  VS3D_HEIGHT - d->wide.hud, &d->next_textures)) {
			forget_ops(d);
			r->bad = i;
			return -EINVAL;
		}
		d->next_after += d->next_op[i].flags & VS3D_OP_AFTER;
	}
	d->next_ops = r->n;
	return 0;
}

/* The lines at the bottom. They are in no picture that moves: at address 0, where the CRTC goes
 * on after the line compare, or in both buffers, under the primary stream only. */
static int do_hud(struct vs3d *d, const struct vs3d_hud *h)
{
	const u8 __user *from = (const u8 __user *)(unsigned long)h->data;
	u32 y, i, at;

	if (!d->mode_set || d->guest || !d->wide.hud)
		return -ENXIO;
	for (i = 0; i < 1 + d->wide.zoom; i++) {
		at = d->wide.zoom ? buf_offset[i] + (VS3D_HEIGHT - d->wide.hud) * pitch(d) + 2 * d->wide.margin : 0;
		for (y = 0; y < d->wide.hud; y++)
			if (copy_from_user((void __force *)(d->vram + at + y * pitch(d)), from + y * VS3D_PITCH,
					   VS3D_PITCH))
				return -EFAULT;
	}
	return 0;
}

/* guest and wide: NULL for the 320x240 mode of this driver. A guest keeps the video memory. */
static int do_set_mode(struct vs3d *d, const struct vs3d_guest *guest, const struct vs3d_wide *wide)
{
	int ret = guest ? vs3d_fb_guest_check(guest) : wide && vs3d_wide_check(wide) ? -EINVAL : 0;

	if (ret)
		return ret;
	quiesce(d);
	if (!d->mode_set && vs3d_fb_active())
		vs3d_fb_pause();
	else if (!d->mode_set && vs3d_mode_save(&d->text))
		return -ENOMEM;
	d->guest = guest;
	d->mode_set = true;
	if (guest) {
		vs3d_fb_guest(guest);
	} else {
		vs3d_mode_set();
		memset_io(d->vram, 0, VS3D_VRAM_BYTES);
		if (wide)
			vs3d_mode_wide(d->mm, wide);
	}
	readl(d->vram);

	spin_lock_irq(&d->lock);
	d->front = 0;
	memset(&d->wide, 0, sizeof(d->wide));
	if (wide)
		d->wide = *wide;
	memset(d->motion, 0, sizeof(d->motion));
	memset(&d->next_motion, 0, sizeof(d->next_motion));
	forget_ops(d);
	d->pal_given = d->pal_with_order = d->pal_with_write = d->pal_known = false;
	d->buf_fence[0] = d->buf_fence[1] = 0;
	if (!guest)
		show(d, 0, 0);
	wr32(d, SUBSYS, S3D_ENABLE | ST_ALL);
	d->enables = d->enabled_status = 0;
	pci_set_master(d->pdev);
	wr32(d, CDMA_ENABLE, 0);
	wr32(d, CDMA_BASE, (u32)d->ring_dma | CDMA_64K);
	wr32(d, CDMA_READ, 0);
	wr32(d, CDMA_WRITE, 0);
	d->ring.wr = 0;
	wr32(d, CDMA_ENABLE, 1);
	d->dead = d->closing = false;
	spin_unlock_irq(&d->lock);
	vs3d_mode_show();
	return 0;
}

static void restore_mode(struct vs3d *d)
{
	quiesce(d);
	if (d->mode_set && vs3d_fb_active())
		vs3d_fb_resume();
	else if (d->mode_set)
		vs3d_mode_restore(&d->text);
	d->mode_set = false;
}

static long vs3d_ioctl(struct file *file, unsigned cmd, unsigned long arg)
{
	struct vs3d *d = file->private_data;
	void __user *up = (void __user *)arg;
	union {
		struct vs3d_info info;
		struct vs3d_submit submit;
		struct vs3d_wait wait;
		struct vs3d_upload upload;
		struct vs3d_readback readback;
		struct vs3d_stats stats;
		struct vs3d_guest guest;
		struct vs3d_wide wide;
		struct vs3d_motion motion;
		struct vs3d_hud hud;
		struct vs3d_relate relate;
		u32 value;
	} a;
	int ret;

	if (cmd == VS3D_GUEST_PALETTE) {	/* only this ioctl uses pal_next while pal_given is false */
		mutex_lock(&d->ioctl);
		d->pal_given = false;
		ret = !d->mode_set || !d->guest ? -ENXIO : copy_from_user(&d->pal_next, up, sizeof(d->pal_next)) ? -EFAULT : 0;
		d->pal_given = !ret;
		mutex_unlock(&d->ioctl);
		return ret;
	}
	if (_IOC_TYPE(cmd) != '3' || _IOC_SIZE(cmd) > sizeof(a))
		return -ENOTTY;
	if ((_IOC_DIR(cmd) & _IOC_WRITE) && copy_from_user(&a, up, _IOC_SIZE(cmd)))
		return -EFAULT;

	if (cmd == VS3D_WAIT) {
		ret = do_wait(d, &a.wait);
		goto out;
	}
	if (mutex_lock_interruptible(&d->ioctl))
		return -ERESTARTSYS;
	switch (cmd) {
	case VS3D_GET_INFO:
		memset(&a.info, 0, sizeof(a.info));
		a.info.version = VS3D_VERSION;
		a.info.vram_bytes = VS3D_VRAM_BYTES;
		a.info.max_cmd_bytes = VS3D_MAX_CMD_BYTES;
		a.info.tex_slots = VS3D_TEX_SLOTS;
		a.info.chip_rev = d->pdev->revision;
		a.info.irq = d->have_irq ? d->pdev->irq : 0;
		ret = 0;
		break;
	case VS3D_SET_MODE:
		ret = do_set_mode(d, NULL, NULL);
		break;
	case VS3D_GUEST_MODE:
		ret = do_set_mode(d, &a.guest, NULL);
		break;
	case VS3D_WIDE_MODE:
		ret = do_set_mode(d, NULL, &a.wide);
		break;
	case VS3D_MOTION:
		ret = do_motion(d, &a.motion);
		break;
	case VS3D_RELATE:
		ret = do_relate(d, &a.relate);
		break;
	case VS3D_HUD:
		ret = do_hud(d, &a.hud);
		break;
	case VS3D_GUEST_FLIP:
		ret = do_guest_flip(d, a.value);
		break;
	case VS3D_RESTORE_MODE:
		restore_mode(d);
		ret = 0;
		break;
	case VS3D_SUBMIT:
		a.submit.err_code = a.submit.fence = 0;
		ret = do_submit(d, &a.submit);
		break;
	case VS3D_RELEASE:
		ret = do_release(d, a.value);
		break;
	case VS3D_UPLOAD:
		ret = do_upload(d, &a.upload);
		break;
	case VS3D_READBACK:
		ret = do_readback(d, &a.readback);
		break;
	case VS3D_GET_STATS:
		spin_lock_irq(&d->lock);
		a.stats = d->stats;
		memset(&d->stats, 0, sizeof(d->stats));
		spin_unlock_irq(&d->lock);
		ret = 0;
		break;
	case VS3D_TEST_STALL:
		ret = test_stall ? 0 : -EPERM;
		if (!ret)
			wr32(d, 0x85f0, a.value);
		break;
	default:
		ret = -ENOTTY;
	}
	mutex_unlock(&d->ioctl);
out:
	/* A rejected SUBMIT or RELATE also reports why, a failed one the fence that is lost. */
	if ((_IOC_DIR(cmd) & _IOC_READ) &&
	    (!ret || (cmd == VS3D_SUBMIT && (ret == -EINVAL || ret == -EIO)) ||
	     (cmd == VS3D_RELATE && ret == -EINVAL)) &&
	    copy_to_user(up, &a, _IOC_SIZE(cmd)))
		return -EFAULT;
	return ret;
}

static int vs3d_open(struct inode *inode, struct file *file)
{
	struct vs3d *d = dev;
	int ret = 0;

	mutex_lock(&d->ioctl);
	if (d->opened)
		ret = -EBUSY;
	else if (!(d->frame[0].cmd = vmalloc(MAX_FRAME_BYTES)) ||
		 !(d->frame[1].cmd = vmalloc(MAX_FRAME_BYTES))) {
		vfree(d->frame[0].cmd);
		d->frame[0].cmd = NULL;
		ret = -ENOMEM;
	} else {
		d->opened = true;
		d->dead = false;
		d->last_fence = d->done_fence = d->bad_from = 0;
		memset(&d->stats, 0, sizeof(d->stats));
		file->private_data = d;
	}
	mutex_unlock(&d->ioctl);
	return ret;
}

/* Last reference is gone, also when the client was killed. */
static int vs3d_close(struct inode *inode, struct file *file)
{
	struct vs3d *d = file->private_data;
	int i;

	mutex_lock(&d->ioctl);
	restore_mode(d);
	for (i = 0; i < 2; i++) {
		vfree(d->frame[i].cmd);
		d->frame[i].cmd = NULL;
	}
	d->opened = false;
	mutex_unlock(&d->ioctl);
	return 0;
}

/* Video memory for a guest. The mapping holds the file open, so no other program can use the
 * card while it exists. */
static int vs3d_mmap(struct file *file, struct vm_area_struct *vma)
{
	struct vs3d *d = file->private_data;
	unsigned long size = vma->vm_end - vma->vm_start;

	if (!d->mode_set || !d->guest)
		return -ENXIO;
	if (vma->vm_pgoff || size > VS3D_VRAM_BYTES)
		return -EINVAL;
	vma->vm_page_prot = pgprot_noncached(vma->vm_page_prot);
	return io_remap_pfn_range(vma, vma->vm_start, pci_resource_start(d->pdev, 0) >> PAGE_SHIFT,
				  size, vma->vm_page_prot);
}

static const struct file_operations fops = {
	.owner = THIS_MODULE,
	.open = vs3d_open,
	.release = vs3d_close,
	.unlocked_ioctl = vs3d_ioctl,
	.mmap = vs3d_mmap,
};

static struct miscdevice misc = {
	.minor = MISC_DYNAMIC_MINOR,
	.name = NAME,
	.fops = &fops,
	.mode = 0600,
};

static int __devinit vs3d_probe(struct pci_dev *pdev, const struct pci_device_id *id)
{
	struct vs3d *d;
	int ret;

	if (dev)
		return -EBUSY;
	d = kzalloc(sizeof(*d), GFP_KERNEL);
	if (!d)
		return -ENOMEM;
	d->pdev = pdev;
	mutex_init(&d->ioctl);
	spin_lock_init(&d->lock);
	init_waitqueue_head(&d->wq);
	hrtimer_init(&d->timer, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	d->timer.function = timer_fn;

	ret = pci_enable_device(pdev);
	if (ret) {
		dev_err(&pdev->dev, "cannot enable the PCI device (%d); check the BIOS setup\n", ret);
		goto err_free;
	}
	ret = pci_request_region(pdev, 0, NAME);
	if (ret) {
		dev_err(&pdev->dev, "BAR 0 is in use; unload s3fb or vesafb first (/proc/iomem)\n");
		goto err_disable;
	}
	ret = -ENOMEM;
	d->vram = ioremap(pci_resource_start(pdev, 0), VS3D_VRAM_BYTES);
	d->mm = ioremap(pci_resource_start(pdev, 0) + MM_OFFSET, 0x10000);
	if (!d->vram || !d->mm) {
		dev_err(&pdev->dev, "cannot map BAR 0; boot with a larger vmalloc=\n");
		goto err_unmap;
	}
	d->ring.size = RING_DW;
	d->ring.mem = dma_alloc_coherent(&pdev->dev, RING_BYTES, &d->ring_dma, GFP_KERNEL);
	if (!d->ring.mem || (d->ring_dma & (RING_BYTES - 1))) {
		dev_err(&pdev->dev, "no aligned 64 KiB for the DMA ring; load the module earlier\n");
		goto err_ring;
	}
	if (no_irq || !pdev->irq || request_irq(pdev->irq, irq_fn, IRQF_SHARED, NAME, d))
		dev_warn(&pdev->dev,
			 "no interrupt (IRQ %d); wait=irq falls back to a timer. Enable \"Assign IRQ for VGA\" in the BIOS\n",
			 pdev->irq);
	else
		d->have_irq = true;
	dev = d;
	ret = misc_register(&misc);
	if (ret) {
		dev_err(&pdev->dev, "cannot create /dev/" NAME " (%d)\n", ret);
		goto err_irq;
	}
	pci_set_drvdata(pdev, d);
	if (vs3d_fb_init(pdev, d->vram))
		dev_err(&pdev->dev, "no framebuffer; 3D works without it\n");
	dev_info(&pdev->dev, "S3 ViRGE rev %#x, BAR 0 at %#llx, IRQ %d\n", pdev->revision,
		 (unsigned long long)pci_resource_start(pdev, 0), d->have_irq ? pdev->irq : 0);
	return 0;

err_irq:
	dev = NULL;
	if (d->have_irq)
		free_irq(pdev->irq, d);
err_ring:
	if (d->ring.mem)
		dma_free_coherent(&pdev->dev, RING_BYTES, d->ring.mem, d->ring_dma);
err_unmap:
	if (d->mm)
		iounmap(d->mm);
	if (d->vram)
		iounmap(d->vram);
	pci_release_region(pdev, 0);
err_disable:
	pci_disable_device(pdev);
err_free:
	kfree(d);
	return ret;
}

static void __devexit vs3d_remove(struct pci_dev *pdev)
{
	struct vs3d *d = pci_get_drvdata(pdev);
	bool off, opened;

	misc_deregister(&misc);
	/* An open file blocks rmmod, but not the removal of the PCI device through sysfs. */
	do {
		mutex_lock(&d->ioctl);
		opened = d->opened;
		mutex_unlock(&d->ioctl);
		if (opened)
			msleep(50);
	} while (opened);
	vs3d_fb_exit();
	off = quiesce(d);
	if (d->have_irq)
		free_irq(pdev->irq, d);
	if (off)
		dma_free_coherent(&pdev->dev, RING_BYTES, d->ring.mem, d->ring_dma);
	else
		dev_err(&pdev->dev, "bus mastering stays on; the DMA ring is not freed\n");
	iounmap(d->mm);
	iounmap(d->vram);
	pci_release_region(pdev, 0);
	pci_disable_device(pdev);
	dev = NULL;
	kfree(d);
}

static DEFINE_PCI_DEVICE_TABLE(ids) = {
	{ PCI_DEVICE(0x5333, 0x5631) },		/* 86C325 only; DX, GX and VX differ */
	{ }
};
MODULE_DEVICE_TABLE(pci, ids);

static struct pci_driver driver = {
	.name = NAME,
	.id_table = ids,
	.probe = vs3d_probe,
	.remove = __devexit_p(vs3d_remove),
	.driver.suppress_bind_attrs = true,
};

static int __init vs3d_init(void)
{
	int ret = pci_register_driver(&driver);

	if (!ret && !dev) {
		pr_err(NAME ": no usable S3 ViRGE 86C325 (PCI 5333:5631) found; see lspci -nn\n");
		pci_unregister_driver(&driver);
		ret = -ENODEV;
	}
	return ret;
}

static void __exit vs3d_exit(void)
{
	pci_unregister_driver(&driver);
}

module_init(vs3d_init);
module_exit(vs3d_exit);
MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("ViRGE Stream3D: S3 ViRGE 86C325 command submission");
