/* SPDX-License-Identifier: GPL-2.0-or-later
 * S3 ViRGE (86C325) for svga_virge: the S3 emulation of DOSBox plus a PCI device and the
 * 2D/3D engine. The engine is not emulated. Its registers go to the real card through the
 * vs3d driver (/dev/vs3d), and while a program uses it, the video memory of the DOS machine
 * is the memory of the card and the card shows the picture itself.
 * VIRGE_TRACE=1 prints the engine use and works without a card (nothing is drawn). */
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include "dosbox.h"
#include "callback.h"
#include "control.h"
#include "inout.h"
#include "mem.h"
#include "paging.h"
#include "regs.h"
#include "vga.h"
#include "../ints/int10.h"
#include "vs3d_ioctl.h"
#include "vs3d_regs.h"

#define PCI_ID 0x56315333u
#define BATCH_DW 2048		/* commands reach the card at the latest after this many */
#define NREGS ((ENGINE_LAST - ENGINE_FIRST) / 4 + 1)

static int fd = -1;
static bool present, trace, active, failed;
static Bit8u *card, *own;
static Bit32u start, fence;
static Bit32u reg[NREGS];
static Bit32u streams[0x80 / 4];	/* MM8180-MM81FC, of which only the screen start is used */
static Bit32u batch[BATCH_DW + 80], used, packet;	/* packet: index of the open header */
static Bitu status_reads;
static Bit32u flips, triangles, pixels;	/* since the start of the 3D stream, for the log */
static double since, waited;
static Bit32u pci_addr, pci_bar = 0xC0000000u;
static Bit32u seen_frames, seen_execs, seen_cmd[32];

bool VIRGE_Present(void) { return present; }
bool VIRGE_Active(void) { return active; }

/* The limit "maxmode": larger graphics modes do not exist for the BIOS and for VESA. */
bool VIRGE_AcceptsMode(Bitu mode) {
	unsigned w, h;
	if (!virge_machine) return true;
	Section_prop *s = static_cast<Section_prop *>(control->GetSection("dosbox"));
	if (sscanf(s->Get_string("maxmode"), "%ux%u", &w, &h) != 2) return true;
	for (VideoModeBlock *m = ModeList_VGA; m->mode != 0xffff; m++)
		if (m->mode == mode)
			return m->type == M_TEXT || (m->swidth <= w && m->sheight <= h);
	return true;
}

static double seconds(void) {
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec + t.tv_nsec * 1e-9;
}

static void lost(const char *what) {
	LOG_MSG("VIRGE: %s: %s", what, strerror(errno));
	failed = true;
}

/* Complete the last packet: the driver wants two registers at least. The neighbour gets the
 * value it already has, and never is a register that starts the engine. */
static void close_packet(void) {
	if (!packet) return;
	Bit32u *p = &batch[packet - 1];
	if (PKT_LEN(*p) == 1) {
		Bit32u r = PKT_REG(*p), next = (r + 4) & 0xff, v = p[1];
		if (next == 0x00 || next == 0x7c || r == 0xa508 || r == 0xa50c || r == ENGINE_LAST) {
			p[0] = PKT(r - 4, 2);
			p[1] = r == ENGINE_FIRST ? 0 : reg[(r - 4 - ENGINE_FIRST) / 4];
			p[2] = v;
		} else {
			p[0] = PKT(r, 2);
			p[2] = reg[(r + 4 - ENGINE_FIRST) / 4];
		}
		used++;
	}
	packet = 0;
}

/* First byte of the picture: from the streams processor if the program has switched it on. */
static Bit32u screen_start(void) {
	if ((vga.s3.misc_control_2 & 0x0c) == 0x0c)
		return streams[(streams[0x4c / 4] & 1 ? 0x44 : 0x40) / 4] & (VS3D_VRAM_BYTES - 8);
	return (vga.config.display_start << 2) & (VS3D_VRAM_BYTES - 1);
}

/* Shows the buffer that the program has selected. Commands given after this wait in the
 * driver until the screen has really changed. */
static bool flip(void) {
	Bit32u now = screen_start();
	if (!active || now == start) return false;
	start = now;
	flips++;
	if (ioctl(fd, VS3D_GUEST_FLIP, &now)) lost("start address");
	return true;
}

