/* SPDX-License-Identifier: MIT */
#include <errno.h>
#include <fcntl.h>
#include <linux/kd.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "vs3d.h"
#include "../driver/vs3d_regs.h"

#define TIMEOUT_MS 5000

struct slot {
	int tex;		/* handle, -1 if empty */
	unsigned fence;		/* last frame that reads it; 0: frame being compiled */
	unsigned long used;	/* LRU clock */
	int pinned;		/* a surface: its only copy is here */
};

struct vs3d {
	int fd, vsync, pace;
	unsigned shown_fence, shown_vblank;	/* last frame known to be on the screen */
	int guard;		/* socket to the console guard, -1: none */
	pid_t guard_pid;
	struct vs3d_config cfg;
	struct vs3d_wide wide;
	int delta;
	struct vs3d_cmdbuf cmd;
	unsigned *dw;
	const unsigned short *tex[VS3D_MAX_TEXTURES];
	int textures;
	int slot_of[VS3D_MAX_TEXTURES];		/* -1: not in video memory */
	struct slot slot[VS3D_TEX_SLOTS];
	unsigned long clock;
	struct vs3d_op op[VS3D_MAX_OPS];
	int ops;
	int pending[VS3D_TEX_SLOTS], pendings;	/* slots to upload for this frame */
	int in_frame[VS3D_MAX_TEXTURES];	/* frame number of last use */
	int frame, frame_textures, frame_limit;
	unsigned fence, done;			/* last submitted, last known complete */
	int held;				/* the last frame waits for textures and RELEASE */
	double t_begin[4], t_last_done;
	struct vs3d_counters n;
};

static double now_ns(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e9 + t.tv_nsec;
}

/* Signal handlers of the program must not break a frame in the middle. All waits have a limit. */
static int call(struct vs3d *g, unsigned long cmd, void *arg)
{
	double t = now_ns();
	int ret, e;

	do
		ret = ioctl(g->fd, cmd, arg);
	while (ret && errno == EINTR);
	e = errno;
	t = now_ns() - t;
	if (cmd == VS3D_UPLOAD)
		g->n.upload_ns += t;
	else if (cmd == VS3D_SUBMIT)
		g->n.submit_ns += t;
	else if (cmd == VS3D_WAIT)
		g->n.wait_ns += t;
	errno = e;
	return ret;
}

static int fail(const char *what)
{
	int e = errno;
	const char *hint =
		e == EIO ? "the engine was reset; call vs3d_reset(), details are in dmesg" :
		e == ETIMEDOUT ? "the card did not finish in time; see dmesg" :
		e == EBUSY ? "in use; only one program can use the card" :
		e == ENOENT ? "load the module: insmod vs3d.ko" :
		e == EACCES ? "run as root" : "see docs/errors.md";

	fprintf(stderr, "vs3d: %s: %s (%s)\n", what, strerror(e), hint);
	errno = e;
	return -1;
}

/* Puts the text console into graphics mode, so kernel messages cannot write to video memory.
 * A child brings it back after this process ends, however it ends. */
static int console_guard(int device, pid_t *pid)
{
	int tty = open("/dev/tty0", O_RDWR | O_NOCTTY), p[2], fd, mode = KD_TEXT;
	char c;

	sigset_t all;

	/* X or another graphics program owns the console: nothing to change or bring back. */
	if (tty >= 0 && !ioctl(tty, KDGETMODE, &mode) && mode == KD_GRAPHICS) {
		close(tty);
		return -1;
	}
	if (tty < 0)
		return -1;
	if (socketpair(AF_UNIX, SOCK_STREAM, 0, p)) {
		close(tty);
		return -1;
	}
	if (ioctl(tty, KDSETMODE, KD_GRAPHICS))
		goto err;
	switch (*pid = fork()) {
	case -1:
		ioctl(tty, KDSETMODE, KD_TEXT);
		goto err;
	case 0:
		setsid();
		sigfillset(&all);
		sigprocmask(SIG_BLOCK, &all, NULL);
		/* A copy of the device or of the socket would keep both open for ever. */
		close(device);
		close(p[1]);
		for (fd = 3; fd < 64; fd++)
			if (fd != tty && fd != p[0])
				close(fd);
		/* One byte from vs3d_close(), or the end of the connection if the program died. */
		if (read(p[0], &c, 1) < 0)
			_exit(1);
		/* The driver restores text mode when it closes the device. Holding the device during
		 * the switch keeps the next program from starting in between. */
		while ((fd = open("/dev/vs3d", O_RDWR)) < 0 && errno == EBUSY)
			usleep(100000);
		ioctl(tty, KDSETMODE, KD_TEXT);
		_exit(0);
	}
	close(p[0]);
	close(tty);
	fcntl(p[1], F_SETFD, FD_CLOEXEC);
	return p[1];
err:
	close(tty);
	close(p[0]);
	close(p[1]);
	return -1;
}

