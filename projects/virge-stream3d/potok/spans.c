/* SPDX-License-Identifier: MIT
 * See spans.h. A Pentium needs 46 cycles for a division and 4 to 7 for a pixel here, and most lines
 * are short, so the slopes come from a table of reciprocals and all lines between two corners are
 * one loop in assembly. No library calls: this also runs as a part of a DOS program. */
#include <stddef.h>
#include "spans.h"

enum { MOST = 1024 };		/* wider lines divide */

static int part[MOST];		/* 2^31 / width */

struct edge {
	int x, u, v;		/* on this line, 16 bits behind the point */
	int dx, du, dv;		/* to the next line */
	int lines;		/* until the next corner */
	int corner;
};

struct polygon {		/* the assembly knows the offsets */
	struct edge e[2];	/* left, right */
	int lines;		/* to draw now */
	unsigned char *row;
	int width;
	const unsigned char *form;
	const int *part;
	int more;		/* 1: the pixel at the right end belongs to the line */
	int from, count;
	unsigned char *to;
};

/* a / b, or a little nearer to 0: never further, or the end of an edge would be outside of the form. */
static inline int divided(int a, int b)
{
	int sign = a >> 31;

	if ((unsigned)b >= MOST)
		return a / b;
	return ((int)((unsigned long long)(unsigned)((a ^ sign) - sign) * (unsigned)part[b] >> 31) ^ sign) - sign;
}

/* a / b as the processor divides, so an edge does not depend on the table. */
static inline int exactly(int a, int b)
{
	int q = divided(a, b), rest = a - q * b;

	for (; rest >= b; rest -= b)
		q++;
	for (; rest <= -b; rest += b)
		q--;
	return q;
}

/* From corner e->corner to the next one, whose line is `lines` below. */
static inline void follow(struct edge *e, const int (*at)[2], const int *u, const int *v, int next, int right, int holes)
{
	int c = e->corner, lines = at[next][1] - at[c][1], dx = at[next][0] - at[c][0], outwards = right ? dx > 0 : dx < 0;

	e->x = at[c][0] << 16;
	e->u = u[c];
	e->v = v[c];
	if (!holes) {		/* the edge covers both corners completely */
		e->x |= right ? 0xffff : 0;
		dx += dx > 0 || (!right && !dx) ? 1 : -1;
		lines++;
	}
	e->dx = exactly(dx << 16, lines);
	e->du = divided(u[next] - u[c], lines);
	e->dv = divided(v[next] - v[c], lines);
	if (outwards) {
		e->x += e->dx;
		e->u += e->du;
		e->v += e->dv;
	}
	if (!holes && right != outwards)
		e->x += 0x10000;
	e->corner = next;
}

static inline void down(struct edge *e, int lines)
{
	e->x += e->dx * lines;
	e->u += e->du * lines;
	e->v += e->dv * lines;
}

/* p->lines lines. Returns 1 if the edges have crossed: the polygon ends there. */
static int lines_c(struct polygon *p, int holes)
{
	struct edge *l = &p->e[0], *r = &p->e[1];

	for (; p->lines; p->lines--, p->row += p->width, down(l, 1), down(r, 1)) {
		int from = l->x >> 16, to = (r->x >> 16) + p->more, all = to - from, u = l->u, v = l->v, du, dv;

		if (all < 0)
			return 1;
		if (!all || from >= p->width || to <= 0)
			continue;
		du = divided(r->u - u, all);
		dv = divided(r->v - v, all);
		if (!holes) {	/* the right end shows its corner exactly, the left one is a pixel further */
			u += du;
			v += dv;
		}
		if (from < 0) {
			u -= from * du;
			v -= from * dv;
			from = 0;
		}
		if (to > p->width)
			to = p->width;
		for (; from < to; from++, u += du, v += dv) {
			unsigned char c = p->form[(v >> 8 & 0xff00) | (u >> 16 & 0xff)];

			if (c || !holes)
				p->row[from] = c;
		}
	}
	return 0;
}

#if defined(__i386__) && !defined(SPANS_C)
int spans_lines(struct polygon *p) __attribute__((visibility("hidden")));
int spans_lines_holes(struct polygon *p) __attribute__((visibility("hidden")));

