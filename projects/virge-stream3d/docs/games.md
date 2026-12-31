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

## Tomb Raider with its polygons drawn by the ViRGE

Measured on 2026-12-31 in the same emulator. `dosemu/vs3d_phd.c` takes the sorted polygon list of
the game before the CPU fills it; `engine/phd.c` turns it into triangles for `vs3d.ko`. `make dosemu`
builds it, `make tombraider` starts the game in a window of 86Box.

| First level, turning, about 185 polygons | CPU draws | ViRGE draws |
|---|---|---|
| as the game is (it waits, at most 30) | 28 to 29 pictures/s | 29 pictures/s |
| `VS3D_PHD_FREE=1` (it does not wait) | 32 to 34 pictures/s | **59 pictures/s** (screen: 60 Hz) |

Here the hook counts the pictures itself (`VS3D_PHD_LOG`), so nothing reads the screen meanwhile.
The normal game is not faster, because it limits itself; the CPU has more time left. A picture
takes about 12 ms of it. Against the pictures of the CPU (`VS3D_PHD_SHOT`), 0.1 to 3.3 % of the
pixels differ by more than 48 of 255; the card is about 4 of 255 darker.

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
| Descent II demo | asks for a pilot name, not measured further | playable, see below |
| Terminal Velocity | menu | playable, see below |
| Whiplash demo | black screen for 60 s | playable, see below |
| MechWarrior 2 demo | ends: "VESA compatible graphics card not found" | not tried |

## Open

- Screamer shows only black pictures in DOSEMU and then ends; MechWarrior 2 finds no sound card.
- 8 bits per pixel on `/dev/fb0`: DOSEMU stops while it still shows text.
- `fbset -depth 16` before the start gives wrong colours in the game.
- The polygon list of other games is not known, so they get no 3D from the card.

## Inventory

The game copies its screen buffer for the dimmed background of the inventory. That buffer is empty when
Potok draws, so the background was black. Now DOSEMU sees both moments, the saving and the drawing of
the saved screen (two port writes that fit into the length of the old code), and Potok keeps its last
state (`potok_keep()`) and draws it again with the game's shade (`POTOK_RECALL`). On the ViRGE the 2D
engine copies the state inside the video memory; no pixel passes the CPU. In 86Box, the mean
brightness of the picture is 43 of 255, that of the game drawn by the CPU in another run is 46.

## Finished pictures

A game whose polygons are not known gets no 3D from the card, but its picture still goes through Potok
as one form for the whole state (`potok/picture.c`). A 640x480 picture takes 31 ms in 86Box if the next
one follows at once, most of it waiting for the card. DOSEMU used to start the next picture
immediately. Then the game got almost no time, and Tomb Raider could stand still in its black intro
(5 of 5 runs with one build). Now the game always gets as much time as its last picture took.

## Descent II, Terminal Velocity and Whiplash through Potok

Played on 2026-12-31 in 86Box by `gameprobe` with key presses, 320x200, `updatefreq 2`. Pictures/s are
those that differ from the one before, counted by the picture output itself (`VS3D_OUT_LOG`). The CPU
draws the 3D; Potok only brings the finished picture to the card, about 2 ms each.

| Game | Start | Reached | Pictures/s |
|---|---|---|---|
| Terminal Velocity | `make velocity` | first mission, flying | 20 to 21 |
| Descent II demo | `make descent2` | first level, flying and turning | 16 to 17.5 |
| Whiplash demo | `make whiplash` | race, driving | 12 to 17 |

- `updatefreq 1` gave Descent II 16 to 19 in one run, with more pictures sent twice.
- Without Potok (`VS3D_OUT=0`), the name screen of Terminal Velocity had 16 to 17 instead of 21, but
  `gameprobe` read the screen meanwhile and took a part of the CPU. In the mission it was not compared.
- Descent II and Terminal Velocity ask for a name first. Descent II: Esc skips the briefing. Terminal
  Velocity: Space.
- Whiplash needs a car: "car", "Auto Ariel", Esc, "start". T accelerates, F brakes, Z and X steer.
- `VS3D_OUT_DIR=DIRECTORY` writes the sent picture every 5 seconds, to see where a game is.