/* Call after closing the device. */
static void console_restore(struct vs3d *g)
{
	int i, tty, status = 0;
	pid_t pid = 0;

	if (g->guard < 0)
		return;
	/* A guard that takes long waits for another program with the card: let it wait alone. */
	if (send(g->guard, "q", 1, MSG_NOSIGNAL) == 1)
		for (i = 0; i < 200 && !(pid = waitpid(g->guard_pid, &status, WNOHANG)); i++)
			usleep(5000);
	else
		pid = waitpid(g->guard_pid, &status, 0);
	close(g->guard);
	if (pid == g->guard_pid && status) {	/* it was killed */
		tty = open("/dev/tty0", O_RDWR | O_NOCTTY);
		ioctl(tty, KDSETMODE, KD_TEXT);
		close(tty);
	}
}

static void cache_clear(struct vs3d *g)
{
	int i;

	for (i = 0; i < VS3D_MAX_TEXTURES; i++)
		g->slot_of[i] = -1;
	for (i = 0; i < VS3D_TEX_SLOTS; i++)
		if (g->slot[i].pinned)
			g->slot_of[g->slot[i].tex] = i;
		else
			g->slot[i].tex = -1;
}

/* The data book gives texel coordinates as S12.8.11, 86Box uses S(4+s).(27-s). Draw a
 * rectangle with u = x and look which texel appears. */
static int find_uv_shift(struct vs3d *g)
{
	static unsigned short t[128 * 128], image[VS3D_WIDTH * VS3D_HEIGHT];
	struct vs3d_config save = g->cfg;
	struct vs3d_vertex v[3] = { { 0, 0 }, { 128, 0, 128, 0 }, { 0, 128, 0, 128 } };
	int i, tex, seen;

	for (i = 0; i < 128 * 128; i++)
		t[i] = 0x8000 | (i & 127);
	g->cfg = *vs3d_config_find("BASE");
	g->cmd.uv_shift = 20;
	tex = vs3d_texture(g, t);
	if (vs3d_begin(g) || vs3d_triangle(g, v, tex) || vs3d_end(g) || vs3d_read(g, image))
		return -1;
	g->textures--;
	cache_clear(g);
	g->cfg = save;
	memset(&g->n, 0, sizeof(g->n));
	seen = image[8 * VS3D_WIDTH + 40] & 127;
	if (seen >= 39 && seen <= 41)
		return 20;
	if (seen >= 79 && seen <= 82)
		return 19;
	fprintf(stderr, "vs3d: texture test: expected texel 40 or 80, got %d; see docs/registers.md\n",
		seen);
	errno = EPROTO;
	return -1;
}

struct vs3d *vs3d_open(const struct vs3d_config *c)
{
	struct vs3d *g = calloc(1, sizeof(*g));
	struct vs3d_info info;
	int i;

	if (!g || !(g->dw = malloc(VS3D_MAX_CMD_BYTES)))
		return NULL;
	/* The console guard of a killed program can hold the device for a moment. */
	for (i = 0; (g->fd = open("/dev/vs3d", O_RDWR)) < 0 && errno == EBUSY && i < 10; i++)
		usleep(50000);
	if (g->fd < 0) {
		fail("/dev/vs3d");
		goto err;
	}
	fcntl(g->fd, F_SETFD, FD_CLOEXEC);
	if (ioctl(g->fd, VS3D_GET_INFO, &info)) {
		fail("GET_INFO");
		goto err_fd;
	}
	if (info.version != VS3D_VERSION) {
		fprintf(stderr, "vs3d: the module has interface version %u, the library %u; "
			"rebuild both with \"make guest\"\n", info.version, VS3D_VERSION);
		goto err_fd;
	}
	errno = 0;
	g->guard = console_guard(g->fd, &g->guard_pid);
	if (g->guard < 0 && errno)
		fprintf(stderr, "vs3d: no graphics console; kernel messages may damage images\n");
	if (ioctl(g->fd, VS3D_SET_MODE)) {
		fail("SET_MODE");
		goto err_guard;
	}
	g->pace = 1;
	g->frame_limit = VS3D_FRAME_TEXTURES;
	cache_clear(g);
	if (vs3d_configure(g, c))
		goto err_guard;
	g->cmd.uv_shift = find_uv_shift(g);
	if (g->cmd.uv_shift < 0)
		goto err_guard;
	return g;

err_guard:
	close(g->fd);
	console_restore(g);
	goto err;
err_fd:
	close(g->fd);
err:
	free(g->dw);
	free(g);
	return NULL;
}

