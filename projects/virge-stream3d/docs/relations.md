# Relations: laws between forms, computed by the 2D engine

A derived form follows from a pattern P and up to three forms A, B, D by any bitwise law
(`potok_relate()`). The law is a truth table of 16 bits. The ViRGE knows only operations of three
inputs, so `potok/relation.c` finds the shortest sequence of them, if needed with a bank C that holds
a function of A and B.

| Case | Steps on average | At most |
| --- | ---: | ---: |
| 57,600 laws that need no bank | 3.92 | 5 |
| all 65,536, bank empty | 4.15 | 6 |
| all 65,536, bank holds A ^ B | 3.75 | 5 |

The result register starts undefined here. The 2.81 steps of `research/182` are for a register that
already holds D and a bank that costs nothing, so the numbers are not comparable directly;
`relcompile --check` compares both ways law by law and finds no longer plan.

## Measured in 86Box

`vs3d-relatebench 200`: four derived forms of 128x128 per picture, made and drawn. Milliseconds per
picture with waiting, in brackets the time of the processor. The pictures of all ways are equal.

| Law | Steps | Pattern changes: C | ViRGE | Input changes: C | Mixed |
| --- | ---: | ---: | ---: | ---: | ---: |
| `D ^ (P & A)` | 2 | 6.24 (6.20) | 3.23 (0.90) | 6.55 (6.50) | 2.33 (2.18) |
| `P ? A : B` | 2 | 6.60 (6.50) | 3.42 (0.90) | 6.88 (6.82) | 2.35 (2.16) |
| `majority(A,B,D) ^ P` | 6 | 7.14 (7.10) | 3.21 (1.10) | 7.46 (7.40) | 2.49 (2.40) |
| `((A&~P)^(B&D))\|(P&A&~B&D)` | 4 | 8.02 (7.96) | 2.98 (1.06) | 8.34 (8.28) | 2.45 (2.34) |

Drawing alone takes 2.45 (0.62). C includes the upload of the results, "mixed" that of the changed
input. **The waiting is not evidence:** six steps take no longer than two, so the emulator does not
model the time of a blit. The processor time is a better sign, but it is also emulated. On a real card
long plans can be slower than C; run `vs3d-relatebench` there first.

The search for a plan is done once for each law and kept. The worst laws may need about 0.2 s on a
Pentium (estimated from 4.6 ms on the host): use each law once while loading.

## What came from the prototypes

| Prototype | Now |
| --- | --- |
| v0.9 to v0.17, v0.23, v0.25: one or two accumulators, bank, fused copy, minimal set | one kind of plan in `potok/relation.c`; their ready plans run through `vs3d.ko` in `tests/plans.c` |
| v0.11, v0.12: sequences of states and their order (`rrs`, `grpo`, `schedule.h`) | their plans run in `tests/plans.c`; the optimizer was not taken: it saves register writes, and the driver sends whole packets by DMA |
| v0.26, v0.27: evolution of the bank, 17 x 16 table | `relation_bank()`, checked against `hub_table.h`; the trace of v0.26 needs 21 blits, there 26 |
| `research/182`: 65,536 programs | `relcompile --check`; codes 16, 61 and 66 only as a test |
| `temporal.h`, `scene_flow.h`: leave out what did not change | `options.same` for whole transitions, `potok_relate()` for derived forms; not for tiles, because two buffers alternate |
| `atlas_plan.h`, `local_scene.h`: size of tiles in video memory | not taken: slots have one size, 128x128 |
| `delta.h`, `fifo.h`, `tri.h`, `stream*.h`, `vram.h`, `kernel/` | `lib/` and `vs3d.ko` already do this |
| `potok.h`, `bridge.c`, `demo.c`: stream of scenes | `engine/ptk.c` reads the same format, so no converter is needed |
