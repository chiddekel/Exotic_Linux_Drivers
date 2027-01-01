<div align="center">

# Potok

**Games describe the next picture. The machine finds out how to make it.**

A small graphics abstraction for very old hardware, and the Linux driver that runs it<br>
on an S3 ViRGE: a 3D card of the mid-1990s with 2 MiB of memory.

![Linux 3.2, x86](https://img.shields.io/badge/Linux-3.2%20x86-58a6ff)
![Language: C](https://img.shields.io/badge/language-C-58a6ff)
![Video memory: 2 MiB](https://img.shields.io/badge/video%20memory-2%20MiB-d29922)
![Tested in 86Box only](https://img.shields.io/badge/tested-86Box%20only-orange)

[Idea](#the-idea) · [Up: games](#up-the-games) · [Potok](#the-middle-potok) · [Down: hardware](#down-the-hardware) · [Try it](#try-it) · [Install](#install-on-a-real-debian) · [Documents](#documents)

<img src="docs/img/level.png" alt="Four pictures of the playable level: brick corridors in different colours, and crystals to collect">

<sub>The playable level of this project, drawn by the CPU executor.</sub>

</div>

## The idea

A graphics program usually tells a card what to do: set this register, send that triangle, wait.
Here a game says only **what changes**:

```
next state = transition(state, links)
```

The word *potok* is Polish for a stream. It is the one abstraction that games see. Everything above
it is a game, everything below it is a way to carry the transition out.

<div align="center">
<img src="docs/img/stack.svg" width="820" alt="Four kinds of games stand on Potok. Below it are the ViRGE executor with vs3d.ko and the card, and the CPU executor">
</div>

## Up: the games

No game here knows which card is in the machine. How much it gains depends on what it can tell Potok:

| Game | What it gives to Potok | Who draws the polygons | Pictures/s |
|---|---|---|---:|
| Our 3D level, `.PTK` scenes | textures and triangles | **ViRGE** | not measured here |
| Tomb Raider demo | its list of polygons | **ViRGE** | 29, its own limit; 59 without it |
| Whiplash demo | its textured polygons, then the picture | CPU, with the faster loops of Potok | 30 to 36 |
| Descent II demo | the finished picture | the game, on the CPU | 35 to 42 |
| Terminal Velocity | the finished picture | the game, on the CPU | 33 to 54 |

The DOS games are the original programs. They run in DOSEMU and still believe in a VGA card; a plugin
joins them to Potok. Each game has to be studied before it can hand over polygons. Until then its
finished picture goes through Potok, without 3D from the card.

<sub>Measured in 86Box (Pentium 133, ViRGE 2 MiB), not on a real card. Method and details:
<a href="docs/games.md">docs/games.md</a>. No game files are part of this repository.</sub>

## The middle: Potok

Five words are enough:

| Word | Meaning |
|---|---|
| **State** | the picture, 320x240: the present one and the next one |
| **Form** | information that links use: a texture of 128x128, or a whole earlier state |
| **Link** | a triangle of the state, a form and a law |
| **Law** | how they meet: colour, form, light, holes, mix, recall |
| **View** | the finished state moved or enlarged, without drawing it again |

One picture is one transition:

```c
struct potok *p = potok_open(&potok_virge, NULL);   /* or &potok_cpu */
int brick = potok_form(p, pixels);

potok_begin(p);
struct potok_link *l = potok_link(p, POTOK_LIGHT, brick);
/* ... fill l->p[0..2]: place, texture position and light of each corner ... */
if (potok_commit(p))
    puts("this transition did not happen");

potok_close(p);
```

What a game can rely on:

- **Order has a meaning.** Later links lie over earlier ones.
- **Nothing is wrong in silence.** What an executor cannot do, `potok_commit()` reports.
- **Forms can follow from forms.** `potok_relate()` computes one from a pattern and up to three others by
  any bitwise law. A compiler finds the shortest way for all 65,536 laws.
- **The past is a form, too.** `potok_keep()` keeps the last state. Tomb Raider uses it for the dimmed
  background of its inventory.

The whole interface is one commented file: [`potok/potok.h`](potok/potok.h).

## Down: the hardware

The same transition, one floor lower each time:

| Floor | What it does |
|---|---|
| **Executor** [`potok/virge.c`](potok/virge.c) | turns links into triangles, laws between forms into blits, and keeps unchanged forms in video memory |
| **Library** [`lib/`](lib) | computes the triangle parameters, manages 48 texture slots, builds the command packets |
| **Driver** [`driver/`](driver) | `vs3d.ko`: checks every command, queues frames, feeds the card by DMA, shows a picture at the retrace |
| **Card** S3 ViRGE 86C325 | its 3D engine draws, its 2D engine computes and copies inside the video memory, its scanout moves the view |

How Potok meets the silicon:

| In Potok | On the ViRGE |
|---|---|
| state | one of two buffers |
| form | a texture slot of 32 KiB |
| link | a triangle of the 3D engine |
| law between forms | raster operations of the 2D engine |
| kept state | a copy that never passes the processor |
| view | scanout registers, changed at each retrace |

That is how 16 MiB of textures pass through a card with 2 MiB: one picture uses at most 24 forms, and
only missing ones travel over the PCI bus.

**The card can be replaced.** `potok/cpu.c` carries out the same transitions with the processor alone. It
shares no drawing code with the card and is the reference for the tests. `make check` refuses a game or
an engine that goes around Potok to the card.

## Try it

On any Linux machine with a C compiler and Python 3, without the card:

```sh
make check      # all host tests; also packs the level into build/level01.v3d
```

In the emulator; this needs podman and a directory with 86Box, see `VIRGE_EMULATOR_DIR` in the
[`Makefile`](Makefile):

```sh
make triangle      # the first triangle
make walktest      # the level plays itself
make tombraider    # also: descent2, velocity, whiplash; with your own copies of the games
```

## Install on a real Debian

> [!WARNING]
> **Nobody has run this on a real card yet.** Everything above was seen in a patched 86Box, which does not
> model the time of PCI transfers and drawing. The driver sets a video mode and writes registers. Use a
> test machine without important data, and have a second way in: a serial console or SSH.

### What you need

| Part | Required |
|---|---|
| Card | S3 ViRGE **86C325**, PCI, 2 MiB. The DX, GX and VX are not supported |
| Processor | Pentium or later, 32-bit Debian |
| System | **Debian 7 (wheezy), i386**, kernel `3.2.0-4-486`. Newer kernels are not supported |
| Memory | 64 MiB is what was tested in the emulator |
| Monitor | 31.5 kHz, 60 Hz: any VGA monitor |
| BIOS | "Assign IRQ for VGA" switched on |

Check the card and the kernel first. Without this line for the card, stop here:

```sh
lspci -nn | grep 5333:5631
uname -r                       # 3.2.0-4-486
```

### 1. Debian 7

Install from the [archived i386 CD](https://cdimage.debian.org/mirror/cdimage/archive/7.11.0/i386/iso-cd/)
(`debian-7.11.0-i386-netinst.iso`), without a desktop. The normal mirrors no longer carry this version, so
point `apt` to the archive. As root:

```sh
cat > /etc/apt/sources.list <<'EOF'
deb http://archive.debian.org/debian wheezy main contrib
deb http://archive.debian.org/debian-security wheezy/updates main
EOF
echo 'Acquire::Check-Valid-Until "false";' > /etc/apt/apt.conf.d/99archive
apt-get update
apt-get install linux-image-3.2.0-4-486 linux-headers-3.2.0-4-486 gcc make libc6-dev pciutils
```

Reboot into that kernel if `uname -r` shows another one. Debian 7 gets no security updates: keep the
machine off the open internet.

### 2. Build

Get the sources on a newer computer, because the old system may not reach GitHub, and copy
`projects/virge-stream3d` over. Then choose one way:

```sh
make in-guest-env build/level01.v3d    # on the Debian 7 machine; slow on a Pentium
make guest                             # or on a newer Linux with podman
```

After `make guest`, copy the directory again, now with `build/` in it.

### 3. Install

As root, in the same directory:

```sh
make install        # its last step, depmod, takes some minutes on a Pentium
```

| What | Where |
|---|---|
| `vs3d.ko` | `/lib/modules/3.2.0-4-486/extra/` |
| `vs3d-walk`, `vs3d-triangle`, `vs3d-test` and the other programs | `/usr/local/bin/` |
| the level | `/usr/local/share/vs3d/level01.v3d` |
| `blacklist s3fb`, `blacklist vs3d` | `/etc/modprobe.d/vs3d-blacklist.conf` |

The second blacklist line is there for your safety: Linux does not load the driver only because it finds
the card, so a first start that hangs does not come back with each boot. Also remove any `vga=` option from
the boot loader.

### 4. First start

Stop at the first step that fails, and keep the output of `dmesg`:

```sh
modprobe vs3d && dmesg | grep vs3d     # "S3 ViRGE rev ..., BAR 0 at ..., IRQ ..."
vs3d-triangle 3 triangle.ppm           # two triangles for 3 seconds, then text again
(cd build && ./vs3d-test --quick .)    # must end with fail=0
vs3d-walk /usr/local/share/vs3d/level01.v3d    # arrows to walk, Esc to leave
```

If the screen stays in graphics mode, type `vs3d-restore` blind or over the second console. The full
order of tests and measurements is in [docs/real-hardware.md](docs/real-hardware.md).

### 5. Start it with the machine

Only after everything above worked:

```sh
echo vs3d >> /etc/modules
```

To get the text console and X on the card through `/dev/fb0` as well:

```sh
echo 'options vs3d fb=1 mode=800x600-16@60' > /etc/modprobe.d/vs3d.conf
```

### If something goes wrong

| Message in `dmesg` | What to do |
|---|---|
| `no usable S3 ViRGE 86C325` | another chip, or an earlier line says why |
| `BAR 0 is in use` | `rmmod s3fb`, and no `vga=` boot option |
| `no aligned 64 KiB for the DMA ring` | memory is fragmented: load the driver at boot (step 5) |
| `no interrupt` | only a warning; switch on "Assign IRQ for VGA" in the BIOS |
| `Unknown symbol save_vga` | use `modprobe vs3d`, or load `svgalib` before `insmod` |

More in [docs/errors.md](docs/errors.md). To remove everything: delete `vs3d` from `/etc/modules` and
`/etc/modprobe.d/vs3d.conf` if you made it, reboot, and run `make uninstall`.

**DOS games** need DOSEMU 1.4 from Debian (`contrib`) and our plugin, built with `make dosemu` on the newer
computer. [`dosemu/game.sh`](dosemu/game.sh) shows how a game is started.

Do you own a ViRGE 86C325? A report from a real card is the most useful contribution there is.

## Documents

| Read | To learn about |
|---|---|
| [Games](docs/games.md) | how each DOS game was joined to Potok, and what was measured |
| [Engine](docs/engine.md) | streaming world, level compiler, moved pictures, `.PTK` scenes |
| [Relations](docs/relations.md) | laws between forms and their shortest plans |
| [Measuring](docs/measuring.md) | five ways to move data, the decision rule, roadmap |
| [Registers](docs/registers.md) | the card, and where the data book and the emulator differ |
| [Real hardware](docs/real-hardware.md) | the first run on a card, step by step |
| [Console, X and DOSBox](docs/linux-and-dosbox.md) | `/dev/fb0` and DOS programs made for S3d |
| [Errors](docs/errors.md) | messages and what to do |

<details>
<summary><b>Where things are</b></summary>

| Path | Content | License |
|---|---|---|
| `potok/` | the abstraction and its executors | MIT |
| `potok/relation.*`, `tools/relcompile.c`, `bench/relate.c`, `tests/plans.c` | relation compiler, its tests and measurement | GPL-2.0-only |
| `potok/picture.*` | finished pictures of DOS games | GPL-2.0-or-later |
| `driver/` | `vs3d.ko` for kernel 3.2 | GPL-2.0 |
| `lib/` | triangle setup, texture slots, frames | MIT |
| `engine/`, `demos/` | streaming engine, `.PTK`, Tomb Raider polygons, the level | MIT |
| `dosemu/`, `dosbox/` | joins DOS programs to Potok and to the card | GPL-2.0-or-later |
| `tests/`, `bench/`, `tools/` | host and guest tests, measurement, compilers | MIT |
| `research/`, `prototypes/` | the experiments that led here | see each file |

Each file names its license. `potok/virge.c` is MIT but needs the relation compiler, so programs built
with it are GPL-2.0-only as a whole.

</details>

## Thanks

To [86Box](https://github.com/86Box/86Box) for a card that can be looked into, to the Linux
[s3fb](https://github.com/torvalds/linux/blob/master/drivers/video/fbdev/s3fb.c) driver, to the
[S3 ViRGE DRI project](https://dri.freedesktop.org/wiki/S3Virge/), and to
[Making Crash Bandicoot](https://blog.mascherato.com/2011/02/04/making-crash-bandicoot-part-3/) for the
idea that a small memory is a budget.

Part of [Exotic_Linux_Drivers](https://github.com/chiddekel/Exotic_Linux_Drivers). Independent research, not
affiliated with S3 Graphics or the makers of the games named here.
