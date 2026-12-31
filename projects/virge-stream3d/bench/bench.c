/* SPDX-License-Identifier: MIT
 * vs3d-bench: runs configurations of the PoC scene, one JSON object per run. */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/utsname.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include "../demos/scene.h"
#include "../lib/vs3d.h"

#ifndef COMMIT
#define COMMIT "unknown"
#endif
#define WARMUP 100
#define FRAMES 1000

static const char *tex_names[] = { "reload", "cache", "prefetch" };

static double now_ms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1e3 + t.tv_nsec / 1e6;
}

static int by_value(const void *a, const void *b)
{
	double x = *(const double *)a, y = *(const double *)b;

	return (x > y) - (x < y);
}

static const char *describe(const struct vs3d_config *c)
{
	static char s[128];

	snprintf(s, sizeof(s), "submit=%s frames=%d tex=%s wait=%s upload=%s%s", c->dma ? "dma" : "paced",
		c->frames, tex_names[c->tex], c->irq ? "irq" : "poll",
		c->overlap ? "overlap" : "idle", c->sync ? " sync" : "");
	return s;
}

static void list(void)
{
	const struct vs3d_config *c;

	for (c = vs3d_configs; c->name; c++) {
		printf("%-6s %s%s%s\n", c->name, describe(c), c->versus ? "  compared with " : "", c->versus ? c->versus : "");
	}
}

static const char usage[] =
	"vs3d-bench [options]\n"
	"  --config NAME   configuration (default BASE), see --list\n"
	"  --matrix        all configurations; scenes small and large run BASE, +3 and ALL\n"
	"  --scene NAME    small, medium (default) or large triangles\n"
	"  --runs N        runs per configuration (default 1), interleaved\n"
	"  --out FILE      append one JSON object per run (default stdout)\n"
	"  --resume        skip runs that are already in FILE\n"
	"  --load          background work at --fps frames per second, for the CPU comparison\n"
	"  --fps N         fixed frame rate (default 10 with --load)\n"
	"  --set K=V       change a switch: submit, frames, tex, wait, upload\n"
	"  --frames N      measured frames (default 1000)\n"
	"--set, --frames, and --fps without --load mark the report as exploratory: it gets no verdict.\n";

struct options {
	const char *scene, *out;
	int runs, resume, load, frames, exploratory;
	double fps;
};

/* Low-priority integer work; the counter tells how much CPU time was left. */
static pid_t start_load(struct vs3d *g, volatile unsigned *counter)
{
	pid_t parent = getpid(), pid = fork();

	if (!pid) {
		unsigned x = 1, i;

		/* If the benchmark is killed, this process must not keep the card open. */
		prctl(PR_SET_PDEATHSIG, SIGKILL);
		if (getppid() != parent)
			_exit(0);
		close(vs3d_fd(g));
		setpriority(PRIO_PROCESS, 0, 19);
		for (;;) {
			for (i = 0; i < 10000; i++)
				x = x * 1103515245 + 12345;
			counter[0]++;
			counter[1] = x;
		}
	}
	return pid;
}

static const char *box_name(void)
{
	/* The guest runner writes the emulator name here; a real card has no such file. */
	static char name[80];
	FILE *f = fopen("/run/vs3d-box", "r");

	if (!f)
		return NULL;
	if (!fgets(name, sizeof(name), f))
		strcpy(name, "unknown emulator");
	fclose(f);
	name[strcspn(name, "\n")] = 0;
	return name;
}

