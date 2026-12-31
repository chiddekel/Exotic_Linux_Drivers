# ViRGE Stream3D

> **A PS1-inspired, memory-bounded 3D graphics stack for legacy S3 ViRGE PCI hardware on Linux.**

![Status: emulator only](https://img.shields.io/badge/status-emulator%20only-orange)
![Platform: Linux x86](https://img.shields.io/badge/platform-Linux%20x86-blue)
![Language: C](https://img.shields.io/badge/language-C-blue)
![VRAM budget: 2 MiB](https://img.shields.io/badge/VRAM%20budget-2%20MiB-purple)

## Why?

Early PC 3D accelerators are often treated as historical curiosities rather than as platforms worth programming directly. ViRGE Stream3D explores a different approach: build the rendering pipeline around the constraints of the hardware instead of trying to reproduce a modern graphics API.

Inspired by the resource streaming, precomputed visibility and carefully budgeted geometry of PlayStation-era games such as Crash Bandicoot, this project aims to make substantial 3D environments practical on a pre-PCI Express computer equipped with an S3 ViRGE PCI graphics card and only **2 MiB (2,097,152 bytes) of video memory**.

This is not a PlayStation emulator, a Crash Bandicoot port, a modern OpenGL implementation, or an attempt to increase physical VRAM. It is an experiment in hardware-native rasterization and predictable resource residency.

## Project status

**Works in an emulator, never tried on a real card.** The kernel module, the library, the streaming
engine, the offline world compiler and a small playable level draw correct images in a patched
86Box. There are no performance results from real hardware, so milestones M0 and M6 stay open; see
the roadmap.

## Proof of concept

*Same hardware. Different data flow.* Can an unchanged computer draw the same scene faster if only
the flow of data between CPU, memory, PCI and card is organized differently? Five mechanisms, each
with its own switch:

| # | Mechanism | Baseline | New |
|---|---|---|---|
| 1 | command DMA ring | `submit=paced`: CPU writes registers when the FIFO has room | `submit=dma` |
| 2 | asynchronous submission | `frames=1` | `frames=2`: prepare one frame while the other is drawn |
| 3 | texture management | `tex=reload`: upload each texture once per frame | `tex=cache`, `tex=prefetch` |
| 4 | less waiting | `wait=poll` | `wait=irq` |
| 5 | overlap of transfer and drawing | `upload=idle` | `upload=overlap` |

`vs3d-bench --list` prints the 15 configurations: BASE, one mechanism added (`+1` to `+5`), all
(`ALL`), and all but one (`ALL-1` to `ALL-5`). All of them must draw identical bytes.

### Try it

```sh
make check      # host only: C compiler and Python 3, a few seconds
make triangle   # builds the module, starts the emulator, draws two triangles
make walktest   # the playable level, without a player
make widetest   # pictures that the card moves between two frames
make potoktest  # a .PTK scene, compared with the host
make autotest   # all driver tests, normal and slow emulated card
make soak       # 32,000 frames; takes hours
```

All but the first need podman and the `emulator` directory, by default `../../../emulator`; set
`VIRGE_EMULATOR_DIR` for another place. `make check` ends with:

```text
VS3D-RESULT pass=5159 fail=0
...
VS3D-RESULT pass=1775 fail=0
report.py: 14 of 14 checks passed
```

In the guest or on a real machine, as root:

```sh
modprobe svgalib && insmod ./vs3d.ko
./vs3d-corridor virge medium 500
./vs3d-bench --config ALL-3 --scene medium --runs 10 --out report.json
```

`demos/triangle.c` is the commented example for the library.

### Decision rule

Fixed before any measurement on a real card. The outcome is the elapsed time of 1,000 frames after
100 warm-up frames, at least 10 interleaved runs per configuration.

- *Gain*: median at least 5% lower, and the 95% bootstrap interval excludes zero.
- *Confirmed* for a scene: ALL is a gain against `+3` (texture cache alone) and against BASE.
- *Rejected*: the whole interval of ALL against `+3` is below 5%. Otherwise *inconclusive*.

`tools/report.py` applies the rule and gives no verdict for emulator reports. An emulator does not
model PCI transfer cost or fill rate.

### Files

| Path | Content | License |
|---|---|---|
| `driver/` | `vs3d.ko` for kernel 3.2: ring, frame queue, validation, mode set, reset | GPL-2.0 |
| `potok/` | what games see, and its executors | MIT |
| `potok/relation.*`, `tools/relcompile.c`, `bench/relate.c`, `tests/plans.c` | relation compiler from the Potok prototypes, its tests and measurement | GPL-2.0-only |
| `potok/picture.*` | finished pictures of DOS games | GPL-2.0-or-later |
| `lib/` | `libvs3d`: triangle setup, texture cache, frames | MIT |
| `engine/` | visibility, streaming from disk, drawing; the world file format | MIT |
| `tools/compile.c` | offline world compiler | MIT |
| `demos/`, `bench/`, `tests/`, `tools/` | examples, game, measurement, host and guest tests, report | MIT |
| `dosbox/` | patch and ViRGE device for DOSBox 0.74 | GPL-2.0-or-later |
| `research/148/` | experiments behind the moved pictures; `PAPER.md` is the summary (Polish) | MIT |
| `docs/registers.md` | registers, sources, differences between data book and emulator | |
| `docs/relations.md` | laws between forms: plans, measurement, what came from the prototypes | |
| `docs/games.md` | DOS games and Tomb Raider | |
| `docs/errors.md` | messages, ioctl errors, next steps | |
| `docs/real-hardware.md` | checklist for the first run on a card | |

## Design principles

- Hardware-first: use the ViRGE triangle rasterizer rather than silently falling back to CPU rendering.
- Hard VRAM limit: all framebuffers, textures, depth buffers, alignment padding and reserved regions must fit in the detected memory and within the 2 MiB project cap.
- Stream assets, not framebuffers: keep world geometry and compressed assets in system RAM or on disk; submit triangle parameters and upload only necessary textures.
- Move work offline: bake visibility, static lighting, levels of detail and sector dependencies on a modern development machine.
- Predictable frame costs: bound uploads, triangle submission, screen coverage and cache churn.
- Minimal dependencies: favor a small C runtime and a custom API, with no requirement for Mesa, X11 or a desktop environment.
- Measure before optimizing: use real hardware timings to decide whether affine mapping, fixed-point math, depth buffering or alternative paths are worthwhile.

## Target platform

| Component | Initial design target |
| --- | --- |
| Graphics | S3 ViRGE 86C325 PCI, subject to PCI ID and register verification |
| Video memory | 2 MiB |
| CPU | Intel Pentium-class x86, approximately 100–166 MHz |
| System RAM | 16–32 MiB |
| OS | Minimal 32-bit Linux; exact kernel/toolchain to be selected after CPU compatibility checks |
| Display | 320×240, 16-bit preferred; 400×300 optional if mode and pitch are supported |
| Rendering | Opaque hardware triangles, flat/Gouraud color, small textures |
| Frame rate | 25–30 FPS stretch goal; no guarantee |

ViRGE/DX, GX and other variants are future candidates, not currently supported devices.

## Architecture

```mermaid
flowchart TD
    A["Offline world compiler"] --> B["Sector packages / baked visibility"]
    B --> C["Disk and RAM streaming"]
    C --> D["Visibility, LOD and texture cache"]
    D --> E["CPU transforms, clipping and triangle setup"]
    E --> F["Validated command submission"]
    F --> G["PCI / MMIO / FIFO"]
    G --> H["S3 ViRGE hardware rasterizer"]
    H --> I["Bounded 2 MiB VRAM"]
    I --> J["Display scanout"]
```

| Layer | Responsibility |
| --- | --- |
| Hardware backend | PCI identification, device ownership, MMIO, FIFO polling, triangle commands, synchronization and recovery |
| VRAM manager | Aligned allocations, reserved regions, residency tracking, safe eviction and upload budgets |
| Runtime | Fixed-point or floating-point transforms, near-plane clipping, culling, ordering and frame scheduling |
| Streaming engine | Asynchronous sector prefetch where feasible, bounded RAM cache, texture residency and fallback materials |
| Offline compiler | Geometry quantization, sector partitioning, PVS, baked vertex lighting, LOD and asset packaging |

### A note on Linux integration

Investigate Linux's existing `s3fb` framebuffer driver for PCI and display-mode handling. It is a reference for display support, not a working 3D API. The initial prototype must establish exclusive ownership of the relevant engine and memory resources before MMIO writes. Do not bind a second driver to the same device or issue unrestricted commands alongside an active framebuffer driver.

A minimal privileged test harness or a controlled extension of the existing driver can be evaluated first. A production kernel/user-space interface is a later design decision. Kernel code must follow applicable Linux licensing requirements.

## The 2 MiB memory contract

Example logical allocation for 320×240 RGB565, assuming a tightly packed 640-byte pitch:

| Region | KiB |
| --- | ---: |
| Front buffer | 150 |
| Back buffer | 150 |
| Texture cache | 1,556 |
| Reserved / alignment / driver scratch | 192 |
| **Total** | **2,048** |

An optional 16-bit depth buffer costs another 150 KiB, reducing texture cache capacity to 1,406 KiB. At 400×300, tightly packed double buffering costs 468.75 KiB, leaving 1,387.25 KiB for textures after the same reserve, without depth.

A 64×64 RGB565 texture occupies 8 KiB before padding and layout constraints. The 320×240 baseline could hold at most 194 such textures under the illustrative allocation. Real capacity depends on texture formats, alignment, hardware address restrictions, fragmentation and reserved areas.

The runtime must calculate actual pitch, memory layout and usable ranges from verified hardware constraints. The reserve is a design allowance, not a claim about a fixed hardware requirement.

### Resource residency

1. Determine the camera sector and conservative potentially visible set (PVS).
2. Request current and near-future sector assets into a bounded system-RAM cache.
3. Prioritize visible texture requests; evict only allocations no longer referenced by pending GPU commands.
4. Upload textures within a configurable per-frame byte/time budget.
5. Transform and clip visible geometry; submit hardware-specific triangle parameters.
6. Synchronize before buffer reuse or display flip; record frame statistics.

If assets are late, render a resident low-detail or flat-color fallback instead of exceeding the memory cap. Disk I/O must not become an unbounded stall in the rendering loop.

## Rendering strategy

- Start with untextured triangles and flat colors; add Gouraud shading and textured triangles after verifying register behavior.
- Prefer 32×32 and 64×64 textures, nearest-neighbor filtering and affine mapping where supported and beneficial.
- Use precomputed visibility and static ordering for constrained camera paths; bucket-sort dynamic objects by depth.
- Make Z-buffering an optional policy. Painter-style sorting is not generally correct for intersecting surfaces; split troublesome geometry offline or enable depth testing where necessary.
- Quantize geometry and evaluate fixed-point math on the actual CPU rather than assuming it always wins.
- Minimize overdraw, FIFO waits and unnecessary texture transfers.

The design intentionally borrows principles from console-era engines, not their proprietary code or hardware-specific implementation.

## Potok: what a game sees

Games and engines here never call the card. They say how the next state follows from the present
one, and an executor does it: `potok/virge.c` with the ViRGE, `potok/cpu.c` with the processor alone
(the reference for tests, slow). `make check` refuses a game or engine that calls the card.

```
Tomb Raider, .PTK, vs3d-walk      forms, links, one transition per picture
        potok/potok.h             order, limits, what has not changed
  potok/virge.c   potok/cpu.c     blits and triangles   |   C
  lib/ + vs3d.ko                  the card
```

| Term | Meaning | On the ViRGE |
| --- | --- | --- |
| state | the picture, 320x240 | one of two buffers |
| form | 128x128 colours that links use | texture slot, stays until its content changes |
| derived form | `potok_relate()`: any bitwise law of a pattern and three forms | blits inside the video memory |
| link | triangle, form and law (colour, form, light, holes, mix) | 3D engine |
| kept state | `potok_keep()`, drawn again by `POTOK_RECALL` | copied by the 2D engine |
| view | the finished state, moved or larger | scanout registers |
| finished picture | `potok/picture.h`, for DOS games whose polygons nobody knows | DMA and one blit |

`potok_commit()` fails when an executor cannot do something; it never shows a wrong picture silently.
With `options.same`, a transition without changes is not carried out. It is off by default: the
games here change every picture.

The relation compiler (`potok/relation.c`, from Potok 0.9 to 0.27) finds the fewest raster operations
for a law. `./build/relcompile 0x6a6a` shows a plan; `--check` verifies all 65,536 laws. Numbers and
limits: `docs/relations.md`.

## Engine and world compiler

```sh
make build/level01.v3d                              # on the development machine
insmod ./vs3d.ko && ./vs3d-walk level01.v3d         # on the machine with the card
```

Collect the crystals: arrows or WASD to walk and turn, Q and E to step aside, Esc to leave.
`--auto` plays alone; `--trace FILE` writes a CSV line for each frame (time, triangles, overdraw,
uploads, texture slots, RAM pages, disk reads).

```c
struct potok *p = potok_open(&potok_virge, NULL);
struct world *w = world_open(p, "level01.v3d", NULL);

while (running) {
    world_tick(w, &camera);             /* what is visible, what to load */
    potok_begin(p);
    world_draw(w, objects, n);
    potok_commit(p);                    /* also shows the state */
}
world_close(w);
potok_close(p);
```

**Offline** (`tools/compile.c`): a text map (`demos/level01.map`) becomes sectors of 4x4 cells. For
each sector the compiler stores a simple and a detailed mesh with 16-bit coordinates, vertex light
with shadows, its textures, and the set of sectors that can be seen from it. That set can be too
large but never too small.

**At run time** (`engine/engine.c`):

- A thread reads meshes and textures into a RAM cache of fixed size (default 96 pages, 3 MiB). It
  asks for what is in view first, then what a turn would show, then what the next sectors show.
- The drawing loop never waits for the disk. Until a texture arrives, its average colour is drawn;
  until a detailed mesh arrives, the simple one, which is always in memory.
- At most 4 textures are sent to the card per frame, and at most 24 are used in one.
- Sectors, cells and polygons outside the view are skipped, the rest is cut at the near plane.
- No depth buffer: in a grid, drawing cells from far to near is always correct.

`make check` compares 250 random views with an independent ray caster (17 million pixels, no wrong
surface, no hole) and opens 1,500 damaged world files.

Limits: one floor of equal height; walls follow the grid; textures are 128x128 only; textures bend
on large near polygons, because the card is used without perspective correction. Not done from the
original design: depth buffer, 400x300, RGB565 and smaller textures, fixed-point math.

## The card moves the picture between two frames

A Pentium that draws 20 to 30 pictures per second still has a monitor that shows 60. In the wide
mode the card shows a finished picture again, moved and enlarged as the camera went on. The CPU
sends one line of numbers per frame; the driver does the rest at each retrace.

```sh
./vs3d-walk --move crtc --pace 3 level01.v3d    # moves the picture; exact for small turns
./vs3d-walk --move zoom --pace 3 level01.v3d    # also enlarges it, for walking forward
```

```c
struct potok_options o = { .retraces = 3, .margin = 32, .fixed = 16, .zoom = 1 };
potok_fixed(p, bar);                /* the fixed lines, only when they change */
potok_view(p, 0, pan, 0, zoom);     /* before each potok_begin(): change per retrace */
```

Pixels that are the same as in a newly drawn picture (`build/view`, whole level, host model):

| Drawn | Not moved | Moved | Moved and enlarged |
|---|---:|---:|---:|
| every 2nd retrace | 38.7% | 50.9% | 69.8% |
| every 3rd | 24.6% | 35.1% | 61.2% |
| every 4th | 17.9% | 27.1% | 53.8% |

The margins cost about 20% more drawn pixels. Objects that move by themselves stand still between
two frames, and near things move less than they should. Off by default.

## Scenes described by their changes: .PTK

`vs3d-potok` turns the scene stream of Potok 0.6 into links of Potok: points, faces, camera
and colours, of which each frame sends only what is new (20 bytes for a camera step). The library
part is `engine/ptk.h`. It sorts with a tree of planes instead of a depth buffer, so faces may cut
each other. All 512 faces fit into a frame, but not many large faces that all cut each other.

```sh
./vs3d-potok scene.ptk          # or from a program: ./game | ./vs3d-potok
```

## Roadmap

| Milestone | Acceptance criteria | Status |
| --- | --- | --- |
| M0 — Hardware survey | Record PCI IDs, VRAM, CPU, kernel compatibility, register map and safe ownership strategy | registers and ownership done; needs a real card |
| M1 — First triangle | Reproducible hardware-rendered flat-color triangle with bounded FIFO waits and verified output | done in the emulator |
| M2 — Texture pipeline | Textured and shaded triangles, validated allocations and synchronized double buffering | done in the emulator |
| M3 — Geometry runtime | Camera transforms, near-plane clipping, culling and deterministic command generation | done in the emulator |
| M4 — Streaming | Traverse sectors larger than available VRAM without out-of-range writes or exceeding the declared cap | done in the emulator |
| M5 — Offline compiler | Generate sector packages, visibility sets, LOD and baked colors from original test assets | done |
| M6 — Technology demo | Playable corridor/platformer-style scene with published real-hardware performance and memory traces | playable; needs a real card for the results |

## Testing and benchmarks

Start with allocator and asset-parser unit tests on a modern host, then verify register behavior using an emulator such as 86Box. Emulation is useful for functional debugging, not as evidence of physical GPU performance.

Real PCI hardware tests should record CPU and PCI device ID, kernel, VRAM size, resolution/pitch, triangle count, textured pixels/overdraw, texture bytes uploaded, cache hit rate, FIFO wait time, peak VRAM use and median/p95 frame time. Test cold-cache traversal, backtracking and missing assets as well as steady-state scenes.

A 25–30 FPS target corresponds to a frame budget of approximately 40–33.3 ms. Establish baselines before making claims.

### Safety and recovery

Early tests may hang the graphics engine or display. Use a disposable test system, serial or SSH logging where available, bounded polling, validated addresses, and a documented recovery procedure. Never treat arbitrary MMIO access as a stable public API. Verify the device ID before touching variant-specific registers.

## Getting involved

Hardware owners, Linux driver developers, retro 3D programmers and emulator contributors are welcome. Useful first contributions include register documentation, reproducible hardware traces, PCI ID reports and allocator tests.

To collect initial hardware information without writing GPU registers:

```sh
lspci -nn | grep -Ei 'VGA|display|3D'
uname -a
cat /proc/cpuinfo
free -m
```

Include the physical card model, known VRAM size, and test environment when reporting results. Do not publish serial numbers or other unnecessary machine identifiers.

## References

- [Linux s3fb source](https://github.com/torvalds/linux/blob/master/drivers/video/fbdev/s3fb.c) — existing framebuffer and mode-setting implementation.
- [86Box](https://github.com/86box/86box) — emulator source and functional test environment.
- [Historical S3 ViRGE DRI project](https://dri.freedesktop.org/wiki/S3Virge/) — prior Linux 3D work.
- [Making Crash Bandicoot, part 3](https://blog.mascherato.com/2011/02/04/making-crash-bandicoot-part-3/) — historical inspiration for offline processing and streaming.

Primary chip programming manuals and their revision-specific register definitions must be obtained and cross-checked before hardware implementation. Respect the licenses of all reference implementations; do not copy code without checking compatibility.

## License and affiliation

This is a proposed subproject of [Exotic_Linux_Drivers](https://github.com/chiddekel/Exotic_Linux_Drivers). Each file names its license: the kernel module, the relation compiler and the DOSEMU and DOSBox parts are GPL, most of the rest is MIT. `potok/virge.c` is MIT but needs the relation compiler, so programs built with it are GPL-2.0-only as a whole.

Independent research project; not affiliated with S3 Graphics, Sony, Naughty Dog or the Crash Bandicoot franchise. No proprietary game assets are required.

---

**The objective: make memory a predictable budget, not a limitation that prevents exploring larger 3D worlds on vintage hardware.**

## 2D stream: console and desktop

`insmod vs3d.ko fb=1` (or `modprobe`, with `options vs3d fb=1`) also provides `/dev/fb0`. The text
console, X (`Driver "fbdev"`) and other framebuffer programs use it. `mode=` selects the first mode,
for example `mode=1024x768-16@60`; the default is `800x600-16@60`. Formats: 8, 15, 16 and 32 bits.

It follows the rules of the 3D side. Programs draw into a copy of the screen in system memory and
never wait for the card; a worker sends only the changed pages, up to 50 times a second. While a 3D
program runs, drawing continues in memory, and the whole screen is sent when it ends.

Not included: 2D acceleration by the S3d engine, OpenGL, video overlay, and 3D inside a window.
`make fbtest` compares video memory with what was drawn. To unload the module, first leave X and
detach the console: `echo 0 > /sys/class/vtconsole/vtcon1/bind`.

## DOS programs with 3D: DOSBox

`make dosbox` builds DOSBox 0.74 with a new machine, `machine=svga_virge`. A DOS program finds an
S3 ViRGE on the PCI bus and writes to its registers as usual. DOSBox collects these writes and gives
them to `/dev/vs3d`, so the real 3D engine draws the triangles. Everything else is shown through
`/dev/fb0`. Without `/dev/vs3d` the machine stays a plain S3 Trio64.

The setting `maxmode=320x240` in the `[dosbox]` section hides larger graphics modes from programs.

The driver has a guest mode for this (`VS3D_GUEST_MODE`, `VS3D_GUEST_FLIP`, `mmap`). It checks only
that the writes go to 2D and 3D engine registers. The program can therefore draw anywhere in video
memory, and `/dev/vs3d` stays open to root only.

Tested in the emulator with S3's own demos from 1996 (CUBE, STRIP, FAN): 8 to 12 pictures per second
at 640x480, with about 5 % of the time spent waiting for the card. The limit is the CPU, because
DOSBox emulates the processor. A game uses the 3D engine only if it was made for S3d.

## 16 MiB of textures on a 2 MiB card

`make streamtest` flies past 512 different textures (16 MiB; the card keeps 48 of them, 1.5 MiB)
and compares pixels of every texture with the original. To watch it: `vs3d-corridor virge 16MB 1231`.
One frame can use at most 24 different textures (768 KiB).
