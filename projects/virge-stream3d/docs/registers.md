# Registers used by ViRGE Stream3D

Source: S3 ViRGE Integrated 3D Accelerator data book, August 1996. Section numbers refer to it.
Constants are in `driver/vs3d_regs.h`. MMIO is the "new MMIO" window at BAR0 + 0x1000000
(sec. 15.1.2); video memory is linear at BAR0 (sec. 15.2.2).

"Emulator" says what 86Box v6.0 does differently. "Card" marks what only a real card can answer.

## Status, interrupts, reset: MM8504 (sec. 22)

| Bits | Read | Write |
|---|---|---|
| 6-0 | interrupt status: 1 = S3d done, 5 = command DMA done | 1 clears the same bit |
| 12-8 | free S3d FIFO slots, 0 to 16 | 9 = enable S3d done, 12 = enable command DMA done |
| 13 | 1 = S3d engine idle | enable S3d FIFO empty (not used) |
| 15-14 | reserved | 01 = engine on, 10 = engine reset |

- Every write contains the enables, so the driver keeps them in one variable.
- Interrupts reach the bus only with CR32 bit 4 = 1.
- "S3d done" comes whenever the engine runs out of work, also between two triangles. The driver
  enables it only after the ring is empty ("command DMA done").
- An interrupt is a hint. A frame is complete when the read pointer equals the write pointer,
  16 slots are free, and bit 13 is 1, seen twice.
- Emulator: v6.0 always reports 16 free slots, and reports idle while triangles are queued.
  `emulator/patches` fixes this.
- Card: can all these conditions hold for a moment between two packets? The second read is
  protection, not proof.

## Command DMA (sec. 15.6.2 and 23.2)

| Register | Use |
|---|---|
| MM8590 | ring address; bit 1 = 64 KiB, which needs 64 KiB alignment |
| MM8594 | write pointer, bits 15-2; bit 16 must be set at each update |
| MM8598 | read pointer, bits 15-2; moved by the card |
| MM859C | bit 0 = enable |

- Packet: header `register/4 << 16 | count`, then `count` values for consecutive registers.
  Bit 30 is reserved.
- Bit 31 selects image data: the picture of a blit "from the CPU" (A500 bit 7), which the card
  then reads itself. Guest mode only. The driver accepts such a blit only if exactly its
  picture follows, because the engine would wait for ever for a missing dword, and only if the
  command register is changed afterwards, so that a later write cannot start the blit again.
  Tried in the emulator with 320x240, 16 bits. Not yet tried on a card.
- The ring is never filled completely: equal pointers mean empty.
- A packet is split at the end of the ring. The driver never leaves a header alone in front of
  the end, because the data book does not describe that case.

## Ordering between the CPU and the engine (sec. 15.3)

- Linear writes and S3d commands use different FIFOs and are not ordered with each other. A
  linear read is held until the command FIFO is empty, so UPLOAD ends with one read.
- S3d registers (MMB4xx, MMB5xx) must not be read while the engine is busy. The driver never
  reads them.

## Triangles (sec. 15.4.5 and 19)

| Register | Content | Written by |
|---|---|---|
| B4D4-B4E8 | depth base, destination, clipping, strides | driver only, before each frame |
| B4EC | texture address, one of 48 slots | client, checked |
| B500 | command: 3D triangle, autoexecute, clipping on | client, three values allowed: Gouraud, texture, texture times Gouraud colour |
| B504, B508 | base V, U | client, must be 0 |
| B51C-B538 | V, U changes and start values | client |
| B53C-B550 | colour changes and start values, S8.7 | client |
| B560-B570 | X change of the sides and end X values, S11.20 | client |
| B574 | start X, not negative | client, checked |
| B578 | start line, 0 to 239 | client, checked |
| B57C | line counts, bit 31 = left to right; **starts the triangle** | client, checked |

- Triangles are drawn from the bottom to the top. Side 02 goes over all lines, 01 is the lower
  and 12 the upper part of the other side.
- The driver rejects a triangle that would go above line 0: hardware clipping does not limit
  the address that the engine starts from.
- A pixel is drawn if its centre is inside. `lib/setup.c` moves all start values to the first
  pixel centre.

## Moving a finished picture (sec. 10 and 21)

`vs3d_scan()` in `driver/vs3d_core.c` computes everything, `vs3d_mode_view()` writes it.

| Register | Use |
|---|---|
| CR0C, CR0D, CR69 | start address in dwords: moves the picture in steps of 2 pixels |
| CR18, CR07 bit 4, CR09 bit 6, CR5E bit 6 | line compare: the lines below it come from address 0 |
| CR67 bits 3-2 | 11 = Streams Processor on |
| MM8180, 81C0, 81C8, 81F0, 81F4 | primary stream: format, address, stride, place, size. Shows the unmoved picture and the fixed lines |
| MM8190, 8198, 81D0, 81D8, 81F8, 81FC | secondary stream: the moved and enlarged picture on top of it |
| MM81E0, 81E4, 81E8 | vertical scale: lines are repeated |

- An address of a stream must be a multiple of 8 bytes, 4 pixels. The window starts 0 to 3 pixels
  further right instead; there the primary stream is seen.
- Scale and window take effect at the next VSYNC. For the addresses the data book does not say
  when. Card: is there ever a torn picture?
- Scale values: the driver writes K1 = W0 and K2 = W0 - W1 with a start value that samples the
  middle of each pixel. The book gives K1 = W0 - 1 and another start value. Both are in range.
  Card: `vs3d-widetest` and a look at the edges of the picture.
- Emulator: 86Box v6.0 adds K1 and K2 once instead of twice, does not start again at each line,
  begins one pixel too far right, and uses new values in the middle of a frame. Commit 1489f06
  corrects the counters. `research/148/emulator` does both for v6.0; with it, all pictures of
  `vs3d-widetest` are equal to the model (`build/scancheck`).
- Emulator: it widens this 320x480 mode by itself, but only the primary stream.

## Leaving out repeated values

`VS3D_SUBMIT_DELTA` (paced only) does not write a register again that already has the value. It
relies on registers keeping their values after a triangle. The data book does not promise that.
Card: `vs3d-widetest` compares the pictures. No gain is known: in the emulator the comparison
costs more than the writes.

## Differences between the data book and the emulator

| Subject | Data book | 86Box v6.0 | Handling |
|---|---|---|---|
| U and V without perspective | S12.8.11, whole texels from bit 19 | whole texels from bit 20 for 128x128 | `vs3d_open()` draws a test texture and measures the shift; `vs3d_uv_shift()` |
| Dithering | selectable | always on in the default configuration; adds 0 to 7 before 8-bit colours are cut to 5 bits | tests allow one colour step above the texel; configurations are still compared byte for byte |

Coverage against the software reference: in 24 random triangles, 12 pixels differ. All tests of
the setup code with an exact model of the engine show 0 differences in 5.6 million pixels, so
these are pixels whose centre is almost on an edge and which the emulator rounds differently.
