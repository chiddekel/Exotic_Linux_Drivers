# Console, X and DOSBox

What `vs3d.ko` offers besides Potok. Start with the [README](../README.md).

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
