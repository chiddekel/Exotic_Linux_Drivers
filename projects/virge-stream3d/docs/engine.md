# The engine above Potok

The streaming engine, the world compiler, moved pictures and `.PTK` scenes. Start with the [README](../README.md).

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

## 16 MiB of textures on a 2 MiB card

`make streamtest` flies past 512 different textures (16 MiB; the card keeps 48 of them, 1.5 MiB)
and compares pixels of every texture with the original. To watch it: `vs3d-corridor virge 16MB 1231`.
One frame can use at most 24 different textures (768 KiB).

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
