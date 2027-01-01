# First run on a real card

**Nothing here has been tried on a real card yet.** The driver writes registers and sets a video
mode. Use a test machine without important data, and a second way in (serial console or network).

To install Debian 7 and the driver, see the [README](../README.md#install-on-a-real-debian).

## Before

1. The chip must say **86C325**, and `lspci -nn` must show `5333:5631`. The driver accepts
   nothing else. 2 MB of memory.
2. 32-bit x86 Linux with kernel 3.2 and its headers, for example Debian 7 with `linux-image-3.2.0-4-486`.
3. BIOS: "Assign IRQ for VGA" on.
4. No `vga=` boot option. `make install` blacklists `s3fb`; reboot after it.
5. `cat /proc/iomem`: no driver name inside the memory range of the card.
6. Serial console, so that messages survive a hang: boot option `console=ttyS0,115200 console=tty0`.
7. The monitor must accept 31.5 kHz / 60 Hz (320x240 with doubled lines, 640x480 timing).

## Order

Work in a copy of `build/`. Stop at the first step that fails, and keep `dmesg`.

```sh
modprobe svgalib && insmod ./vs3d.ko && dmesg | tail -3
./vs3d-triangle 3 triangle.ppm      # look at the monitor: two triangles, then text again
./vs3d-probe | tee probe.txt        # basic speeds
./vs3d-test --quick .               # must end with fail=0 before any timing counts
./vs3d-widetest                     # moved pictures, register delta; look at the monitor
./vs3d-potok --pace 4 scene.ptk     # a body that moves to the left
./vs3d-relatetest && ./vs3d-planstest   # blits and triangles in one stream: only seen in 86Box
./vs3d-relatebench 200              # are blits really faster than C? See docs/relations.md
./vs3d-bench --config BASE --out card.json
./vs3d-bench --config +1 --out card.json
./vs3d-bench --config +3 --out card.json
```

Look at `probe.txt` first. If the engine-only time of a triangle is close to its complete
time, drawing is the limit, and better data flow cannot help that scene.

Full measurement, several hours; it can be stopped and continued with the same command:

```sh
./vs3d-bench --matrix --runs 10 --resume --out card.json
./vs3d-bench --config +3  --load --runs 10 --resume --out cpu.json
./vs3d-bench --config ALL --load --runs 10 --resume --out cpu.json
```

Then, on any machine: `tools/report.py card.json` and `tools/report.py cpu.json`.

Commit the source before measuring, so that the report names an exact version.

## What the emulator could not answer

- Does the frame completion check hold (`docs/registers.md`)?
- Is the U and V format the one of the data book? `vs3d-test` prints the shift: 19 is the data
  book, 20 is 86Box.
- Do uploads during drawing slow the engine down?
- Do registers keep their values after a triangle? If `vs3d-widetest` fails only at "register
  delta", do not use `vs3d_delta()`.
- Do new stream addresses wait for the VSYNC? Watch `vs3d-walk --move zoom level01.v3d` for torn
  pictures, and `--move crtc` for comparison.
- Do the fixed lines stay in place (line compare in an enhanced mode)?
- Is the picture of the Streams Processor the right size (320x240 on 640x480 timing)?
- Does the Streams Processor slow the engine down? Compare the last three lines of `vs3d-probe`.
- Does the PCI chipset handle a packet that is split at the end of the ring?