#define OFFSET(name, at) typedef char offset_##name[offsetof(struct polygon, name) == at ? 1 : -1] __attribute__((unused))
OFFSET(lines, 64); OFFSET(row, 68); OFFSET(width, 72); OFFSET(form, 76); OFFSET(part, 80);
OFFSET(more, 84); OFFSET(from, 88); OFFSET(count, 92); OFFSET(to, 96);

/* In the loop for the pixels: edx = u behind the point : v before it, ebx = v behind the point : u before
 * it. The carry of one addition is what the other one needs, so a pixel costs two additions; v
 * behind the point is one step ahead. The stack: p, blocks of 8 pixels, dv behind the point, where
 * to begin in the first block, the table of these places. */
__asm__(
".text\n"
".macro PIXEL n, holes\n"
"	movb %dl, %ah\n"
"	adcl %ecx, %edx\n"
"	movb %bl, %al\n"
"	adcl %ebp, %ebx\n"
"	movb (%esi,%eax), %al\n"
".if \\holes\n"
"	incb %al\n"			/* a test that keeps the carry */
"	decb %al\n"
"	jz 1f\n"
"	movb %al, \\n(%edi)\n"
"1:\n"
".else\n"
"	movb %al, \\n(%edi)\n"
".endif\n"
".endm\n"
".macro LINES name, holes\n"
"	.p2align 4\n"
"	.hidden \\name\n"
"	.globl \\name\n"
"	.type \\name, @function\n"
"\\name:\n"
"	pushl %ebp\n"
"	pushl %ebx\n"
"	pushl %esi\n"
"	pushl %edi\n"
"	movl 20(%esp), %ebp\n"
"	call 2f\n"
"2:	popl %eax\n"
"	addl $\\name\\()_places - 2b, %eax\n"
"	subl $20, %esp\n"
"	movl %eax, 16(%esp)\n"
"	movl %ebp, (%esp)\n"
"	.p2align 4\n"
"3:	movl 32(%ebp), %ecx\n"		/* the ends of the line */
"	movl (%ebp), %edx\n"
"	sarl $16, %ecx\n"
"	movl 36(%ebp), %eax\n"
"	sarl $16, %edx\n"
"	movl 84(%ebp), %edi\n"
"	movl 4(%ebp), %ebx\n"
"	addl %edi, %ecx\n"
"	subl %edx, %ecx\n"
"	jle 8f\n"
"	movl %edx, 88(%ebp)\n"
"	movl 80(%ebp), %esi\n"
"	subl %ebx, %eax\n"		/* du */
"	addl %eax, %eax\n"
"	movl (%esi,%ecx,4), %esi\n"
"	movl %ecx, 92(%ebp)\n"
"	imull %esi\n"
"	movl %edx, %edi\n"
"	movl 40(%ebp), %eax\n"		/* dv */
"	shrl $31, %edx\n"
"	movl 8(%ebp), %ecx\n"
"	addl %edx, %edi\n"
"	subl %ecx, %eax\n"
"	addl %eax, %eax\n"
"	imull %esi\n"
"	movl %ecx, %esi\n"
"	movl %edx, %ecx\n"
"	shrl $31, %edx\n"
"	movl 88(%ebp), %eax\n"
"	addl %edx, %ecx\n"
"	movl 92(%ebp), %edx\n"
".if \\holes == 0\n"
"	addl %edi, %ebx\n"		/* the right end shows its corner exactly */
"	addl %ecx, %esi\n"
".endif\n"
"	addl %eax, %edx\n"		/* eax to edx: pixels; ebx, esi: u, v; edi, ecx: du, dv */
"	testl %eax, %eax\n"
"	js 6f\n"
"4:	cmpl 72(%ebp), %edx\n"
"	jg 7f\n"
"5:	subl %eax, %edx\n"
"	jle 9f\n"
"	addl 68(%ebp), %eax\n"
"	addl $7, %edx\n"
"	movl %edx, 92(%ebp)\n"
"	andl $7, %edx\n"		/* 7 - pixels to leave out in the first block */
"	leal -7(%eax,%edx), %eax\n"
"	movl %eax, 96(%ebp)\n"
"	movl 16(%esp), %eax\n"
"	movl (%eax,%edx,4), %edx\n"
"	addl %eax, %edx\n"
"	movl 92(%ebp), %eax\n"
"	shrl $3, %eax\n"
"	movl %edx, 12(%esp)\n"
"	movl %eax, 4(%esp)\n"
"	movl %ebx, %eax\n"
"	movl %esi, %edx\n"
"	shll $16, %eax\n"
"	shrl $16, %edx\n"
"	andl $255, %edx\n"
"	shrl $16, %ebx\n"
"	orl %eax, %edx\n"
"	andl $255, %ebx\n"
"	shll $16, %esi\n"
"	movl %ecx, %eax\n"
"	orl %esi, %ebx\n"
"	movl %edi, %esi\n"
"	shrl $16, %ecx\n"
"	andl $255, %ecx\n"
"	shll $16, %esi\n"
"	orl %esi, %ecx\n"
"	shrl $16, %edi\n"
"	movl 76(%ebp), %esi\n"
"	shll $16, %eax\n"
"	andl $255, %edi\n"
"	movl %eax, 8(%esp)\n"
"	orl %edi, %eax\n"
"	movl 96(%ebp), %edi\n"
"	movl %eax, %ebp\n"
"	xorl %eax, %eax\n"
"	addl 8(%esp), %ebx\n"		/* the first carry */
"	jmp *12(%esp)\n"
"6:	movl %edx, 92(%ebp)\n"		/* begins left of the picture */
"	negl %eax\n"
"	movl %edi, %edx\n"
"	imull %eax, %edx\n"
"	addl %edx, %ebx\n"
"	imull %ecx, %eax\n"
"	addl %eax, %esi\n"
"	xorl %eax, %eax\n"
"	movl 92(%ebp), %edx\n"
"	jmp 4b\n"
"7:	movl 72(%ebp), %edx\n"		/* ends right of it */
"	jmp 5b\n"
"8:	je 9f\n"
"	movl $1, %eax\n"
"	jmp 99f\n"
"	.p2align 4\n"
"10:	PIXEL 0, \\holes\n"
"11:	PIXEL 1, \\holes\n"
"12:	PIXEL 2, \\holes\n"
"13:	PIXEL 3, \\holes\n"
"14:	PIXEL 4, \\holes\n"
"15:	PIXEL 5, \\holes\n"
"16:	PIXEL 6, \\holes\n"
"17:	PIXEL 7, \\holes\n"
"	leal 8(%edi), %edi\n"
"	decl 4(%esp)\n"
"	jnz 10b\n"
"	movl (%esp), %ebp\n"
"9:	movl (%ebp), %eax\n"		/* the next line */
"	movl 12(%ebp), %ebx\n"
"	movl 4(%ebp), %ecx\n"
"	movl 16(%ebp), %edx\n"
"	addl %ebx, %eax\n"
"	addl %edx, %ecx\n"
"	movl %eax, (%ebp)\n"
"	movl %ecx, 4(%ebp)\n"
"	movl 8(%ebp), %eax\n"
"	movl 20(%ebp), %ebx\n"
"	movl 32(%ebp), %ecx\n"
"	movl 44(%ebp), %edx\n"
"	addl %ebx, %eax\n"
"	addl %edx, %ecx\n"
"	movl %eax, 8(%ebp)\n"
"	movl %ecx, 32(%ebp)\n"
"	movl 36(%ebp), %eax\n"
"	movl 48(%ebp), %ebx\n"
"	movl 40(%ebp), %ecx\n"
"	movl 52(%ebp), %edx\n"
"	addl %ebx, %eax\n"
"	addl %edx, %ecx\n"
"	movl %eax, 36(%ebp)\n"
"	movl %ecx, 40(%ebp)\n"
"	movl 68(%ebp), %eax\n"
"	movl 72(%ebp), %ebx\n"
"	addl %ebx, %eax\n"
"	movl 64(%ebp), %ecx\n"
"	movl %eax, 68(%ebp)\n"
"	decl %ecx\n"
"	movl %ecx, 64(%ebp)\n"
"	jnz 3b\n"
"	xorl %eax, %eax\n"
"99:	addl $20, %esp\n"
"	popl %edi\n"
"	popl %esi\n"
"	popl %ebx\n"
"	popl %ebp\n"
"	ret\n"
"	.p2align 2\n"
"\\name\\()_places:\n"			/* index = (pixels - 1) & 7 */
"	.long 17b - \\name\\()_places, 16b - \\name\\()_places, 15b - \\name\\()_places, 14b - \\name\\()_places\n"
"	.long 13b - \\name\\()_places, 12b - \\name\\()_places, 11b - \\name\\()_places, 10b - \\name\\()_places\n"
".endm\n"
"	LINES spans_lines, 0\n"
"	LINES spans_lines_holes, 1\n");
#else
#define spans_lines(p) lines_c(p, 0)
#define spans_lines_holes(p) lines_c(p, 1)
#endif

