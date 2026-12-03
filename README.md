# The Fast and the Furious (PS2): Recompiled

**Parked, unfinished starter work.** What works today: the PS2 game (NTSC-U, SLUS_214.49) boots from
your own disc image to the title screen, creates and saves a profile on a virtual memory card, plays
the attract demo, and drives the first Career race with its HUD, all from a scripted controller.
It's far from playable: in a race it runs at about 1.5 frames a second, because the PS2's graphics
chip is still drawn in software on one CPU core. There's no checked sound, movies are skipped, and
nobody has played it with a real controller. Not maintained right now; contributions welcome, no support.

The game's program is translated from its original MIPS code into C ahead of time and runs on the
[AntStation](https://github.com/AntAir267/AntStation) toolkit, which stands in for the PS2 hardware
and presents through Vulkan. None of the game is included, and neither is any code generated from it.

## Building from your own disc

You need your own disc image of the USA release. The game program `SLUS_214.49` must have this sha256:
`8ccd621cf9a4349e984f0d93a3350f06cccd5aa24eb63e245ecf3f708478b8a2`.

Linux on x86-64, with clang 20, make, Python 3, the Vulkan loader and headers, and FFmpeg's
libavcodec/libavutil development files.

1. Clone with the toolkit, which is pinned to AntStation **v0.7.0** (public tag):
   `git clone --recursive <this repository>`
2. Set up the toolkit's two local pieces inside `third_party/antstation` (neither is in git):
   - the translator's Python: `python3 -m venv third_party/antstation/.venv` then
     `third_party/antstation/.venv/bin/pip install rabbitizer==1.16.2`
   - SDL3 (3.2 or later), installed with its `include/` and `lib/` under
     `third_party/antstation/third_party/sdl3`. Or point `make SDL3=/your/prefix` at an existing build.
3. Put your disc image (an ISO) at `~/.local/share/fastfurious-native/Fast and the Furious, The (USA).iso`,
   and the game program from it at `~/.local/share/fastfurious-native/disc/SLUS_214.49`. A CHD can be read
   with `tools/chdiso.py`, which needs no chdman.
4. `make`. It translates the program to C in `gen/` (a few minutes), then builds `build/faf`.
5. Run it: `FAF_IOP_CORE=1 build/faf`. Saves go to `~/.local/share/fastfurious-native/memcard`.

`FAF_IOP_CORE=1` runs the game's own IOP modules (its sound driver and file system) on the toolkit's IOP
core; without it the game stops at its loading screen.

## Testing

- `tests/smoke.sh`: a headless run to the attract demo's 3D, which fails on any bad triangle.
- Test switches (environment variables): `PS2_VCLOCK=2` a deterministic clock, so scripted runs repeat
  exactly; `PS2_PAD_SCRIPT="FRAME:BUTTON:LEN,..."` a scripted controller; `FAF_DEMO_NOW=1` the title
  starts its attract demo at once; `PS2_GS_PROBE=0,0:bad` logs bad triangles. On the command line:
  `--headless`, `--frames N`, `--dump DIR`.
- The original plan, with the disc's layout: ROADMAP.md.

## Licence

The Unlicense (LICENSE). The game itself belongs to its owners and isn't part of this project.
