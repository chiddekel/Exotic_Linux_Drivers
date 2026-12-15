# ViRGE Stream3D

> **A PS1-inspired, memory-bounded 3D graphics stack for legacy S3 ViRGE PCI hardware on Linux.**

![Status: design phase](https://img.shields.io/badge/status-design%20phase-orange)
![Platform: Linux x86](https://img.shields.io/badge/platform-Linux%20x86-blue)
![Language: C (planned)](https://img.shields.io/badge/language-C%20%28planned%29-blue)
![VRAM budget: 2 MiB](https://img.shields.io/badge/VRAM%20budget-2%20MiB-purple)

## Why?

Early PC 3D accelerators are often treated as historical curiosities rather than as platforms worth programming directly. ViRGE Stream3D explores a different approach: build the rendering pipeline around the constraints of the hardware instead of trying to reproduce a modern graphics API.

Inspired by the resource streaming, precomputed visibility and carefully budgeted geometry of PlayStation-era games such as Crash Bandicoot, this project aims to make substantial 3D environments practical on a pre-PCI Express computer equipped with an S3 ViRGE PCI graphics card and only **2 MiB (2,097,152 bytes) of video memory**.

This is not a PlayStation emulator, a Crash Bandicoot port, a modern OpenGL implementation, or an attempt to increase physical VRAM. It is an experiment in hardware-native rasterization and predictable resource residency.

## Project status

**Design / pre-alpha.** No working 3D driver, supported hardware configuration, benchmark, or playable demo has been demonstrated yet. The architecture and performance targets below are proposals, not measured results.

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

## Proposed API

Illustrative interface only; these functions do not exist yet.

```c
struct vs3d_config cfg = {
    .width = 320,
    .height = 240,
    .vram_limit = 2u * 1024u * 1024u,
    .depth_buffer = false,
};

vs3d_init(&cfg);
vs3d_world_open("level01.v3d");

while (running) {
    vs3d_stream_tick(&camera);
    vs3d_begin_frame();
    vs3d_draw_visible(&camera);
    vs3d_end_frame();
    vs3d_present();
}
vs3d_shutdown();
```

## Proposed source layout

```text
virge-stream3d/
├── README.md
├── driver/            # PCI, MMIO, FIFO, triangle setup, VRAM
├── engine/            # visibility, math, streaming, cache
├── tools/             # offline world and texture compilers
├── demos/             # triangle, cube, streamed corridor
├── tests/             # allocator, command validation, asset parser
└── docs/              # register notes, design decisions, benchmarks
```

Only this design document is present initially; the directories above describe the intended implementation.

## Roadmap

| Milestone | Acceptance criteria |
| --- | --- |
| M0 — Hardware survey | Record PCI IDs, VRAM, CPU, kernel compatibility, register map and safe ownership strategy |
| M1 — First triangle | Reproducible hardware-rendered flat-color triangle with bounded FIFO waits and verified output |
| M2 — Texture pipeline | Textured and shaded triangles, validated allocations and synchronized double buffering |
| M3 — Geometry runtime | Camera transforms, near-plane clipping, culling and deterministic command generation |
| M4 — Streaming | Traverse sectors larger than available VRAM without out-of-range writes or exceeding the declared cap |
| M5 — Offline compiler | Generate sector packages, visibility sets, LOD and baked colors from original test assets |
| M6 — Technology demo | Playable corridor/platformer-style scene with published real-hardware performance and memory traces |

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

This is a proposed subproject of [Exotic_Linux_Drivers](https://github.com/chiddekel/Exotic_Linux_Drivers). Implementation licensing will be documented before source code is added, including separate requirements for any Linux kernel components.

Independent research project; not affiliated with S3 Graphics, Sony, Naughty Dog or the Crash Bandicoot franchise. No proprietary game assets are required.

---

**The objective: make memory a predictable budget, not a limitation that prevents exploring larger 3D worlds on vintage hardware.**