void spans_polygon(const struct spans_state *s, const int (*at)[2], int n, const int *u, const int *v,
		   const unsigned char *form, int holes)
{
	int left = at[0][0], right = left, high = at[0][1], low = high, top = 0, y, i, first = 1, wild, uv[2][8];
	struct polygon p;
	struct edge *e = p.e;

	if (!part[1]) {
		for (i = MOST - 1; i > 1; i--)
			part[i] = 0x80000000u / i;
		part[1] = 0x7fffffff;
	}
	for (i = 1; i < n; i++) {
		if (at[i][0] > right)
			right = at[i][0];
		else if (at[i][0] < left)
			left = at[i][0];
		if (at[i][1] > low)
			low = at[i][1];
		else if (at[i][1] < high)
			high = at[i][1], top = i;
	}
	if (right < 0 || low < 0 || left >= s->width || high >= s->height || high == low)
		return;
	wild = right - left >= MOST - 8 || left < -8000 || right > 8000;
	/* After 256 pixels the assembly can be 1/65536 too far. */
	if (right - left > 240 && !wild && n <= 8) {
		for (i = 0; i < n; i++) {
			uv[0][i] = u[i] - ((u[i] & 0xffff) >= 0xfffc ? 4 : 0);
			uv[1][i] = v[i] - ((v[i] & 0xffff) >= 0xfffc ? 4 : 0);
		}
		u = uv[0];
		v = uv[1];
	}
	p.width = s->width;
	p.form = form;
	p.part = part;
	p.more = holes;
	y = high;
	e[0].corner = e[1].corner = top;
	e[0].lines = e[1].lines = 0;
	for (;;) {
		if (y == low) {	/* the last line has the ends of both edges */
			if (holes)
				return;
			e[0].lines = e[1].lines = 1;
		}
		for (i = 0; i < 2; i++)
			while (!e[i].lines) {
				int c = e[i].corner, next = i ? (c ? c - 1 : n - 1) : c + 1 == n ? 0 : c + 1, far;

				if (c == e[!i].corner && !(first && c == top))
					return;
				far = at[next][1] - y;
				if (y < 0) {	/* above the state */
					if (at[next][1] <= 0) {
						if (at[next][1] < at[c][1])
							return;
						e[i].corner = next;
						continue;
					}
					far = at[next][1];
				}
				if (far < 0 && !holes)
					return;
				if (far <= 0) {
					e[i].x = (at[next][0] << 16) | (i && !holes ? 0xffff : 0);
					e[i].u = u[next];
					e[i].v = v[next];
					e[i].corner = next;
					if (next == top)
						return;
					first = 0;
					continue;
				}
				follow(&e[i], at, u, v, next, i, holes);
				if (at[c][1] < 0 && y < 0)
					down(&e[i], -at[c][1]);
				e[i].lines = far;
			}
		first = 0;
		if (y < 0)
			y = 0;
		i = e[0].lines < e[1].lines ? e[0].lines : e[1].lines;
		if (i > s->height - y)
			i = s->height - y;
		e[0].lines -= i;
		e[1].lines -= i;
		p.lines = i;
		p.row = s->to + y * s->width;
		if (wild ? lines_c(&p, holes) : holes ? spans_lines_holes(&p) : spans_lines(&p))
			return;
		y += i;
		if (y >= s->height || y > low)
			return;
	}
}