void vs3d_close(struct vs3d *g)
{
	close(g->fd);
	console_restore(g);
	free(g->dw);
	free(g);
}

int vs3d_fd(struct vs3d *g) { return g->fd; }
int vs3d_uv_shift(struct vs3d *g) { return g->cmd.uv_shift; }
unsigned vs3d_fence(struct vs3d *g) { return g->fence; }
void vs3d_frame_limit(struct vs3d *g, int textures)
{
	g->frame_limit = textures < 1 ? 1 : textures > VS3D_TEX_SLOTS ? VS3D_TEX_SLOTS : textures;
}

void vs3d_vsync(struct vs3d *g, int on) { g->vsync = on; }

void vs3d_pace(struct vs3d *g, int retraces)
{
	g->pace = retraces < 1 ? 1 : retraces > VS3D_MAX_PACE ? VS3D_MAX_PACE : retraces;
}

int vs3d_configure(struct vs3d *g, const struct vs3d_config *c)
{
	const char *problem = c ? vs3d_config_problem(c) : "unknown configuration";

	if (problem) {
		fprintf(stderr, "vs3d: %s\n", problem);
		errno = EINVAL;
		return -1;
	}
	if (vs3d_finish(g))
		return -1;
	g->cfg = *c;
	g->shown_fence = g->fence;
	g->shown_vblank = 0;
	cache_clear(g);
	return 0;
}

int vs3d_reset(struct vs3d *g)
{
	const struct vs3d_wide *w = &g->wide;

	if (w->margin || w->hud || w->zoom ? ioctl(g->fd, VS3D_WIDE_MODE, w) : ioctl(g->fd, VS3D_SET_MODE))
		return fail("SET_MODE");
	g->done = g->shown_fence = g->fence;
	g->shown_vblank = 0;
	g->held = g->pendings = 0;
	g->t_last_done = 0;
	cache_clear(g);
	return 0;
}

int vs3d_wide(struct vs3d *g, int margin, int hud, int zoom)
{
	struct vs3d_wide old = g->wide;

	if (vs3d_finish(g))
		return -1;
	g->wide.margin = margin;
	g->wide.hud = hud;
	g->wide.zoom = zoom;
	if (!vs3d_reset(g))
		return 0;
	g->wide = old;
	return -1;
}

int vs3d_motion(struct vs3d *g, double pan, double pan_step, double zoom, double zoom_step)
{
	struct vs3d_motion m = { 0 };

	m.pan = vs3d_floor(256 * pan + 0.5);
	m.pan_step = vs3d_floor(256 * pan_step + 0.5);
	m.zoom = vs3d_floor(256 * zoom + 0.5);
	m.zoom_step = vs3d_floor(256 * zoom_step + 0.5);
	return call(g, VS3D_MOTION, &m) ? fail("MOTION") : 0;
}

int vs3d_hud(struct vs3d *g, const unsigned short *pixels)
{
	struct vs3d_hud h = { (unsigned long)pixels };

	return call(g, VS3D_HUD, &h) ? fail("HUD") : 0;
}

void vs3d_delta(struct vs3d *g, int on) { g->delta = on; }

int vs3d_texture(struct vs3d *g, const unsigned short *pixels)
{
	if (g->textures == VS3D_MAX_TEXTURES) {
		errno = ENOSPC;
		return fail("vs3d_texture");
	}
	g->tex[g->textures] = pixels;
	return g->textures++;
}

/* A frame reaches the screen after it is complete, so this looks at older ones. */
static void account_shown(struct vs3d *g)
{
	while (g->cfg.clock && (int)(g->done - g->shown_fence) > 0) {
		struct vs3d_wait w = { 0 };

		w.fence = g->shown_fence + 1;
		if (g->done - w.fence > 6) {	/* the driver has forgotten it */
			g->shown_fence++;
			g->shown_vblank = 0;
			continue;
		}
		w.timeout_ms = 1;
		if (call(g, VS3D_WAIT, &w) || !w.t_shown)
			return;
		if (g->shown_vblank) {
			g->n.shown++;
			g->n.late += w.vblank - g->shown_vblank > (unsigned)g->pace;
		}
		g->shown_vblank = w.vblank;
		g->shown_fence++;
	}
}

