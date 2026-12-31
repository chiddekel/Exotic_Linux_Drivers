/* SPDX-License-Identifier: MIT
 * Where does a program spend its time?
 *	eipprobe COMMAND-NAME START SECONDS MEMORY-FILE
 * After START seconds it looks at each timer tick which user instruction the busiest process of that
 * name has reached (/proc/PID/stat, field 30), and prints the places that it saw most often. The
 * memory around the most frequent place goes to MEMORY-FILE, to be disassembled elsewhere. Root only. */
#define _FILE_OFFSET_BITS 64
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ptrace.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

enum { MOST = 60000, SHOWN = 400, STEP = 16 };

struct stat_line { unsigned long user, kernel, eip; char state; };

static int look(int pid, const char *name, struct stat_line *s)
{
	char path[64], b[1024], *p;
	int fd, n, i;

	snprintf(path, sizeof(path), "/proc/%d/stat", pid);
	fd = open(path, O_RDONLY);
	if (fd < 0)
		return 0;
	n = read(fd, b, sizeof(b) - 1);
	close(fd);
	if (n <= 0)
		return 0;
	b[n] = 0;
	p = strrchr(b, ')');
	if (!p || (name && !strstr(b, name)))
		return 0;
	s->state = p[2];
	for (i = 3, p += 2; p && i <= 30; i++) {	/* p is at field i */
		if (i == 14)
			s->user = strtoul(p, NULL, 10);
		if (i == 15)
			s->kernel = strtoul(p, NULL, 10);
		if (i == 30)
			s->eip = strtoul(p, NULL, 10);
		p = strchr(p, ' ');
		if (p)
			p++;
	}
	return 1;
}

static int up(const void *a, const void *b)
{
	unsigned long x = *(const unsigned long *)a, y = *(const unsigned long *)b;

	return x < y ? -1 : x > y;
}

struct place { unsigned long at; int count; };
static int often(const void *a, const void *b) { return ((const struct place *)b)->count - ((const struct place *)a)->count; }

static unsigned long eip[MOST];
static struct place place[MOST];

int main(int argc, char **argv)
{
	struct stat_line first, s, best = { 0, 0, 0, 0 };
	struct timespec nap = { 0, 1000000 }, t0, t;
	int pid = 0, n = 0, other = 0, places = 0, i, mem;
	char path[64], line[300];
	struct dirent *d;
	DIR *proc;
	FILE *f;

	if (argc < 5)
		return 2;
	sleep(atoi(argv[2]));
	proc = opendir("/proc");
	while (proc && (d = readdir(proc)))
		if (atoi(d->d_name) && atoi(d->d_name) != getpid() && look(atoi(d->d_name), argv[1], &s) &&
		    s.user + s.kernel >= best.user + best.kernel) {
			best = s;
			pid = atoi(d->d_name);
		}
	if (!pid || !look(pid, NULL, &first))
		return 1;
	setpriority(PRIO_PROCESS, 0, -20);
	clock_gettime(CLOCK_MONOTONIC, &t0);
	do {
		nanosleep(&nap, NULL);
		if (!look(pid, NULL, &s))
			break;
		if (s.state == 'R' && n < MOST)
			eip[n++] = s.eip;
		else
			other++;
		clock_gettime(CLOCK_MONOTONIC, &t);
	} while (t.tv_sec - t0.tv_sec < atoi(argv[3]));
	look(pid, NULL, &s);
	printf("pid %d: %d samples running, %d not; user %lu, kernel %lu ticks of 10 ms\n", pid, n, other,
	       s.user - first.user, s.kernel - first.kernel);
	qsort(eip, n, sizeof(eip[0]), up);
	for (i = 0; i < n; i++) {
		if (!places || place[places - 1].at != eip[i] / STEP * STEP)
			place[places++].at = eip[i] / STEP * STEP;
		place[places - 1].count++;
	}
	snprintf(path, sizeof(path), "/proc/%d/maps", pid);
	f = fopen(path, "r");
	while (f && fgets(line, sizeof(line), f)) {
		unsigned long from, to;
		int c = 0;

		if (sscanf(line, "%lx-%lx", &from, &to) != 2)
			continue;
		for (i = 0; i < n; i++)
			c += eip[i] >= from && eip[i] < to;
		if (c)
			printf("%5.1f %% %s", 100.0 * c / n, line);
	}
	qsort(place, places, sizeof(place[0]), often);
	for (i = 0; i < places && i < SHOWN; i++)
		printf("%5.1f %% %08lx\n", 100.0 * place[i].count / n, place[i].at);
	snprintf(path, sizeof(path), "/proc/%d/mem", pid);
	if (!ptrace(PTRACE_ATTACH, pid, 0, 0)) {
		static char page[4096];
		unsigned long from = place[0].at < 0x200000 ? 0 : (place[0].at - 0x100000) & ~4095ul, a;
		int out = open(argv[4], O_WRONLY | O_CREAT | O_TRUNC, 0644);

		waitpid(pid, NULL, 0);
		mem = open(path, O_RDONLY);
		printf("memory from %08lx\n", from);
		for (a = from; a < from + 0x200000; a += 4096) {
			memset(page, 0, sizeof(page));
			if (pread(mem, page, sizeof(page), a) < 0)
				memset(page, 0, sizeof(page));
			if (write(out, page, sizeof(page)) < 0)
				break;
		}
		close(out);
		ptrace(PTRACE_DETACH, pid, 0, 0);
	}
	return 0;
}
