# 86Box that writes the shown picture to files

`0002-dump-shown-frames-and-stream-counters.patch` goes on top of 86Box v6.0 with
`emulator/patches/0001*.patch`. Use a private copy of the emulator directory: the patch changes how
the Streams Processor works, as listed in `docs/registers.md`.

1. Build 86Box with both patches and put the binary into the copy.
2. Run the guest test. The variable names a directory for the pictures:

   ```sh
   VIRGE_DUMP=/path/dumps ./run-test.sh --time 300 build \
       "mkdir -p /mnt/data/OUT; ./vs3d-widetest /mnt/data/OUT"
   ```

3. Compare with the model: `make build/scancheck && ./build/scancheck vm-test/out /path/dumps`.
   Expected: `pass=20 fail=0`.

A guest starts a dump by writing `tag << 8 | frames` to MMIO 0x85F4, a register that a real card
does not have. The files are `TAG-N.raw`: a line with width and lines, then 32 bits per pixel.