/* Waits until frame `fence` is complete and accounts all frames up to it. */
static int wait_for(struct vs3d *g, unsigned fence)
{
	if (!fence || (int)(fence - g->done) <= 0)
		return 0;
	while (g->done != fence) {
		struct vs3d_wait w = { 0 };

		w.fence = g->done + 1;
		w.flags = g->cfg.irq ? VS3D_WAIT_IRQ : 0;
		w.timeout_ms = TIMEOUT_MS;
		if (call(g, VS3D_WAIT, &w))
			return fail("WAIT");
		if (g->t_last_done && w.t_start > g->t_last_done)
			g->n.gap_ns += w.t_start - g->t_last_done;
		g->t_last_done = w.t_done;
		g->n.latency_ns += w.t_done - g->t_begin[w.fence & 3];
		g->n.frames++;
		g->done++;
	}
	account_shown(g);
	return 0;
}

/* Least recently used slot that no unfinished frame reads. */
static int free_slot(struct vs3d *g)
{
	int i, best = -1;

	for (i = 0; i < VS3D_TEX_SLOTS; i++) {
		struct slot *s = &g->slot[i];

		if (s->pinned)
			continue;
		if (s->tex >= 0 && (!s->fence || (int)(s->fence - g->done) > 0))
			continue;
		if (best < 0 || (s->tex < 0 && g->slot[best].tex >= 0) ||
		    ((s->tex < 0) == (g->slot[best].tex < 0) && s->used < g->slot[best].used))
			best = i;
	}
	return best;
}

static void assign(struct vs3d *g, int slot, int tex)
{
	int old = g->slot[slot].tex;

	if (old >= 0 && g->slot_of[old] == slot)
		g->slot_of[old] = -1;
	g->slot[slot].tex = tex;
	g->slot_of[tex] = slot;
}

static int upload(struct vs3d *g, int slot)
{
	struct vs3d_upload u = { 0 };

	u.data = (unsigned long)g->tex[g->slot[slot].tex];
	u.slot = slot;
	while (call(g, VS3D_UPLOAD, &u)) {
		if (errno != EBUSY || g->done == g->fence)
			return fail("UPLOAD");
		g->n.blocked++;
		if (wait_for(g, g->done + 1))
			return -1;
	}
	g->n.uploads++;
	g->n.overlapped += u.busy == 3;
	return 0;
}

static int upload_pending(struct vs3d *g)
{
	int i;

	for (i = 0; i < g->pendings; i++)
		if (upload(g, g->pending[i]))
			return -1;
	g->pendings = 0;
	return 0;
}

/* Uploads while the card is idle, then lets the held frame start. Can be repeated. */
static int release_held(struct vs3d *g)
{
	if (!g->held)
		return 0;
	if (wait_for(g, g->fence - 1) || upload_pending(g))
		return -1;
	if (call(g, VS3D_RELEASE, &g->fence))
		return fail("RELEASE");
	g->held = 0;
	return 0;
}

int vs3d_finish(struct vs3d *g)
{
	int ret = release_held(g) || wait_for(g, g->fence) ? -1 : 0;

	g->t_last_done = 0;	/* the next gap would include unrelated work */
	return ret;
}

int vs3d_begin(struct vs3d *g)
{
	int i;

	if (release_held(g))
		return -1;
	if (g->cfg.frames == 1 && wait_for(g, g->fence))
		return -1;
	/* Slots of a frame that was given up: their textures may never have been uploaded. */
	for (i = 0; i < VS3D_TEX_SLOTS; i++)
		if (g->slot[i].tex >= 0 && !g->slot[i].fence && !g->slot[i].pinned) {
			g->slot_of[g->slot[i].tex] = -1;
			g->slot[i].tex = -1;
		}
	vs3d_cmdbuf_init(&g->cmd, g->dw, VS3D_MAX_CMD_BYTES / 4, g->cmd.uv_shift);
	g->cmd.width += 2 * g->wide.margin;
	g->cmd.height -= g->wide.hud;
	g->cmd.left = g->wide.margin;
	g->frame++;
	g->frame_textures = g->pendings = g->ops = 0;
	g->t_begin[(g->fence + 1) & 3] = now_ns();
	return 0;
}

