# The Fast and the Furious (PS2): native Linux + Vulkan port, roadmap

The plan for recompiling the 2006 Eutechnyx PS2 game (NTSC-U `SLUS_214.49`) into a native
Linux program with a Vulkan renderer. It uses static recompilation, like mclr-native and
eod-recomp: the game's code is translated to C ahead of time and runs on a runtime that
replaces the PS2 hardware. This file is the plan; DESIGN.md is the record (M0 done
2026-11-06).


## 1. What is on the disc [verified 2026-11-06]

cdlz/cdzl/cdfl, one MODE1 track, 1,130,576 sectors). `tools/chdiso.py` reads files straight
out of the CHD (no chdman on this machine). Its only FLAC hunk is 8 silent sectors before
the first file. Listing: work/disc-listing.txt.

| Item | Details |
| --- | --- |
| Boot | `SYSTEM.CNF`: `BOOT2=cdrom0:\SLUS_214.49;1`, `VER=1.01`, NTSC |
| Main ELF | `SLUS_214.49`, 5.0 MB, sha256 `8ccd621c…78b8a2`. R5900, entry 0x100008. Stripped, but section headers kept |
| Code | `.text` 3.5 MB at 0x100000 plus `.textWriteDMA` 21 KB at 0x460000. About 888,000 instructions and 11,300 call targets (eod-recomp's game has about 13,500 functions, so this is a similar size) |
| VU1 microcode | 22 `.DVP.overlay` chunks in 5 overlay groups, so 5 VU1 programs, about 23 KB in all |
| VU0 | Macro mode only: 5,800 COP2 ops, 5,500 lqc2/sqc2, **no vcallms**. No VU0 micro programs, so VU0 work is inline SIMD that maps directly onto SSE |
| FPU | 50,000 COP1 instructions. PhysX runs on this, so PS2 float behaviour matters (see risks) |
| MMI | 1,500 128-bit multimedia instructions |
| Hardware access | `lui 0x1000/0x1001` (DMAC, VIF, GIF, IPU, timers): 634; `0x1200` (GS privileged): 33 |
| Data | `ARCHIVE.AR` (1.06 GB), indexed by `CDFILES.DAT` (magic `filP`). It holds nested `.ARC` files per car and per area (`TOKYO`, `02FLADY`, `93SILVIAJ`, `01EVO7GSR`, `X_PHY.ARC`…), read by the engine's "GFS" archive layer |
| IOP modules | `MODULES/`: Sony stock (SIO2MAN, PADMAN, MCMAN/MCSERV, LIBSD, SDRDRV, USBD, DEV9, SMAP, NETCNF), SN Systems sound and network (SNDRV*, SNSTKREL), Logitech USB headset (LGAUD, LGDEVW), DNAS, and the game's own `IOPMAIN.IRX` (125 KB) |
| Online | `NETGUI/NTGUI.ELF` (the network setup program) and the DNAS, SN TCP and headset libraries. The servers are long gone |

The engine, from strings in the ELF [verified]:
- Eutechnyx in-house engine (`c:/pro/Faf/...`).
- **NovodeX/PhysX 2.4 with Opcode** running on the EE, for cars and collision.
- A Flash-based front end: `GSFlashComponent_c`, `FlashDialog`, HUD Flash modifiers. Its
  player is EE code, so it is recompiled like everything else.
- Movies are `.pss` (MPEG-2 via libipu/libmpeg: `sceMpegGetPicture`, "PsIIlibipu 3000").
- Sound goes through libsdr/SDRDRV plus `IOPMAIN.IRX`, with streamed sound banks
  (`SoundArcBank_c::StreamArchive`).
- `SetWidescreen(true/false)` and `CSWideScreenBarsEvent` are in the code, so the game has
  a widescreen mode to force on, as eod-recomp does for its game.

## 2. Architecture

Built the same way as our other recompiled ports (mclr-native's own translator; SDL3 + Vulkan
like Hard Truck 2 and Off-Road):

```
SLUS_214.49 ──tools/eec.py──▶ gen/*.c (one C function per game function)
VU1 overlays ─tools/vuc.py──▶ gen/vu1_*.c (5 programs, ahead of time)
                    │
runtime/
  kernel/   EE kernel by HLE: threads, semaphores, alarms, INTC/DMAC handlers, syscalls (158 sites)
  sif/      IOP replaced by HLE of each RPC server; the IOP CPU is never emulated
  cdvd/     sceCd reads served from the disc files (extracted folder; later straight from the CHD)
  dma/vif/gif  path from the game's packets to VU1 and GS
  gs/       GS on Vulkan: local memory with swizzle, CLUTs, upscaling, 16:9
  ipu/      movies: libmpeg calls handled at API level, decoded with libavcodec (MPEG-2)
  spu2/     SPU2 mixer (ADPCM voices, reverb), streams, fed by the IOPMAIN/SDRDRV HLE
  pad/ mc/  SDL3 gamepads (every controller, hot-plug) and save files
  ui/       PC settings page in the game's own menus (GAME-GOALS)
```

### Translator (EE, R5900)
- Its own Python translator, `tools/eec.py`, modelled on mclr-native's `mipsc.py`. Allegrex
  is MIPS32, so the EE needs more: 128-bit GPRs, MMI, 64-bit ops, COP1 with PS2 float
  rules, and COP2 macro ops (VU0 maths) written as SSE intrinsics.
- Discovery: jal targets, jump tables, function pointers in `.data`/vtables (it is C++ with
  RTTI names), checked against Ghidra through REA (memory rule: run the Ghidra cross-check
  of discovery first).
- `.textWriteDMA` (16 KB-aligned): find out whether it runs in place or is copied to the
  scratchpad or VU memory [guess: hand-tuned DMA/packet code]. If it is copied, it still
  gets translated, with the runtime mapping the copy address to the translated version.

### VU1 and graphics
1. **First:** translate the 5 VU1 programs to C ahead of time (eod-recomp does the same), and
   draw the resulting GIF packets with a GS emulation on Vulkan. This matches the original
   pixel for pixel and is the correctness baseline.
2. **Then (switchable, per GAME-GOALS):** a native renderer that hooks the engine's draw
   calls (mesh, material, matrix) before VU1, skipping the VU1 → GIF → GS round trip. This
   is where the speed comes from (eod-recomp's README says VU1 is still its CPU bottleneck),
   and it opens up draw distance, real widescreen, AO and the other graphics options.

### IOP side
The IOP is not emulated. Each RPC server the game binds is replaced in C: CDVD, pad, memory
card, libsd/SDRDRV, and `IOPMAIN.IRX`, whose RPC commands have to be worked out from the
IRX (REA/Ghidra) and from the EE-side callers. Network, DNAS, USB headset and DEV9 binds
return "no device", so the game takes its offline path.

## 3. References and tools

- **PCSX2 2.8.2** (Flatpak, installed) is the ground truth: it runs the game for side-by-side
  comparison, and its GS dumps can be replayed through our GS renderer as a frame test.
- **Ghidra** (headless, tools/ghidra/run.sh) for discovery, IOPMAIN's RPC protocol, and the
  FPU-sensitive PhysX code. REA refuses PS2 MIPS, and Ghidra's generic MIPS covers the EE code
  poorly (DESIGN.md, decision 4).
  example: a complete PS2 runtime in about 20,000 lines (GS 6,900, core 2,600, IOP 2,400,
  VU 2,300, hardware 1,900). **It has no licence**, so it is a reference for how things
  work, and none of its code is copied in. Ask the maintainer first if that is ever reconsidered.
- **Other PS2 recompilers** (for example ran-j/PS2Recomp): check licence and state before
  deciding; nothing has been downloaded (ask before downloading).
- Hard Truck 2's `third_party` already has an FFmpeg 8.0.1 build for the movie decoder.

## 4. Milestones

Each one ends with DESIGN.md brought up to date.

| # | Milestone | Done when |
| --- | --- | --- |
| M0 | Setup (done 2026-11-06) | Disc extracted to ~/.local/share/fastfurious-native (game files never in the repo), ELF loader, Ghidra function list, discovery cross-check |
| M1 | Translator + headless boot | `gen/` builds; kernel HLE reaches the game's main loop; its debug prints show up in our log; per-instruction-class check against PCSX2 is clean |
| M2 | Files + IOP | CDVD and GFS archive reads work; IOPMAIN/SDRDRV/pad/mc RPCs answered; boots headless through to the front end's logic |
| M3 | First pictures | DMA/VIF/GIF path, VU1 programs translated, GS on Vulkan: legal screens and the Flash menus drawn; GS-dump replay test against PCSX2 |
| M4 | Menus usable | SDL3 input under the every-controller rule (merged pads, late plug-in, keyboard alongside; start from offroad-native's runtime/pad.c), D-pad menu focus, memory card saves, car select and garage |
| M5 | Racing | A race in Tokyo runs at full speed; PhysX matches PCSX2 (lap from the same inputs); car, city and HUD drawn correctly |
| M6 | Sound | Effects, engine sounds, music and speech streams through our SPU2 mixer |
| M7 | Movies | `.pss` playback with sound |
| M8 | Complete | Story mode start to finish, soak test with no crashes; PC settings page in the game's menus (resolution scale, 16:9, frame limit, Xbox prompts); saved pipeline cache; AppImage build (publishing only on the maintainer's yes) |
| M9 | Native | Native renderer behind an option, then GAME-GOALS graphics work (draw distance, AO and so on) |

## 5. Risks

- **PS2 floating point.** The EE FPU has no infinities or NaNs, clamps to its largest value
  and always rounds toward zero. PhysX 2.4 is the code most sensitive to this. Plan: generate
  plain IEEE code by default, plus clamped helpers for flagged functions, and find the
  divergences by comparing race traces against PCSX2. This is the most likely cause of
  physics that "feels wrong".
- **Timing.** The physics step may be tied to vsync or frames. The race clock and frame rate
  must stay exactly as on the PS2 until it is understood (MCLR's lesson: physics slowed
  above 120 fps).
- **VU1 cost.** Five programs is few, but they run on every vertex. The C version is the
  baseline; the M9 native renderer is the fix.
- **IOPMAIN.IRX** is custom and undocumented. Its RPCs have to be reverse engineered before
  sound and streaming work, which may delay M2/M6.
- **Online code** may wait on network modules during boot. Stub them to fail fast and check
  that the game falls back cleanly.

## 6. Suggested first steps

1. Extract the disc to ~/.local/share/fastfurious-native with `tools/chdiso.py extract`
   (about 1.1 GB, mostly ARCHIVE.AR).
2. Open the ELF in REA/Ghidra and save the function list.
3. Start `tools/eec.py`, beginning with mclr-native's `mipsc.py` structure. Get the CRT start
   at 0x100008 and `main` translated and running against a stub kernel.
4. Find out how the 5 VU1 programs are uploaded (which overlay goes where, from the
   `.DVP.ovlytab` table) and map out `IOPMAIN.IRX`'s RPC IDs.
