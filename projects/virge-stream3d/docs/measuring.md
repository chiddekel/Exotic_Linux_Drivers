# Five ways to move data, and how to judge them

The proof of concept behind the driver and the rule that was fixed before any measurement. Start with the [README](../README.md).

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

## Testing and benchmarks

Start with allocator and asset-parser unit tests on a modern host, then verify register behavior using an emulator such as 86Box. Emulation is useful for functional debugging, not as evidence of physical GPU performance.

Real PCI hardware tests should record CPU and PCI device ID, kernel, VRAM size, resolution/pitch, triangle count, textured pixels/overdraw, texture bytes uploaded, cache hit rate, FIFO wait time, peak VRAM use and median/p95 frame time. Test cold-cache traversal, backtracking and missing assets as well as steady-state scenes.

A 25–30 FPS target corresponds to a frame budget of approximately 40–33.3 ms. Establish baselines before making claims.

### Safety and recovery

Early tests may hang the graphics engine or display. Use a disposable test system, serial or SSH logging where available, bounded polling, validated addresses, and a documented recovery procedure. Never treat arbitrary MMIO access as a stable public API. Verify the device ID before touching variant-specific registers.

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