static int run(FILE *out, const struct vs3d_config *c, const struct options *o, int number)
{
	struct vs3d *g = vs3d_open(c);
	struct vs3d_counters n;
	struct vs3d_stats st;
	struct vs3d_info info;
	struct utsname un;
	struct scene s;
	double *times, start = 0, last, elapsed;
	volatile unsigned *counter = NULL;
	unsigned work = 0;
	pid_t load = 0;
	int i, k, total = WARMUP + o->frames, bad = 0, not_run, uv;
	const char *box = box_name();

	if (!g)
		return -1;
	times = calloc(o->frames, sizeof(*times));
	if (!times || scene_open(&s, g, o->scene)) {
		vs3d_close(g);
		return -1;
	}
	if (o->load) {
		counter = mmap(NULL, 4096, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
		load = start_load(g, counter);
	}
	last = now_ms();
	for (i = 0; i < total && !bad; i++) {
		if (i == WARMUP) {
			bad = vs3d_finish(g);
			vs3d_counters(g, &n);
			ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
			start = last = now_ms();
			work = counter ? counter[0] : 0;
		}
		bad = bad || vs3d_begin(g) || scene_draw(&s, g, i) || vs3d_end(g);
		if (!bad && c->tex == VS3D_PREFETCH) {
			/* The path is known: the next section that comes into view. */
			int next[2], sec = (int)(((i + 5) * 0.4 - 0.5) / 2.0) + 10;

			for (k = 0; k < 2; k++)
				next[k] = s.tex[(2 * sec + k) % s.textures];
			bad = vs3d_hint(g, next, 2);
		}
		if (o->fps > 0) {
			double due = start + (i - (i >= WARMUP ? WARMUP : i) + 1) * 1000 / o->fps;

			double left = due - now_ms();

			if (i >= WARMUP && left > 0)
				usleep(left * 1000);
		}
		if (i >= WARMUP) {
			double t = now_ms();

			times[i - WARMUP] = t - last;
			last = t;
		}
	}
	bad = bad || vs3d_finish(g);
	elapsed = now_ms() - start;
	if (counter)
		work = counter[0] - work;
	if (load > 0) {
		kill(load, SIGKILL);
		waitpid(load, NULL, 0);
	}
	vs3d_counters(g, &n);
	ioctl(vs3d_fd(g), VS3D_GET_STATS, &st);
	ioctl(vs3d_fd(g), VS3D_GET_INFO, &info);
	uv = vs3d_uv_shift(g);
	vs3d_close(g);
	if (bad) {
		fprintf(stderr, "%s run %d failed and is not recorded\n", c->name, number);
		free(times);
		scene_close(&s);
		return -1;
	}
	qsort(times, o->frames, sizeof(*times), by_value);
	uname(&un);
	/* Interrupt runs that the fallback timer completed did not test the interrupt. */
	not_run = c->irq && (!info.irq || !st.interrupts ||
			     st.done_timer > st.done_irq + st.done_poll);
#define PER_FRAME(x) ((double)(x) / o->frames)
	fprintf(out, "{\"note\":\"%s\",\"box\":\"%s\",\"config\":\"%s\",\"versus\":\"%s\",\"switches\":\"",
		box ? "not performance evidence" : "", box ? box : "real card", c->name,
		c->versus ? c->versus : "");
	fprintf(out, "%s\",\"scene\":\"%s\",\"scene_hash\":\"%08x\",\"run\":%d,\"commit\":\"%s\","
		"\"kernel\":\"%s\",\"module\":%u,\"chip_rev\":%u,\"uv_shift\":%d,"
		"\"exploratory\":%d,\"not_run\":%d,\"load\":%d,\"fps_limit\":%g,\"frames\":%d,",
		describe(c), o->scene, s.hash, number, COMMIT, un.release, info.version, info.chip_rev,
		uv, o->exploratory, not_run, o->load, o->fps, o->frames);
	fprintf(out, "\"elapsed_ms\":%.3f,\"frame_median_ms\":%.3f,\"frame_p95_ms\":%.3f,"
		"\"latency_ms\":%.3f,\"gap_ms\":%.4f,\"wait_ms\":%.3f,\"refill_ms\":%.3f,"
		"\"paced_ms\":%.3f,\"work_per_s\":%.2f,",
		elapsed, times[o->frames / 2], times[o->frames * 95 / 100],
		PER_FRAME(n.latency_ns) / 1e6, PER_FRAME(n.gap_ns) / 1e6, PER_FRAME(st.wait_ns) / 1e6,
		PER_FRAME(st.refill_ns) / 1e6, PER_FRAME(st.paced_ns) / 1e6,
		work / (elapsed / 1000));
	fprintf(out, "\"triangles\":%.1f,\"cmd_bytes\":%.0f,\"upload_bytes\":%.0f,\"uploads\":%u,"
		"\"overlapped\":%u,\"blocked\":%u,\"prefetches\":%u,\"cache_hits\":%u,"
		"\"ring_empty\":%u,\"status_reads\":%u,\"interrupts\":%u,\"done_irq\":%u,"
		"\"done_timer\":%u,\"done_poll\":%u,\"late_copies\":%u}\n",
		PER_FRAME(n.triangles), PER_FRAME(st.cmd_bytes),
		PER_FRAME((double)n.uploads * VS3D_TEX_BYTES), n.uploads, n.overlapped, n.blocked,
		n.prefetches, n.cache_hits, st.ring_empty, st.status_reads, st.interrupts,
		st.done_irq, st.done_timer, st.done_poll, st.late_copies);
	fflush(out);
	fsync(fileno(out));
	free(times);
	scene_close(&s);
	return 0;
}

/* Only a row that the report can use and that was measured in the same way counts. */
static int recorded(const struct options *o, const struct vs3d_config *c, int number)
{
	char line[4096], want[6][160];
	FILE *f = o->out ? fopen(o->out, "r") : NULL;
	int found = 0, i;

	if (!f)
		return 0;
	snprintf(want[0], sizeof(want[0]), "\"config\":\"%s\"", c->name);
	snprintf(want[1], sizeof(want[1]), "\"switches\":\"%s\"", describe(c));
	snprintf(want[2], sizeof(want[2]), "\"scene\":\"%s\"", o->scene);
	snprintf(want[3], sizeof(want[3]), "\"run\":%d,\"commit\":\"%s\"", number, COMMIT);
	snprintf(want[4], sizeof(want[4]), "\"exploratory\":%d,\"not_run\":0,\"load\":%d,",
		 o->exploratory, o->load);
	snprintf(want[5], sizeof(want[5]), "\"fps_limit\":%g,\"frames\":%d,", o->fps, o->frames);
	while (!found && fgets(line, sizeof(line), f)) {
		for (i = 0; i < 6 && strstr(line, want[i]); i++)
			;
		found = i == 6;
	}
	fclose(f);
	return found;
}

static int set_switch(struct vs3d_config *c, const char *arg)
{
	static const struct { const char *arg; int which, value; } t[] = {
		{ "submit=paced", 0, 0 }, { "submit=dma", 0, 1 }, { "frames=1", 1, 1 },
		{ "frames=2", 1, 2 }, { "tex=reload", 2, VS3D_RELOAD }, { "tex=cache", 2, VS3D_CACHE },
		{ "tex=prefetch", 2, VS3D_PREFETCH }, { "wait=poll", 3, 0 }, { "wait=irq", 3, 1 },
		{ "upload=idle", 4, 0 }, { "upload=overlap", 4, 1 },
	};
	int *field[] = { &c->dma, &c->frames, &c->tex, &c->irq, &c->overlap };
	unsigned i;

	for (i = 0; i < sizeof(t) / sizeof(t[0]); i++)
		if (!strcmp(arg, t[i].arg)) {
			*field[t[i].which] = t[i].value;
			return 0;
		}
	return -1;
}

int main(int argc, char **argv)
{
	struct options o = { "medium", NULL, 1, 0, 0, FRAMES, 0, 0 };
	const struct vs3d_config *c = vs3d_config_find("BASE");
	struct vs3d_config custom;
	const char *problem;
	int i, k, matrix = 0, scene_set = 0, failures = 0;
	FILE *out = stdout;

#define VALUE (++i < argc ? argv[i] : (fprintf(stderr, "%s needs a value\n", argv[i - 1]), exit(2), ""))
	for (i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "--config")) {
			const char *name = VALUE;

			c = vs3d_config_find(name);
			if (!c) {
				fprintf(stderr, "unknown configuration \"%s\"; see --list\n", name);
				return 2;
			}
		} else if (!strcmp(argv[i], "--set")) {
			const char *arg = VALUE;

			custom = *c;
			custom.name = "custom";
			custom.versus = NULL;
			if (set_switch(&custom, arg)) {
				fprintf(stderr, "unknown switch \"%s\"; see --help\n", arg);
				return 2;
			}
			c = &custom;
			o.exploratory = 1;
		} else if (!strcmp(argv[i], "--matrix")) {
			matrix = 1;
		} else if (!strcmp(argv[i], "--scene")) {
			o.scene = VALUE;
			scene_set = 1;
		} else if (!strcmp(argv[i], "--runs")) {
			o.runs = atoi(VALUE);
		} else if (!strcmp(argv[i], "--frames")) {
			o.frames = atoi(VALUE);
			o.exploratory = 1;
		} else if (!strcmp(argv[i], "--fps")) {
			o.fps = atof(VALUE);
		} else if (!strcmp(argv[i], "--load")) {
			o.load = 1;
		} else if (!strcmp(argv[i], "--resume")) {
			o.resume = 1;
		} else if (!strcmp(argv[i], "--out")) {
			o.out = VALUE;
		} else if (!strcmp(argv[i], "--list")) {
			list();
			return 0;
		} else {
			int help = !strcmp(argv[i], "--help");

			fputs(usage, help ? stdout : stderr);
			return help ? 0 : 2;
		}
	}
	if (o.load && !o.fps)
		o.fps = 10;
	if (o.fps > 0 && !o.load)
		o.exploratory = 1;	/* the elapsed time would only show the limit */
	problem = vs3d_config_problem(c);
	if (!problem && (o.runs < 1 || o.frames < 1))
		problem = "--runs and --frames must be at least 1";
	if (!problem && o.resume && !o.out)
		problem = "--resume needs --out FILE";
	if (problem) {
		fprintf(stderr, "vs3d-bench: %s\n", problem);
		return 2;
	}
	if (o.out && !(out = fopen(o.out, "a"))) {
		perror(o.out);
		return 1;
	}
	for (i = 1; i <= o.runs; i++) {
		static const char *scenes[] = { "medium", "small", "large" };
		const struct vs3d_config *m;

		if (!matrix) {
			if (!o.resume || !recorded(&o, c, i))
				failures += run(out, c, &o, i) != 0;
			continue;
		}
		for (k = 0; k < 3; k++) {
			if (scene_set && k)
				break;
			if (!scene_set)
				o.scene = scenes[k];
			for (m = vs3d_configs; m->name; m++) {
				if (strcmp(o.scene, "medium") && strcmp(m->name, "BASE") &&
				    strcmp(m->name, "+3") && strcmp(m->name, "ALL"))
					continue;
				if (o.resume && recorded(&o, m, i))
					continue;
				failures += run(out, m, &o, i) != 0;
			}
		}
	}
	if (o.out)
		fclose(out);
	return failures != 0;
}