static void flush(void) {
	close_packet();
	if (!used) return;
	flip();
	if (active) {
		struct vs3d_submit s;
		memset(&s, 0, sizeof(s));
		s.cmds = (Bit32u)(unsigned long)batch;
		s.bytes = used * 4;
		s.flags = VS3D_SUBMIT_DMA | VS3D_SUBMIT_IRQ;
		s.timeout_ms = 3000;
		int ret;
		while ((ret = ioctl(fd, VS3D_SUBMIT, &s)) && errno == EINTR);
		if (ret) {
			LOG_MSG("VIRGE: driver error %u, dword %u, register %x, value %x",
				s.err_code, s.err_dword, s.err_reg, s.err_value);
			lost("commands");
		} else fence = s.fence;
	}
	used = 0;
}

static void finish(void) {
	flush();
	if (!active || !fence) return;
	struct vs3d_wait w;
	double from = seconds();
	int ret;
	do {
		memset(&w, 0, sizeof(w));
		w.fence = fence;
		w.flags = 0;	/* a DOS program would also only look again and again */
		w.timeout_ms = 3000;
	} while ((ret = ioctl(fd, VS3D_WAIT, &w)) && errno == EINTR);
	if (ret) lost("wait");
	waited += seconds() - from;
	fence = 0;
}

