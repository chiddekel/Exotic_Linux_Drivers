# DOS games: what reaches the screen

Measured on 2026-12-22 in the emulator only (86Box 6.0 patched, Pentium 133, ViRGE 2 MB). These
numbers say nothing about a real card. Repeat them with `bench/gameprobe.c` and
`emulator/run-test.sh --games`.

`gameprobe` presses the keys, reads 24 single lines of `/dev/fb0` and counts how often each one
changes. The line that changes most often gives "pictures per second". Two equal pictures in a
row are not seen, so standing scenes and menus count too low. Torn pictures are not measured yet.
No frames are inserted: every picture counted here was computed by the game.

## Tomb Raider demo, first level, 320x200

| Way | Pictures/s | CPU | Triangles drawn by |
|---|---|---|---|
| DOSBox, `frameskip=2` (standing) | 4.0 | 100 % | CPU |
| DOSEMU through SDL, `updatefreq 8` (default; turning) | 10.6 | 100 % | CPU |
| DOSEMU through SDL, `updatefreq 3` (inventory open) | 20.6 | 100 % | CPU |
| **DOSEMU through SDL, `updatefreq 2` (turning)** | **23.0 to 24.3** | 100 % | CPU |
| DOSEMU through SDL, `updatefreq 1` (turning) | 19.2 | 100 % | CPU |
| DOSEMU through SDL, `updatefreq 0` | the game does not leave its menu | 100 % | CPU |

## What limits the rate

- DOSBox emulates the processor on the processor. No driver changes that.
- `frameskip=2` in DOSBox limits every game to 70 / 3 = 23.3 pictures per second.
- DOSEMU runs the code of the game directly, but after each picture it skips `updatefreq` ticks of
  about 109 per second. The default 8 is the reason for 10 pictures per second, not the card.
- With `updatefreq 2` the time for the picture itself is next: 8 bit pixels are converted to 16 bit
  by the CPU, then copied to the card by the CPU.

## Other programs

| Program | DOSBox | DOSEMU through SDL |
|---|---|---|
| S3D CUBE | gives triangles to the ViRGE (control "yes") | not possible: no 3D engine there |
| Screamer demo | intro 2.8, reaches the race | stops after the DOS/4GW banner (seen through X) |
| Descent II demo | asks for a pilot name, not measured further | the same |
| Terminal Velocity | menu | menu |
| Whiplash demo | black screen for 60 s | intro 13.8 at 320x200, menu |
| MechWarrior 2 demo | ends: "VESA compatible graphics card not found" | not tried |

## Open

- Games other than Tomb Raider need their own key presses to get into a level.
- 8 bits per pixel on `/dev/fb0`: DOSEMU stops while it still shows text.
- `fbset -depth 16` before the start gives wrong colours in the game.