static int resident(struct vs3d *g, int tex)
{
	int s = g->slot_of[tex];

	if (!g->tex[tex] && s < 0) {
		errno = EINVAL;
		return fail("this surface was freed");
	}
	if (g->in_frame[tex] == g->frame)
		return s;
	if (++g->frame_textures > g->frame_limit) {
		fprintf(stderr, "vs3d: more than %d textures in one frame\n", g->frame_limit);
		errno = ENOSPC;
		return -1;
	}
	if (s >= 0 && (g->cfg.tex != VS3D_RELOAD || !g->tex[tex])) {
		g->n.cache_hits++;
	} else {
		s = free_slot(g);
		if (s < 0 && !wait_for(g, g->fence))
			s = free_slot(g);
		if (s < 0) {
			errno = ENOSPC;
			return fail("no free texture slot");
		}
		assign(g, s, tex);
		g->pending[g->pendings++] = s;
	}
	g->in_frame[tex] = g->frame;
	g->slot[s].fence = 0;
	g->slot[s].used = ++g->clock;
	return s;
}

/* The program changed the pixels: the copy in video memory is old. */
void vs3d_texture_changed(struct vs3d *g, int tex)
{
	/* The slot keeps the texture number, so it stays busy while a frame still reads it. */
	if (g->tex[tex])
		g->slot_of[tex] = -1;
}

int vs3d_surface(struct vs3d *g)
{
	int tex, s;

	for (tex = 0; tex < g->textures && (g->tex[tex] || g->slot_of[tex] >= 0); tex++)
		;
	if (tex == g->textures && vs3d_texture(g, NULL) < 0)
		return -1;
	s = free_slot(g);
	if (s < 0 && !release_held(g) && !wait_for(g, g->fence))
		s = free_slot(g);
	if (s < 0) {
		errno = ENOSPC;
		return fail("no free texture slot for a surface");
	}
	assign(g, s, tex);
	g->slot[s].pinned = 1;
	g->slot[s].fence = g->done ? g->done : 1;
	g->in_frame[tex] = 0;
	return tex;
}

void vs3d_surface_free(struct vs3d *g, int tex)
{
	int s = g->slot_of[tex];

	if (g->tex[tex] || s < 0)
		return;
	g->slot[s].pinned = 0;		/* frames that use it keep it busy */
	g->slot_of[tex] = -1;
}

int vs3d_slot(struct vs3d *g, int tex)
{
	int s = tex >= 0 && tex < g->textures ? resident(g, tex) : -1;

	return s < 0 ? -1 : VS3D_SLOT(s);
}

int vs3d_op(struct vs3d *g, const struct vs3d_op *o)
{
	if (g->ops == VS3D_MAX_OPS) {
		errno = E2BIG;
		return fail("vs3d_op");
	}
	if (o->dst >= VS3D_SLOT(0) && (o->dst >= VS3D_SLOT(VS3D_TEX_SLOTS) || !g->slot[o->dst - VS3D_SLOT(0)].pinned)) {
		errno = EINVAL;		/* the library would believe that it still has the texture */
		return fail("vs3d_op: the destination must be a surface");
	}
	g->op[g->ops++] = *o;
	return 0;
}

int vs3d_is_resident(struct vs3d *g, int tex)
{
	return g->slot_of[tex] >= 0;
}

int vs3d_triangle_lit(struct vs3d *g, const struct vs3d_vertex v[3], int tex)
{
	int ret;

	g->cmd.lit = 1;
	ret = vs3d_triangle(g, v, tex);
	g->cmd.lit = 0;
	return ret;
}

int vs3d_triangle_key(struct vs3d *g, const struct vs3d_vertex v[3], int tex)
{
	int ret;

	g->cmd.key = 1;
	ret = vs3d_triangle_lit(g, v, tex);
	g->cmd.key = 0;
	return ret;
}

int vs3d_triangle_mix(struct vs3d *g, const struct vs3d_vertex v[3], double alpha)
{
	int ret;

	g->cmd.alpha = alpha;
	ret = vs3d_triangle(g, v, -1);
	g->cmd.alpha = 255;
	return ret;
}

int vs3d_triangle(struct vs3d *g, const struct vs3d_vertex v[3], int tex)
{
	int s = 0;

	if (tex >= g->textures) {
		errno = EINVAL;
		return fail("vs3d_triangle: unknown texture");
	}
	if (tex >= 0 && (s = resident(g, tex)) < 0)
		return -1;
	vs3d_emit(&g->cmd, v, tex >= 0 ? VS3D_TEX_BASE + s * VS3D_TEX_BYTES : 0);
	if (g->cmd.overflow) {
		fprintf(stderr, "vs3d: more than %d KiB of commands in one frame\n",
			VS3D_MAX_CMD_BYTES / 1024);
		errno = E2BIG;
		return -1;
	}
	return 0;
}