static void enter(void) {
	struct vs3d_guest g;
	switch (vga.mode) {
	case M_LIN15: g.bits = 15; break;
	case M_LIN16: g.bits = 16; break;
	case M_LIN32: g.bits = 32; break;
	default:
		LOG_MSG("VIRGE: the engine is not used in this video mode (%d)", vga.mode);
		failed = true;
		return;
	}
	g.width = CurMode->swidth;
	g.height = CurMode->sheight;
	g.pitch = vga.config.scan_len * 8;
	g.start = screen_start();
	if (g.start + g.pitch * g.height > VS3D_VRAM_BYTES)
		g.start = 0;	/* left over from the last program; this one has not set it yet */
	start = g.start;
	LOG_MSG("VIRGE: 3D stream %ux%ux%u, pitch %u", g.width, g.height, g.bits, g.pitch);
	if (fd < 0) {
		failed = true;
		return;
	}
	if (ioctl(fd, VS3D_GUEST_MODE, &g)) { lost("video mode"); return; }
	if (!card) {
		void *p = mmap(0, VS3D_VRAM_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (p == MAP_FAILED) {
			lost("mmap");
			ioctl(fd, VS3D_RESTORE_MODE);
			return;
		}
		card = (Bit8u *)p;
	}
	memcpy(card, vga.mem.linear, VS3D_VRAM_BYTES);
	own = vga.mem.linear;
	vga.mem.linear = card;
	active = true;
	flips = triangles = pixels = 0;
	waited = 0;
	since = seconds();
	PAGING_ClearTLB();
}

/* Back to the screen of DOSBox. Called for every change of the video mode. */
void VIRGE_Leave(void) {
	failed = false;
	if (!active) { used = packet = 0; return; }
	finish();
	memcpy(own, card, VS3D_VRAM_BYTES);
	vga.mem.linear = own;
	active = false;
	ioctl(fd, VS3D_RESTORE_MODE);
	PAGING_ClearTLB();
	double t = seconds() - since;
	LOG_MSG("VIRGE: 2D stream. %u pictures, %u triangles and %u KB of pixels from the CPU in %.1f s: %.1f per second, %.0f%% waiting for the card",
		flips, triangles, pixels / 1024, t, flips / t, waited * 100 / t);
}

/* Once per frame of the DOS machine, when a VGA takes a new start address. */
void VIRGE_Retrace(void) {
	if (trace && ++seen_frames % 70 == 0 && seen_execs) {
		char s[400]; int n = 0;
		for (int i = 0; i < 32; i++)
			if (seen_cmd[i]) n += snprintf(s + n, sizeof(s) - n, " %d:%u", i, seen_cmd[i]);
		LOG_MSG("VIRGE: %u commands:%s", seen_execs, s);
		seen_execs = 0;
		memset(seen_cmd, 0, sizeof(seen_cmd));
	}
	if (!active) return;
	flush();
	flip();
}

/* A CRTC register with a part of the start address is about to change. */
void VIRGE_BeforeStart(void) {
	if (active) flush();
}

/* A blit whose picture comes from the CPU. DOSBox has the data already, so it writes the
 * pixels itself instead of sending them through the command stream. */
static struct {
	Bit32u cmd, line, have, x, y, w, h;	/* line: bytes of one line in the data */
	Bit8u data[2048 * 3 + 8];
} image;

static Bit32u blt(Bit32u r) { return reg[(r - ENGINE_FIRST) / 4]; }

static void image_start(Bit32u cmd) {
	Bit32u bytes = (cmd >> 2 & 7) + 1, align = 1 << (cmd >> 10 & 3);
	if (bytes > 3) bytes = 3;
	if (align > 4) align = 4;
	/* These pixels do not pass the driver. A command that changes nothing makes them wait
	 * for the new buffer, too. */
	if (!used && flip()) {
		batch[used++] = PKT(0xa4f0, 2);
		batch[used++] = blt(0xa4f0);
		batch[used++] = blt(0xa4f4);
	}
	finish();
	image.cmd = cmd;
	image.x = blt(0xa50c) >> 16 & 0x7ff;
	image.y = blt(0xa50c) & 0x7ff;
	image.w = (blt(0xa504) >> 16 & 0x7ff) + 1;
	image.h = blt(0xa504) & 0x7ff;
	image.line = cmd & (1 << 6) ? (image.w + 7) / 8 : image.w * bytes;
	image.line = (image.line + align - 1) & ~(align - 1);
	image.have = 0;
}

static void image_line(void) {
	Bit32u cmd = image.cmd, bytes = (cmd >> 2 & 7) + 1, rop = cmd >> 17 & 0xff;
	if (bytes > 3) bytes = 3;
	Bit32u mask = 0xffffffu >> (24 - bytes * 8);
	Bit32u fg = blt(0xa4f8) & mask, bg = blt(0xa4f4) & mask;
	Bit32u clip_x = blt(0xa4dc), clip_y = blt(0xa4e0);
	bool clip = cmd & 2, mono = cmd & (1 << 6), transparent = cmd & (1 << 9);
	pixels += image.line;
	Bit32u left = clip ? clip_x >> 16 & 0x7ff : 0, right = clip ? clip_x & 0x7ff : 0x7ff;
	Bit32u row = (blt(0xa4d8) + image.y * (blt(0xa4e4) >> 16 & 0xfff) + image.x * bytes) & (VS3D_VRAM_BYTES - 1);
	if (rop == 0xcc && !mono && !transparent && (cmd & (1 << 25)) &&
	    image.x >= left && image.x + image.w - 1 <= right &&
	    (!clip || (image.y >= (clip_y >> 16 & 0x7ff) && image.y <= (clip_y & 0x7ff))) &&
	    row + image.w * bytes <= VS3D_VRAM_BYTES)
		memcpy(&vga.mem.linear[row], image.data, image.w * bytes);
	else for (Bit32u i = 0; i < image.w; i++) {
		Bit32u x = (cmd & (1 << 25) ? image.x + i : image.x - i) & 0x7ff, s = 0, d = 0;
		if (mono) {
			bool on = image.data[i / 8] >> (7 - i % 8) & 1;
			if (transparent && !on) continue;
			s = on ? fg : bg;
		} else {
			memcpy(&s, &image.data[i * bytes], bytes);
			if (transparent && s == fg) continue;
		}
		if (clip && (x < (clip_x >> 16 & 0x7ff) || x > (clip_x & 0x7ff) ||
			     image.y < (clip_y >> 16 & 0x7ff) || image.y > (clip_y & 0x7ff))) continue;
		Bit32u at = (blt(0xa4d8) + image.y * (blt(0xa4e4) >> 16 & 0xfff) + x * bytes) & (VS3D_VRAM_BYTES - 1);
		if (at + bytes > VS3D_VRAM_BYTES) continue;
		if (rop != 0xcc) {	/* patterns are not used with this kind of blit: P = 0 */
			memcpy(&d, &vga.mem.linear[at], bytes);
			s = (rop & 1 ? ~s & ~d : 0) | (rop & 2 ? ~s & d : 0) |
			    (rop & 4 ? s & ~d : 0) | (rop & 8 ? s & d : 0);
		}
		memcpy(&vga.mem.linear[at], &s, bytes);
	}
	image.y = (cmd & (1 << 26) ? image.y + 1 : image.y - 1) & 0x7ff;
	image.h--;
}

static void image_data(Bit32u v, Bitu len) {
	if (!image.h) return;
	memcpy(&image.data[image.have], &v, 4);
	image.have += len;
	while (image.h && image.have >= image.line) {
		image_line();
		image.have -= image.line;
		memmove(image.data, &image.data[image.line], image.have);
	}
}

static bool is_engine(Bitu port) { return port >= ENGINE_FIRST && port <= ENGINE_LAST + 3; }

bool VIRGE_Write(Bitu port, Bitu val, Bitu len) {
	if (!present) return false;
	if (port >= 0x8504 && port < 0x8508) return true;	/* only polling is offered */
	if (port < 0x8000) {
		image_data(val, len);
		return true;
	}
	if (port >= 0x8180 && port < 0x8200 && len == 4) {
		flush();	/* what belongs to the old picture */
		streams[(port - 0x8180) / 4] = val;
		return true;
	}
	if (port >= 0x8200 && port < 0x8230) return true;	/* memory timing */
	if (!is_engine(port)) {
		if (trace && ((port >= 0x8230 && port < 0x8600 && (port & 0xfff0) != 0x83c0 && (port & 0xfff0) != 0x83d0)))
			LOG_MSG("VIRGE: other write %x = %x (%d)", (unsigned)port, (unsigned)val, (int)len);
		return false;
	}
	Bit32u r = port & ~3, i = (r - ENGINE_FIRST) / 4;
	if (len != 4) {
		Bit32u shift = (port & 3) * 8, mask = (len == 2 ? 0xffffu : 0xffu) << shift;
		val = (reg[i] & ~mask) | ((val << shift) & mask);
	}
	status_reads = 0;
	bool set = (r & 0xff) == 0;
	bool last = r == 0xa50c || (r & 0xff) == 0x7c;
	bool autoexec = i >= 0 && (reg[((r & 0xff00) - ENGINE_FIRST) / 4] & 1);
	if (r >= 0xa500 && ((set && !(val & 1)) || (last && autoexec))) {
		Bit32u cmd = set ? val : reg[((r & 0xff00) - ENGINE_FIRST) / 4];
		if (trace) {
			seen_execs++;
			if (!seen_cmd[cmd >> 27]++) {
				char s[500]; int n = 0;
				for (Bit32u k = 0xd4; k < 0x180; k += 4) {
					Bit32u a = (r & 0xff00) - 0x100 + k;
					Bit32u v = a == r ? val : reg[(a - ENGINE_FIRST) / 4];
					if (v) n += snprintf(s + n, sizeof(s) - n, " %x=%x", a, v);
				}
				LOG_MSG("VIRGE: command %x:%s", cmd, s);
			}
		}
		if (!active && !failed) enter();
		if (r == TY01_Y12 || r == CMD_SET) triangles++;
	}
	reg[i] = val;
	bool image_now = false;
	if ((r == 0xa500 || r == 0xa50c) && (blt(0xa500) & BLT_FROM_CPU) && !(blt(0xa500) >> 27 & 15)) {
		image_now = (r == 0xa500) != (bool)(blt(0xa500) & 1);
		if (r == 0xa500) val = CMD_NOP & ~(1u << 31);	/* the card gets "nothing" for it */
	}
	if (packet && PKT_REG(batch[packet - 1]) + PKT_LEN(batch[packet - 1]) * 4 == r &&
	    PKT_LEN(batch[packet - 1]) < 64)
		batch[packet - 1]++;
	else {
		close_packet();
		batch[used++] = PKT(r, 1);
		packet = used;
	}
	batch[used++] = val;
	if (image_now) image_start(blt(0xa500));
	if (used >= BATCH_DW) flush();
	return true;
}

/* One look at the status asks for room in the FIFO, and there always is. A program that looks
 * again without giving a command waits for the engine. */
bool VIRGE_Read(Bitu port, Bitu len, Bitu &val) {
	if (!present) return false;
	Bit32u v;
	if (port >= 0x8504 && port < 0x8508) {
		bool idle = !used && !fence;
		if (!idle && ++status_reads > 1) {
			finish();
			idle = true;
		}
		v = S3D_ENABLE | (16 << 8) | (idle ? ST_IDLE : 0);
	} else if (is_engine(port)) v = reg[(port - ENGINE_FIRST) / 4];
	else return false;
	v >>= (port & 3) * 8;
	val = len == 4 ? v : len == 2 ? v & 0xffff : v & 0xff;
	return true;
}

static Bit32u config_read(Bitu at) {
	switch (at & 0xfc) {
	case 0x00: return PCI_ID;
	case 0x04: return 0x02000003;
	case 0x08: return 0x03000000 | VIRGE_REV;
	case 0x10: return pci_bar;
	case 0x30: return 0x000c0000;
	case 0x3c: return 0x0000010b;
	}
	return 0;
}

static void config_write(Bitu at, Bitu val, Bitu len) {
	if ((at & 0xfc) != 0x10) return;
	Bit32u shift = (at & 3) * 8, mask = (len == 4 ? ~0u : (1u << (len * 8)) - 1) << shift;
	pci_bar = ((pci_bar & ~mask) | ((Bit32u)val << shift & mask)) & 0xfc000000u;
}

static Bitu read_port(Bitu port, Bitu len) {
	if (port < 0xcfc) return pci_addr;
	if ((pci_addr & 0x80fff800u) != 0x80000000u || (pci_addr & 0x700)) return ~0u;
	return config_read(pci_addr & 0xff) >> ((port & 3) * 8);
}

static void write_port(Bitu port, Bitu val, Bitu len) {
	if (port < 0xcfc) pci_addr = val;
	else if ((pci_addr & 0x80ffff00u) == 0x80000000u)
		config_write((pci_addr & 0xfc) + (port & 3), val, len);
}

/* INT 1Ah AH=B1h. The card is bus 0, device 0, function 0. */
bool VIRGE_PciBios(void) {
	if (!present) return false;
	bool found = false;
	Bit8u call = reg_al & 0x7f;	/* bit 7: the 32-bit variant of the same call */
	switch (call) {
	case 0x01:
		reg_ax = 0x0001;
		reg_bx = 0x0210;
		reg_cl = 0;
		reg_edx = 0x20494350;
		CALLBACK_SCF(false);
		return true;
	case 0x02: found = reg_dx == (PCI_ID & 0xffff) && reg_cx == PCI_ID >> 16 && !reg_si; break;
	case 0x03: found = reg_ecx == 0x030000 && !reg_si; break;
	case 0x08: case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: {
		Bitu len = 1 << (call - 8) % 3, at = reg_di & 0xff;
		Bit32u v = reg_bx ? ~0u : config_read(at) >> ((at & 3) * 8);
		switch (call) {
		case 0x08: reg_cl = v; break;
		case 0x09: reg_cx = v; break;
		case 0x0a: reg_ecx = v; break;
		default: if (!reg_bx) config_write(at, len == 4 ? reg_ecx : len == 2 ? reg_cx : reg_cl, len);
		}
		reg_ah = 0;
		CALLBACK_SCF(false);
		return true;
	}
	default:
		reg_ah = 0x81;
		CALLBACK_SCF(true);
		return true;
	}
	if (found) reg_bx = 0;
	reg_ah = found ? 0 : 0x86;
	CALLBACK_SCF(!found);
	return true;
}

/* Without the driver the machine stays an S3 Trio64, so programs do not look for 3D. */
void VIRGE_Init(void) {
	setvbuf(stdout, 0, _IOLBF, 0);
	trace = getenv("VIRGE_TRACE") != 0;
	fd = open("/dev/vs3d", O_RDWR);
	if (fd < 0) LOG_MSG("VIRGE: /dev/vs3d: %s", strerror(errno));
	present = trace || fd >= 0;
	if (!present) return;
	vga.vmemsize = VS3D_VRAM_BYTES;
	IO_RegisterWriteHandler(0xcf8, write_port, IO_MD);
	IO_RegisterReadHandler(0xcf8, read_port, IO_MD);
	IO_RegisterWriteHandler(0xcfc, write_port, IO_MA, 4);
	IO_RegisterReadHandler(0xcfc, read_port, IO_MA, 4);
	LOG_MSG("VIRGE: S3 ViRGE %s", fd >= 0 ? "through the 3D stream driver" : "without a card");
}
