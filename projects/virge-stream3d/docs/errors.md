# Errors

The driver writes to the kernel log (`dmesg | grep vs3d`), the library to stderr.

## Loading `vs3d.ko`

| Message | Meaning | Next step |
|---|---|---|
| `Unknown symbol save_vga` or `svga_…` | the kernel VGA modules are missing | `modprobe svgalib` first |
| `no usable S3 ViRGE 86C325 (PCI 5333:5631) found` | other chip, or an earlier message says why | `lspci -nn`; DX, GX and VX are not supported |
| `BAR 0 is in use` | another driver owns the card | `rmmod s3fb`; blacklist it; no `vga=` boot option |
| `cannot map BAR 0` | no kernel address space | boot with `vmalloc=192M` |
| `no aligned 64 KiB for the DMA ring` | memory is fragmented | load the module at boot |
| `no interrupt (IRQ n)` | warning only: `wait=irq` uses a timer, reports are marked "not run" | BIOS: "Assign IRQ for VGA" |

## ioctls

One ioctl runs at a time, except WAIT. SUBMIT releases the lock while it waits for a queue entry.

| ioctl | Blocks | Errors |
|---|---|---|
| open | no | EBUSY: another program uses the card |
| GET_INFO, GET_STATS | no | |
| SET_MODE | up to 2 s, until the card is quiet | ENOMEM. Clears video memory and all textures |
| RESTORE_MODE, close | up to 2 s | |
| SUBMIT | until one of two queue entries is free, then `submit=paced` also until all registers are written | see below |
| RELEASE | no | EINVAL: no held frame has this fence |
| WAIT | up to the time limit | ETIMEDOUT, EIO, EINVAL (fence was never given out) |
| UPLOAD | no | EBUSY, EINVAL (slot), EFAULT |
| READBACK | up to 5 s | ESTALE: a later frame was drawn over it; EBUSY: whole memory asked for while a frame is queued |
| WIDE_MODE | like SET_MODE | ENOMEM; EINVAL: margin above 32 or not a multiple of 4, or more than 80 fixed lines |
| MOTION | no | ENXIO: not in graphics mode; EINVAL: a value above 320 pixels, or no buffer and no waiting frame has this fence. A picture stops at the end of its margin without an error |
| HUD | no | ENXIO: no fixed lines in this mode |
| TEST_STALL | no | EPERM without `test_stall=1` |

| Error | Meaning | Next step |
|---|---|---|
| EIO | The engine was reset. All waiting frames and all textures are lost. The kernel log has the ring pointers, status and last packet | library: `vs3d_reset()`; without it: SET_MODE, then upload again. A benchmark run with EIO is thrown away |
| ETIMEDOUT from SUBMIT | Nothing was queued or written | try again |
| ETIMEDOUT from WAIT | The frame is not complete; its fence stays valid | wait again |
| ENXIO | Not in graphics mode | SET_MODE |
| E2BIG | More than 256 KiB of commands | split the frame |
| EINVAL from SUBMIT with `err_code` | The buffer was rejected and nothing reached the card | table below |
| EINVAL from SUBMIT without `err_code` | Flags do not fit: HOLD needs DMA, SYNC needs paced, size must be a multiple of 4 | |
| EBUSY from UPLOAD | A frame that is drawing or queued uses this slot | wait for its fence, or use another slot |

| `err_code` | Reason |
|---|---|
| 1 truncated | the packet is longer than the buffer |
| 2 header | image data, reserved bit, or not 2 to 64 registers |
| 3 register | the register is not open to clients |
| 4 value | the value is outside `err_min` to `err_max` |
| 5 state | triangle without CMD_SET, TYS or TEX_BASE earlier in the same frame |
| 6 lines | no lines, or the triangle leaves the buffer at the top |

`err_dword` counts from the start of the client's buffer.

| Kernel log | Meaning |
|---|---|
| `the card gives no valid status` | MM8504 reads as FFFFFFFF or more than 16 free slots: the card is gone from the bus, or its memory window is off. The engine is reset |

## The screen stays in graphics mode

A helper process restores the console when a program ends or is killed. If that fails, run
`vs3d-restore` blind or over the serial console.

If DMA does not work on a machine, nothing switches to paced submission by itself. Test with
`vs3d-bench --config +3`, which uses no DMA, and compare with `vs3d-probe`.