static int submit(struct vs3d *g, int hold)
{
	struct vs3d_submit s = { 0 };
	int i;

	s.cmds = (unsigned long)g->cmd.dw;
	s.bytes = g->cmd.n * 4;
	s.flags = (g->cfg.dma ? VS3D_SUBMIT_DMA : 0) | (hold ? VS3D_SUBMIT_HOLD : 0) |
		  (g->cfg.irq ? VS3D_SUBMIT_IRQ : 0) | (g->vsync ? VS3D_SUBMIT_VSYNC : 0) |
		  (g->cfg.sync ? VS3D_SUBMIT_SYNC : 0) | (g->cfg.clock ? VS3D_SUBMIT_CLOCK : 0) |
		  (g->delta && !g->cfg.dma ? VS3D_SUBMIT_DELTA : 0);
	s.pace = g->pace;
	s.timeout_ms = TIMEOUT_MS;
	if (g->ops) {
		struct vs3d_relate r = { (unsigned long)g->op, g->ops };

		if (call(g, VS3D_RELATE, &r)) {
			if (errno == EINVAL)
				fprintf(stderr, "vs3d: operation %u leaves its surface or overlaps itself\n", r.bad);
			return fail("RELATE");
		}
	}
	if (call(g, VS3D_SUBMIT, &s)) {
		int e = errno;

		if (g->ops) {		/* they belong to this frame, not to the next one */
			struct vs3d_relate none = { 0 };

			call(g, VS3D_RELATE, &none);
			errno = e;
		}
		if (errno == EINVAL && s.err_code)
			fprintf(stderr, "vs3d: command buffer rejected: reason %u at dword %u, "
				"register %#x, value %#x, allowed %#x..%#x\n", s.err_code,
				s.err_dword, s.err_reg, s.err_value, s.err_min, s.err_max);
		if (errno == EIO && s.fence)
			g->fence = s.fence;	/* lost, but counted by the driver */
		return fail("SUBMIT");
	}
	g->fence = s.fence;
	g->ops = 0;
	for (i = 0; i < VS3D_TEX_SLOTS; i++)
		if (g->slot[i].tex >= 0 && !g->slot[i].fence)
			g->slot[i].fence = s.fence;
	g->n.triangles += g->cmd.triangles;
	g->n.pixels += g->cmd.pixels;
	return 0;
}

int vs3d_end(struct vs3d *g)
{
	unsigned prev = g->fence;

	if (g->cfg.frames == 2 && !g->cfg.overlap) {
		/* Textures only while the card is idle. */
		if (!g->cfg.dma) {
			if (wait_for(g, prev) || upload_pending(g) || submit(g, 0))
				return -1;
			return 0;
		}
		if (submit(g, 1))
			return -1;
		g->held = 1;
		return release_held(g);
	}
	if (upload_pending(g) || submit(g, 0))
		return -1;
	/* One frame draws, the next one is prepared; never more than that. */
	return g->cfg.frames == 2 ? wait_for(g, prev) : 0;
}

int vs3d_hint(struct vs3d *g, const int *tex, int n)
{
	int i, s;

	if (g->cfg.tex != VS3D_PREFETCH)
		return 0;
	for (i = 0; i < n; i++) {
		if (g->slot_of[tex[i]] >= 0)
			continue;
		s = free_slot(g);
		if (s < 0)
			return 0;
		assign(g, s, tex[i]);
		g->slot[s].fence = g->done ? g->done : 1;
		g->slot[s].used = ++g->clock;
		if (upload(g, s))
			return -1;
		g->n.prefetches++;
	}
	return 0;
}

int vs3d_read(struct vs3d *g, unsigned short *pixels)
{
	struct vs3d_readback r = { 0 };

	if (release_held(g) || wait_for(g, g->fence))
		return -1;
	r.data = (unsigned long)pixels;
	r.fence = g->fence;
	return call(g, VS3D_READBACK, &r) ? fail("READBACK") : 0;
}

void vs3d_counters(struct vs3d *g, struct vs3d_counters *out)
{
	int i;

	*out = g->n;
	for (i = 0; i < VS3D_TEX_SLOTS; i++)
		out->slots += g->slot[i].tex >= 0;
	memset(&g->n, 0, sizeof(g->n));
}
