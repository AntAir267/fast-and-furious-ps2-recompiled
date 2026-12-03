# The Fast and the Furious (PS2) native: design notes

A native Linux + Vulkan port of the 2006 Eutechnyx PS2 game (NTSC-U `SLUS_214.49`, disc v1.01),
by static recompilation. ROADMAP.md is the plan and milestone list; this file is the record:
decisions first, then progress.

## Decisions

### 1. The game and the disc (the maintainer, 2026-11-06)
`~/.local/share/fastfurious-native/disc` (never in the repo). The ELF must have sha256
`8ccd621c…78b8a2` (`tools/ps2elf.py` checks it).

### 2. Reading the CHD without chdman
chdman isn't installed (apt needs the maintainer's password), so `tools/chdiso.py` reads CHD v5 directly:
compressed map (Huffman + RLE), codecs cdlz (raw LZMA, lc3 lp0 pb2) and cdzl (raw deflate);
subcode is all zeros on this disc. The track is cooked MODE1, so each 2448-byte frame has the
2048 bytes of user data at offset 0 [verified: sector 16 starts `\x01CD001`]. The one cdfl
(FLAC) hunk is 41 bytes for 8 sectors before the first file and is taken as silence.
`chdiso.py … verify` hashes every hunk against the SHA-1 in the CHD header:
`121feff0…b4fc42 OK` [verified 2026-11-06], so the extraction is exact, not just size-matched.

### 3. Function discovery (tools/discover.py)
Own discovery, same idea as mclr-native's. Seeds: entry, jal targets, tail-call `j`s, lui+addiu
pairs that build a code address, code pointers in data (vtables), and gaps after a function's
last return. A function runs from its seed to the next seed.
- Functions are padded to 8 bytes with nops after `jr ra` + delay slot [verified on samples],
  so "looks like a start" walks back over padding to the previous return.
- GCC switch tables (`sltiu` bound, `lui`/`addiu` table address, `jr`) are read by
  `jump_tables()`. Their case labels are never seeds, and a function's end is taken past its
  furthest case. Without this, 53 table entries had turned into function starts
  (e.g. 0x11a8a8 in the switch at 0x11a890) [verified].
- **The translator must handle running off the end of a function into the next one** (emit a
  call/tail-call to the next function). That makes any false split from a data pointer that
  merely looks like code harmless for correctness; it only costs an extra entry point.

### 4. Ghidra cross-check (tools/ghidra/run.sh, tools/ghcheck.py)
REA refuses PS2 MIPS ("machine-specific MIPS variants need a separate processor profile"), so
Ghidra 12.1.4 runs headless directly. Ghidra has no R5900 language; `MIPS:LE:64:64-32addr` is
used. Its post-script is `FafListFunctions.java` (Ghidra ships its own `ListFunctions.java`,
which takes precedence over a script of the same name), and the output path comes from
`FAF_OUT` (a path given as a script argument was rejected as "Invalid choice").
`run.sh --list-only` re-lists from the saved project in work/ghidra-proj without reanalysing.

### 5. Translator (tools/eec.py, tools/eedis.py)
- One C function per discovered function, same walk/emit structure as mclr-native's mipsc.py.
  Calls are host calls (`jr ra` is `return`), tail calls are `musttail`, indirect jumps and
  calls go through `guest_fn()` (a table over the code range), switch tables become C switches.
- GPRs are 128-bit (`R128`). 32-bit ops write the low 64 bits sign-extended; logical ops,
  compares, `movz`/`movn` and branches use 64 bits (MIPS III). LO/HI are 128-bit: pipeline 0
  in the low half (`mult`, `div`), pipeline 1 in the high half (`mult1`, `div1`). `mult` also
  writes rd (3-operand form). `lq`/`sq`/`lqc2`/`sqc2` ignore the low 4 address bits.
- Odd cases follow PCSX2's interpreter: `lwl` always sign-extends; `lwr` sign-extends only for
  a whole word; SA holds bytes (`mtsab`), `qfsrv` shifts by SA x 8 bits.
- The game uses 229 different instructions [verified: eedis.py survey, 0 undecoded words].
  Only 2 `eret` (exception handlers) are left untranslated; 1 `jr` has no known table.
- **VU0 macro mode** is inline C over 4 floats (`VOP` in cpu.h computes all lanes before
  writing any). No VU0 micro programs exist (no `vcallms`). **MAC flags** are computed only
  after the FMAC op a `cfc2 $vi17` read depends on (the nearest earlier add/sub/mul/madd/msub/
  opm op), 39 sites [verified: 34 of them are `vmaddz; vrsqrt; cfc2 $vi17; andi 8`, a
  zero-length check before normalising].
- FPU: plain IEEE with flush-to-zero/denormals-are-zero (MXCSR, set in main). Division by zero
  gives +-FLT_MAX as on the EE; overflow clamping is not done (`FCLAMP` is the hook).
  `cvt.w.s` truncates and saturates.

### 6. Memory (runtime/mem.c)
A 4 GB host reservation entered through the GS segment (`__seg_gs`), as in mclr-native.
RDRAM is one memfd mapped at 0x00000000, 0x20000000, 0x30000000, 0x80000000 and 0xA0000000;
the scratchpad at 0x70000000. Every load/store checks `addr >> 28 == 1` (one predictable
branch) and sends hardware, VU memory and GS addresses to hw.c. Later, once all hardware sites
are known, the check can be dropped everywhere else (GAME-GOALS: remove the overhead).

### 7. Kernel (runtime/kernel.c)
Threads are fibers on one host thread (mclr-native's fiber switch), switching only inside
syscalls and hardware polls, as on the single-core EE between interrupts. Priority scheduling
with preemption at those points. INTC/DMAC handlers and alarms run on a separate CPU context
with their own stack (0xff000) and the main thread's gp; "i" syscalls they make don't switch.
Vblank at 59.94 Hz from the host clock, or from a virtual clock with `--test`.

### 8. SIF and the IOP (runtime/sif.c, runtime/iop.c)
No IOP CPU. The game's own SIF library sends command packets with the SifSetDma syscall;
sif.c answers them as the IOP's SIFCMD/SIFRPC do (bind, call, get data, init, reset) and
writes replies into the EE's receive buffer, then runs the EE's SIF0 DMA handler. Data sent
to the IOP lands in a 2 MB `iop_ram`. Each RPC server's functions are answered in C in iop.c.

### 10. Built on ps2box, shared with Tokyo Xtreme Racer Zero (the maintainer, 2026-11-18: "Yes, share it")
what), seeded from txr0-native's PCSX2-checked translator and runtime, with this port's additions
merged in (decisions 3, 5's MAC flags, 9, eret, vtable and gap discovery). This repo keeps only
what is this game's: game/game.c (`g_game`: SLUS_214.49, share folder, the ISO, LOADFILE "3000",
IOPMAIN), config/patches.py, Makefile (includes ps2box.mk). The pre-ps2box translator and runtime
are in work/pre-ps2box for reference. The TXR0 chat owns movies, the presenter and the GS
renderer; this chat owns the translator, kernel, SIF/IOP core, VIF1 and VU1.
- The shared CD reader works from a disc image, so the CHD was written out as
  ~/.local/share/fastfurious-native/"Fast and the Furious, The (USA).iso" (chdiso.py `iso`,
  2,315,419,648 bytes = 1,130,576 sectors).
- Changes this brings [verified by the 2026-11-18 boot]: the EE FPU and VU0 round toward zero
  (txr0's PCSX2 finding; our old code rounded to nearest), FPU add/sub guard bit, clamping to
  +-FLT_MAX; interrupt checks at loop back-edges (1 ms timer) instead of the virtual clock, so
  headless runs use real time (`--headless --frames N`). Discovery is the union of both: 21,641
  functions. The boot reaches the same point (IOPMAIN's `\CDFILES.DAT;1` request).
- **Instruction check against PCSX2, done 2026-11-18** (AntStation tools/insntest.py, this game's
  own encodings: 208 mnemonics, 2,496 cases, EE rounding `INSN_RC=chop`): 161 clean; every other
  difference has an exponent-255 float input (102 cases: PCSX2's clamping departs from the real
  chip there, as TXR0 found), except TXR0's known deliberate `lwr` case [verified:
  work/insn-faf in the toolkit]. Fixes it found: 6 MMI helpers this game needs (PADDUW, PSUBUW,
  PEXEW, PEXCW, PROT3W, PMULTH) and sqrt.s's invalid flags (FSQRT sets 0x20040 for a negative
  input). The check doesn't cover VU0 MAC flags (they aren't in its register set).
  symlink) by the maintainer's decision the same day; its own chat owns the repo as a whole; this chat keeps
  the translator, ee.h, kernel, SIF/IOP core, DMA, VIF1 and VU1 (ANTSTATION.md there).

### 12. IOPMAIN in C (game/game.c, 2026-11-18)
The protocol is in docs/IOPMAIN.md (reverse engineered from IOPMAIN.IRX and the EE code;
disassembly and decompiles in work/iopmain/, not in git). Messages are SIF cid 0 with a 32-byte
packet (+4 block address, +0xc type); IOPMAIN takes type 44, the EE takes type 10 replies in
its ring at 0x5fd8c0. Implemented: init, open by name (ISO search) and by archive member (byte
window in ARCHIVE.AR), read (copies to the EE address, replies with word 0 = 6), close, the
global archive (cmd 11), abort. [verified 2026-11-18 run: CDFILES.DAT opened, 259,391 bytes
read to 0x8636c0, ARCHIVE.AR at LSN 600000]. Toolkit: sif_ee_packet().
**Boot now:** past the index load, the game uploads a VU0 program (VIF0 MPG), sends its first
GS packets (GIF PATH3), binds RPC 0x046d046d (Logitech's USB id: the LGAUD/LGDEVW headset
driver) and calls fn 12, answered with zeros; then it idles to the frame limit. Fixed (2026-11-18): lgDevInit halts the game ("wrong version of lgDev.irx", endless loop at
0x114ea0) unless LGDEV fn 12's reply word 1 is 0x010c0200; game.c answers it. The boot then
binds IOPMAIN's sound server 0x12345 (fn 0, 2048-byte command list, zeros), MCSERV, PADMAN, and
calls LGDEV fn 1 (576 bytes back; LGDEV is the Logitech WHEEL driver, not the headset: see 13). **It waits there [verified: --bt-frame 600]: the main
thread is in sceSifCallRpc (f_00452d38) called from the headset code (f_001150d8).** Next: what
LGDEV fn 1's reply must hold (a device list?) or why that call doesn't complete. Debug with
`build/faf --headless --frames 700 --bt-frame 600`, then addr2line the offsets (generated
functions are hidden symbols).

### 13. Online play removed (the maintainer, 2026-11-18: "remove any online code/menu references entirely")
Patch points from work/online/REMOVAL.md (subagent analysis, not in git): config/patches.py
skips the network/voice start-up 0x2224e0 (hook_no_network sets the game's own "no network
adapter" flag 0x4d9a2c), closes the online/LAN/sign-in entry 0x39f358, makes voice start-up
0x223b70 report failure, drops the per-frame GameSpy (0x21ff00) and Net::Update (0x17b680), and
jumps over Sign In/Out in the main menu (0x1a3074 -> 0x1a30c8) and LAN/Online in Multiplayer
(0x1a3888 -> 0x1a38e0). LGDEVW (RPC 0x046d046d) is Logitech's steering-wheel driver, kept; its
enumeration (fn 1, loop at 0x21b428) now gets "no device" (0x80000001) instead of zeros, which
looped forever. DNAS300.IMG reboot, USBD and NTGUI.ELF stay as they are (REMOVAL.md says why).
**Status (2026-11-18):** the boot loads only SIO2MAN PADMAN USBD LGDEVW MCMAN MCSERV LIBSD SDRDRV
IOPMAIN, with no network binds [verified]. An earlier worry ("stops earlier") was a run too short:
with 1800 frames, the wheel, IOPMAIN sound (0x12345), MCSERV, PADMAN and FILEIO binds all come.
**First picture [verified, work/frames/frame_00300.png]:** the title logo, drawn by the game
through VIF/GIF and the TXR0 chat's software GS (toolkit), fading in from frame ~150 and out
by ~1200 (state machine f_001161b0). How the trimmed menus look still needs the menus on
screen. Debug: `--dump DIR --dump-every N` writes presented frames; `--bt-frame N` lists threads.

### 14. The crash after the logo: SetVSyncFlag (fixed 2026-11-18)
A minute into the boot the game crashed through a saved register that came back as 1 (s0 at
0x216490 after the sound RPC; or the pad code's saved self-pointer, a bad read at 0x21a6f4).
Cause [verified: fixed run of 5,400 frames with no crash and no s0 change, where every earlier
run crashed]: the kernel's SetVSyncFlag (syscall 0x73) wrote 1 to the flag on every VBLANK
forever. The game's only caller (f_0044f900, libgraph's vsync wait) passes stack variables and
returns once the flag is set, so each later VBLANK wrote 1 into a dead stack slot that other
calls reuse for saved registers. Now one VBLANK writes the flag and *csr (GS CSR) once, then
both addresses are forgotten (toolkit kernel.c). Found with a debug PATCH_ENTRY/PATCH_AFTER pair
logging s0 around the call, a gdb hardware watchpoint, and a subagent's read of the pad code
(work/pad/PAD.md, which also clears the pad code: its indexes are bounded).
**After the fix:** from frame ~1200 the screen shows the game's own "Loading..." text (bottom
left, frame 2400 [verified, work/frames6]) for the rest of a 90 s run: a load that doesn't finish.
Suspects: an IOPMAIN read or open we answer wrongly, or IOPMAIN's sound server 0x12345 (fn 0
command lists, answered with zeros; sound banks may be awaited). The pad frame was fixed the same
day (toolkit e646ce1, from work/pad/PAD.md: ok byte, modeConfig 2, mode ids {4,7}, actuator info,
button mask, SetActDirect buffer, SetButtonInfo result); it didn't change the Loading screen, and
that the game's pad setup now completes is not yet checked [guess].
Builds and test runs go through the t7 helper (CLAUDE-RULES, 2026-11-18). the maintainer OK'd the game-file
bash -c 'make JOBS=$T7_JOBS ...; timeout 300 build/faf --headless --frames 3000 --dump DIR ...'`.
[verified, work/t7/20261118-171121].

### 15. The "Loading..." screen: IOPMAIN's sound driver (2026-11-18, fixed on the IOP core)
The load that never finishes is the front-end sound bank. The game sends IOPMAIN's sound RPC
(0x12345, fn 0 command lists) init commands, then cmd 0x1f "FrontEndSounds.snd" (load a bank) and
cmd 0x1, then polls cmd 9 (status) about 1,700 times while the screen shows "Loading..."
[verified: game/game.c rpc_sound log, work/t7/20261118-172622]. Its reply is the driver's status block
(IOP 0x279e4, built by FUN_000094b4), which our zeros never fill. The EE reads it at 0x215bc8.
The driver is a full one (bank files read through cdvdman, voices through libsd/SPU2), so faking
its status in C was rejected as guesswork. Instead IOPMAIN.IRX and LIBSD.IRX run for real on the
AntStation IOP core (test switch FAF_IOP_CORE=1, game/game.c). LIBSD starts there. IOPMAIN's only
missing imports are cdvdman #4-14, 28, 37 and 75, and its start routine stalls without them
[verified: work/t7/20261118-172827]. The AntStation chat added cdvdman (toolkit 928c2ac, v0.4.0),
and this chat's sif.c now passes the EE's SET_SREG (cid 0x80000001) to the core (7bfab2d). IOPMAIN's
start waits on sreg 31 (the EE's receive ring 0x5fd8c0) until it arrives.
loads the front-end sounds, and the game shows its licence pages (Mazda/Subaru/Dodge,
Toyota/Nissan/Acura, ...). Each page holds about 1,200 VBLANKs and advances on its own; whether
that matches the original's timing is not checked [guess: slow]. From VBLANK 7800 the screen stays
black to at least 14,000, with Start/Cross presses at 9600-12000 changing nothing [verified:
work/t7/20261118-183828]. The game touches the IPU then (IPU_CMD write and read at 0x3caa98 and
0x3d91e8, IPU DMA 0x1000b000/b400). That was the intro movie: see decision 16.
The same run showed the EE calling libsdr's remote (RPC 0x80000701, SDRDRV.IRX, fn 0x8010 with
master-volume registers 0x980/0xa80), which nothing answered, so SDRDRV.IRX goes on the core too. It starts there ("SDR driver version
4.0.1") and registers 0x80000701 [verified: work/t7/20261118-183828].
FAF_IOP_CORE=1 is still a test switch. The C IOPMAIN in game.c stays the default until the core
path has gone further (title, menus, a race), then the core becomes the default and the C version
goes.
Ghidra's generic MIPS can't decode the EE status reader (MMI ops: "bad instruction data"), so
the EE side was traced with tools/eedis.py and work/sound/refs.py (lui/addiu pair finder).

### 16. Movies skipped for now (2026-11-18)
The game's movie module (0x35ff28-0x362338) streams a .pss through IOPMAIN and decodes it with
Sony's libmpeg on the IPU, from a worker thread (0x361670). The toolkit has no IPU (devstub.c's
ipu_in/ipu_out are empty), so the first movie waited forever for a picture: the black screen
from VBLANK 7800. Interface [verified: each function's gen/ code]: Play 0x360118(a0, name, a2)
copies the name to 0x664060 and sets the request 0x5c5e84; the per-frame update 0x361eb8 opens
it (0x360178, through the game's file layer 0x36d5a8) and sets "playing" 0x5c5ea4; IsFinished
0x3605f0 = no request and ("ended" 0x5c5eb4 or not playing); PictureReady 0x3605e0 = 0x5c5eac;
Stop 0x360578. The front end (0x38f4e8, 0x38f5a4) plays, waits for PictureReady or IsFinished,
then stops.
config/patches.py hooks Play (game/game.c hook_movie_play): it logs the name and returns without
queueing, so the state reads "finished" at once, as for a missing file. Movies seen:
universal_NTSC.pss, namco_NTSC.pss, eutechnyx_NTSC.pss, title_r_NTSC.pss.
**Result:** with FAF_IOP_CORE=1 the game reaches the memory-card check, the title screen and the
profile menu (NEW PROFILE / LOAD PROFILE), then a screen with a "Select" prompt after Start
and the menu's); not yet looked at. The run also slowed: about 11,000 VBLANKs in 900 s.
Planned: play the movies natively like TXR0 (runtime/movie.c decodes .pss with libavcodec), not by
emulating the IPU; F&F's are archive members found through CDFILES.DAT (work/iopmain/cdfiles.py),
so movie.c needs a start-at-offset entry and a per-game "finished" hook (TXR0's file: ask first).

### 17. Garbled backgrounds: PATH3 texture uploads vs VIF1's MSKPATH3 (fixed 2026-11-23)
The title, menu and loading-screen backdrops were real pictures with shifted, broken bands. Cause
[verified: PS2_GIFLOG logs, work/t7/20261123-162734]: per frame the game masks PATH3 (VIF1
MSKPATH3), kicks one GIF DMA chain with every texture upload of the frame (73 uploads, CT32 64xN
images that are pre-swizzled 8-bit pages, CLUT included), then lets it through a packet at a
time with unmask/mask pairs between its draws (PATH2 DIRECT). Twelve TBP slots get two different
textures within that one chain (e.g. 0x2bc0: a 256x256 from 0xf81bb0, then a 128x128 from
0x01012030). The toolkit ignored the mask and runs DMA chains at once, so all uploads landed
before any draw and slots kept only their last texture.
Fix in AntStation (gif.c, f44aa4e; by agreement with the TXR0 chat, which owns gif.c otherwise):
PATH3 data waits while masked and stops at packet ends (EOP); an unmask lets one packet through;
the rest goes ahead of the next GIF traffic or when VIF1's DMA ends (ps2-native-recomp's model,
MIT). GIF_STAT reports M3P and a full FIFO while masked. Result: clean title ("PRESS START
BUTTON"), loading screen with tips, and the attract demo racing on a night road [verified: Deck,
work/t7/20261123-171334; again on the pinned v0.4.4, regenerated, work/t7/20261123-180239]. TXR0's
Tried on the way: the GS's 8-bit swizzle tables (correct: they match the hardware's PSMT8 column
table) and texture data in EE RAM (loaded fine). Ghidra can't decode the EE code (MMI).
Also fixed on the way, in eec.py's vtable scan: GCC 2.9x secondary-base entries (this-delta -4,
0x40cd18, title screen) and pointer-to-member entries (index -1, 0x293fe8, loading the demo).
Next: the attract demo's 3D had large flat grey shards across the screen: fixed, decision 19.
Test switches: PS2_GIFLOG=N, PS2_MEMDUMP=N:DIR (toolkit), FAF_GIFLOG_AFTER_TITLE=K (game.c: log
the VBLANK K after the title movie is asked for, since frame numbers depend on the PC's speed).

### 18. Test tiers (2026-11-24, asked by Recomp Advisor: per-change checks within about 15 minutes)
Every run uses PS2_VCLOCK=1 (AntStation's virtual clock, v0.4.5 onward), so VBLANK numbers mean the
same thing on every PC and runs repeat. Routes, scripted by PS2_PAD_SCRIPT, all with FAF_IOP_CORE=1:
- **demo** (virtual clock only): `1500:start:8,1700:start:8,1900:start:8,2100:start:8`. These presses
  skip the licence pages, and leaving the title idle starts the attract demo. On v0.5.5 with
  PS2_VCLOCK=2 the demo starts at about VBLANK 5900 [verified]. On v0.4.4 with PS2_VCLOCK=1 it was
  5227.
- **menu**: the same, plus `3300:start:8`, which reaches the profile menu at about VBLANK 3500 [verified].
- **race** (PS2_VCLOCK=2, a fresh memory card): the demo presses, then
  `3300:start:8,3600:cross:8,3900:cross:8,4200:cross:8,4500:start:8,4800:cross:8,5100:cross:8`,
  then `cross:8` at 6000, 6400 ... 8400, then `8800:cross:2400`. In order this:
  - creates the profile "PLAYER" (name keyboard, autosave notice, saved to the memory card);
  - reaches the main menu (Career Mode, Progression, Multiplayer, Options, Exit Profile) at about 5000;
  - picks Career Mode, whose in-engine story intro on the Wangan highway the crosses advance;
  - holds Cross (the accelerator) from 8800 into the first race, "Chaser" ("catch up and pass him
    before the tollbooth").
  The race runs: "GET GOING!", then the HUD (NOS, timer, distance, speed, tach, minimap); at
  VBLANK 10200 it shows 120 mph in 4th. No bad triangles to 11500, a 1188 s run
  [verified: work/t7/20261130-124253-217].
Tiers:
1. **Per change** (target: 15 minutes or less, `--share-gpu --limit 15`, soft pin on any PC
   where F&F has passed, the Deck included; no validation layers). An incremental build, then one
   headless run of the route the change affects, `--frames` just past that point. Results are
   numbers, not pictures: log greps, PS2_GS_PROBE lines, and a dumped frame only if the question is
   visual. A change to VU semantics (vu_ops.h, vuc.py) also runs the toolkit's vu_prog_check, and a
   VIF/VU1 change runs vu_vif_test (both seconds long).
2. **Toolkit commit from this chat** (AntStation areas: eec.py, kernel, SIF, DMA, VIF, VU1): tier 1,
   plus the toolkit's own tests, plus a note to the AntStation chat, which checks the other games.
3. **Full** (before a merge, an install, a toolkit move or a milestone; split across PCs): both
   `--vk-validate`); `--vk-software` frame dumps compared with the previous reference run. These
   AMD and NVIDIA runs must be windowed (Vulkan): `--headless` never opens Vulkan; its frames come
   from the toolkit's software GS, so tier-1 runs (all headless so far, the Deck's included) say
   nothing about the Vulkan path.
  VBLANK 6000 and swallows early presses, the licence pages advance on their own, and the title
  shows at about 12750. So boot, licence and title checks take under 10 minutes.
- With the virtual clock (AntStation v0.5.4 onward charges VU1 and GS work), at about 5 VBLANKs/s
  either way:
  - PS2_VCLOCK=1: 7000 VBLANKs in 1192 s (the TXR0 chat's measurement).
  - PS2_VCLOCK=2: the demo route shows the title from about VBLANK 3000, loads until about 5750,
    and the demo starts at about 5900; 7500 VBLANKs take 1491 s
    [verified: v0.5.5, work/t7/20261125-022801-978]. A clean build adds 309 s.
  (Before the charges, PS2_VCLOCK=1 ran at about 3.6 VBLANKs/s.)
- On the Deck it takes about three times as long, and the farm gives a moved job three times
  its --limit.
Without a shortcut a demo or 3D check takes about 20-25 minutes; most of the cost is plain host
work per VBLANK. With FAF_DEMO_NOW=1 (decision 20) the demo starts about 1800 VBLANKs sooner: it
loads at about VBLANK 3750 and is in 3D from about 4250. A run to VBLANK 5500 took 471 s, plus 130 s
for an incremental build with regeneration, so about 10 minutes
[verified: v0.5.5, work/t7/20261127-140937-669].
Tier 1 for 3D changes: one demo-route run with PS2_VCLOCK=2 FAF_DEMO_NOW=1 PS2_GS_PROBE=0,0:bad,
--frames 5500, soft-pinned. Boot, title and menu changes stay at full speed (under 10 minutes).
After changing a toolkit header, rm build/ on the worker, or check that the objects that inline it
were rebuilt (decision 19).
Reference runs (kept): work/t7/20261124-164835-698 (demo, new VU timing) and
work/t7/20261124-182828-589 (the same with the old timing, plus its VU1 trace).

### 19. Attract-demo shards: VU1 flag timing (fixed 2026-11-24, AntStation runtime/vu_ops.h)
The shards were triangle fans with a vertex behind the camera (negative Q, huge X/Y), from VU1
program g2543264211 (entries 0x0000 and 0x01a8): its near-plane clipper let them through.
The clipper reads the clip flags with deliberate pipeline timing (0x0ef8-0x0f40: CLIP vf20,
CLIP vf21 four pairs later, then FCAND 0x20 twice; the first must see the previous vertex's flags
and the second the new one's), so it depends on when each flag becomes visible.
Fix: AntStation's VU runner now counts cycles. Each pair issues once its inputs are ready (vf, vi,
Q, P latencies, stalls included). MAC/status/clip flags carry a time stamp and become visible
4 cycles after their pair, while FCSET is seen at once (a port of ps2-native-recomp's
vf_use/issue/retire and FlagPipe, MIT). Before, flags were visible after a fixed 4 pairs, with no
stalls.
- Old vu_ops.h: bad fans from the demo's first VBLANK (5227 on), all from g2543264211.
  work/t7/20261124-182828-589 has vu1_trace.txt, a per-pair trace of a run that drew one, with its
  start state.
- New: none in VBLANKs 5227-9000, and every sampled frame is clean (work/t7/20261124-164835-698).
- vu_vif_test: 58/58 pass.
Which exact flag read goes wrong in the old model is [guess]: the trace shows FCAND/FCGET picking
up the wrong vertex's bits.
New test switches (AntStation gs.c and vu1.c, debug only):
- PS2_GS_PROBE=X,Y:bad logs triangles with a vertex of negative Q, fans with negative Z, and boxes
  over 4096 pixels, with the VU1 program and entry.
- It also arms a per-pair VU1 trace (PS2_RAMDUMP_DIR/vu1_trace.txt and vu1_start.bin) of the next
  run of that program and entry that draws one.
The earlier note that the shards remained with the cycle model was wrong. No run had actually
tested it on the demo.
Second demo scene, 2026-11-25: with PS2_VCLOCK=2 the shards seemed to come back from VBLANK 5922,
from translated runs only (--vu-interp was clean). The cause was a stale build, not the
translation:
- ps2box.mk built gen/vu_progs.o (the translated VU programs, which inline vu_ops.h) with no
  dependency on the runtime headers. The A/B job's old-timing build left an old-timing
- The proof [verified]: in-game lockstep differed on every run, the same in re-runs with or without
  the GIF. vu_prog_check --state, replaying the saved start state from a fresh compile, matched
  25,553 pairs under every flag and MXCSR mode.
- Fixed in AntStation v0.5.5 (vu_progs.o depends on vu_ops.h, vu.h and kernel.h). After the
  rebuild: no bad fans up to VBLANK 7500, scene 2 clean [verified: work/t7/20261125-014830-085].
- Tools from this (AntStation a2534ac): lockstep logs the differing field and saves the start state
  to PS2_RAMDUMP_DIR/vu1_differ.bin; vu_prog_check --state replays it (-DVU_TRACE adds per-pair
  traces); PS2_GS_PROBE=X,Y:bad saves the first translated run that draws a bad triangle.
Lesson: after changing a toolkit header, rm build/ on the farm or check that the objects that
inline it were rebuilt.

### 20. Test switch FAF_DEMO_NOW=1: straight to the attract demo (2026-11-27, the maintainer: "Yes, add it")
For quicker 3D checks: the title screen starts its attract demo at once, instead of after 30 s
idle. AttractLauncherState (constructor 0x19d550, vtable 0x523fe8) has an update, 0x19d6e8. In its
idle state that update compares the start time it was built with (+532) against "now" (0x4ddbac)
minus the idle delay (0x4d95f4, 30.0 in the ELF), then launches the next demo through 0x19d7c0
[verified: gen/ code of those functions]. The hook (game.c hook_demo_now, PATCH_AFTER 0x19d734,
just before the start time is read) sets the start time to -1e30 when the switch is on. Off by
default; normal play is unchanged. Result: see decision 18's timings.

### 21. Vulkan and speed of the first race (2026-11-30; PAUSED by the maintainer the same day)
**Vulkan:** the race route ran windowed into the farm's hidden display (ARR's `--display`, automatic
validation messages [verified: work/t7/20261130-135241-703]. An AMD windowed run is still to do; it
Note: `--headless` never opens Vulkan; the GS is software (gs_raster.c), and Vulkan only presents.

The game frame marker is DISPFB1/2 writes, two per frame. Per game frame it draws about 60,000
primitives and visits 6-7 million pixels (about 23 full screens), with about 2,700 VU1 runs and
5,700 XGKICKs [verified: PS2_PERF, work/t7/20261130-150540-245].
Profile (PS2_PROF): software GS about 60% (shade, sample_with, gs_read_pixel, gs_draw, fetch...),
VU1 about 35%, translated EE code 0.4%, IOP 0.1% [verified: work/t7/20261130-142543-372/work/prof.txt].
- The GS is the TXR0 chat's area. TXR0 started a Vulkan GS renderer (opt-in PS2_GS=vk, the software
  GS stays the reference; several weeks). Real-time racing waits on it. Agreed: no interim
  tile-parallel rasteriser.
- VU (this chat), done: vf_use cached per pair (AntStation 97fd3eb): 1.35 -> 1.44 frames/s.
- VU, unfinished, on branch `ff-vu-specialise` of AntStation-Toolkit (pushed, not on main):
  1. per-word decoders: vuc.py emits up_XXXXXXXX/lw_XXXXXXXX (upper_body/lower_body with the word
     constant), vu_pair takes them. Race 1.44 -> 1.54 frames/s, clean build 336 s.
  2. VU MAX/MINI as the references do them: raw bits compared as sign-magnitude integers, the chosen
     operand's raw bits kept, ties to the first operand [verified: ps2-native-recomp fpu.hpp
     vu_max/vu_min (Tekken 5 needs it) and Play! VUShared MAX_base/MINI_base]. This fixed the
     4/380 vu_prog_check differences that change 1 had shown (maxss flushed denormal integers).
     The version before the last touch (ties to the second operand, fin()'d inputs) passed:
     vu_vif_test 58/58, vu_prog_check 380/380, no bad triangles, race 1.55 frames/s
     [verified: work/t7/20261130-171802-185]. The final version (ties, raw bits) is NOT tested yet.
  3. tests/vu_prog_check: VPC_SAVE_FAILS=DIR saves failing trials for --state.
- Tools (AntStation 077ce11, on main): PS2_PROF=VBLANK:FILE sampler + tools/profsum.py;
  PS2_PERF; PS2_VCLOCK_UNTIL=N (deterministic clock to VBLANK N, then the wall clock).

**Resume steps** (only when the maintainer says so):
   which holds it). On the farm, run vu_vif_test and vu_prog_check (expect 58/58 and 380/380); then
   the race route with PS2_GS_PROBE=0,0:bad and PS2_PERF (commands in decision 18 and the job
   scripts in this decision's runs). If clean, merge to main and tell the AntStation chat (release).
   Build from a clean toolkit copy while TXR0's GS edits are uncommitted in the live tree.
2. Then move the F&F pin to the newest AntStation release (v0.7.0 or later; regenerate: no) with
   tests/smoke.sh.
4. Next VU speed step if still worth it: decode cache for the interpreter, specialised lower ops.
   The big lever is TXR0's Vulkan GS.
Race route for speed runs: work/route-race.txt is not in git; the route is in decision 18 ("race").

### M0, 2026-11-06: setup
- Disc extracted (56 files, 1.1 GB) and verified against the CHD's SHA-1.
- `tools/ps2elf.py`: segments, code sections, VU1 overlay table. Code is `.text`
  (0x100000-0x45e1c8, 882,802 instructions) and `.textWriteDMA` (0x460000-0x4652a8, 5,290).
  `.data` is flagged executable too but holds data and the VU1 microcode, so it isn't EE code.
- VU1 programs [verified from `.DVP.ovlytab`: entries are (name, address in .data, VU1 address)]:

  | Program (overlay group) | Chunks | Size | VU1 range |
  | --- | --- | --- | --- |
  | 3166234675 | 6 | 10,888 B (1,361 instruction pairs) | 0x0000-0x2a88 |
  | 4075043027 | 4 | 6,600 B (825) | 0x0000-0x19c8 |
  | 3415783363 | 1 | 896 B (112) | 0x0000-0x0380 |
  | 4075078355 | 5 | 9,216 B (1,152) | 0x0000-0x2400 |
  | 2543264211 | 6 | 11,200 B (1,400) | 0x0000-0x2bc0 |

  All load at VU1 address 0, so they replace each other in micro memory. What the game sends
  to switch between them, and when, is for M3.
- Discovery: **21,460 functions** (11,328 jal targets, 8,202 data pointers, 1,710 gaps,
  199 lui+addiu, 19 tail calls, entry). 268 switch tables with 2,415 case labels.
- Ghidra: 14,912 functions, **all of them in our list** [verified, ghcheck.py]. Ghidra is a weak
  check here, though: its function bodies cover only 919 KB of the 3.5 MB of code. Its generic
  MIPS stops following code at PS2-only instructions, so whole regions are never disassembled
  and the calls in them are never seen (1,823 of the jal targets it lacks are called only from
  code it never reached). The real completeness check comes in M1: the runtime logs any
  indirect jump or call to an address that isn't a known function entry.

### M1, 2026-11-06: translator and headless boot (in progress)
`make` regenerates gen/ (21,638 functions, 0 untranslated instructions) and builds build/faf.
Headless run: `build/faf --test --frames N --watchdog 5 --log sys,sif,rpc,thr --log-file F`.
Debugging options: `--watchdog N` (backtrace when no syscall for N real seconds),
`--bt-frame N` (backtrace at vblank N), `--log-max N`.

What the boot does now [verified by run logs]:
- crt0, libkernel start-up (syscall table search and BIOS patches handled as decision 9),
  threads, semaphores, vblank interrupts at 59.94 Hz, SetVSyncFlag, the game's handlers.
- SIF init, RPC init, binds and calls; CDVD init/GetDiskType/Mmode; IOP reboot with
  `rom0:UDNL cdrom0:\MODULES\DNAS300.IMG;1`; LOADFILE version "3000" and all module loads:
  SIO2MAN, PADMAN, USBD, LGDEVW, MCMAN, MCSERV, LIBSD, SDRDRV, NETCNF, EZNETCNF, DEV9,
  SNSTKREL (binds 0x61742998-9b), LGAUD (maxstream=11520), IOPMAIN.
- IOPMAIN: sreg 31 = its command ring (0x1a0000); the game sends command 0 (init, with EE
  addresses 0x4e0000, 0x5c94a8, 0x10861c) and command 1 with `\CDFILES.DAT;1`, then waits for
  the file. **This is where the boot stops: IOPMAIN's file loading is M2's first job.**
- The retail build has no debug output: its printf (f_00115df0) saves its arguments and
  returns. The runtime's logs (syscalls, RPC, IOPMAIN commands) stand in for it.

Discovery misses found by the runtime and fixed: vtable entries after unreachable leftovers
(`vtbl` seeds, 175), and function addresses passed as `lui`; `jal`; `addiu` in the delay slot
(the vblank handler 0x33d3a0; 24 more).

Still to do for M1: the per-instruction check against PCSX2. PCSX2 2.8.2 has BIOS files set
up, so a test ELF of hand-assembled instruction cases can run there and be compared with ours.

### 9. Kernel patches by libkernel (runtime/kernel.c)
The game's libkernel installs its own FindAddress (0x83) and kernel-copy (0x5a) syscalls,
finds the syscall table by searching kernel memory for them, copies replacement BIOS code into
kernel memory (0x80075000, 0x80076000) and installs that as syscalls. Our table is in guest
memory at 0x80010000 so the search works; installed entries run only if they point into
translated game code, otherwise the built-in syscall answers and patch code "returns 0". Its
kernel-mode helpers end in `eret` to their own `ra`, translated as a checked return. Syscalls
0xfc/0xfd (timer alarms from those patches, used around SN network binds) are not implemented.
Hardware is also reached through kseg1 (0xb0001000, timer 2), so `IS_HW` covers segments
1, 9 and B.

### 11. VIF and VU micro mode in AntStation (this chat's area; started 2026-11-18)
- runtime/vif.c: VIF0/VIF1 from the EE User's Manual. Each VIFcode is collected whole (across DMA
  transfers) and then done at once: UNPACK (all formats incl. V4-5, mask, CL/WL skipping and
  filling, STMOD offset/difference, FLG relative to TOPS), MPG, MSCAL/MSCALF/MSCNT with TOP/TOPS
  double buffering, DIRECT/DIRECTHL as PATH2, STROW/STCOL/STMASK/STCYCL/BASE/OFFSET/ITOP/MARK,
  the I bit (INTC VIF0/VIF1). VIF registers at 0x10003800/0x10003c00 and the FIFOs at
  0x10004000/0x10005000 are routed from hw.c; so is VU memory (0x11000000-0x1100ffff).
- runtime/vu1.c: an interpreter for VU0/VU1 micro programs, the reference that translated
  programs will be checked against. Written ourselves; ps2-native-recomp (MIT) was read for its
  design choices, no code taken: upper op buffered so the lower op sees old registers, one
  branch delay slot, E bit ends after the next pair, the branch integer-register delay (exempt:
  ILW/ILWR, flag ops, XTOP/XITOP, BAL/JALR), Q after 7 pairs (RSQRT 13), EFU latencies,
  MAC/status/clip flags visible 4 pairs later, exponent-255 floats clamped to +-FLT_MAX.
  EFU maths uses host libm [guess: close, not bit-exact].
- GIF hand-off proposed to the TXR0 chat (owner of the GIF/GS): `gif_path1(vu1_mem, qw_addr)` on
  XGKICK (the GS side walks the tags), `gif_path2(qw, qwc)` for DIRECT, `gif_write_path3` as
  before. Counting stubs in devstub.c until gif.c exists.
- Checked [verified 2026-11-18]: tests/vu_vif_test.c in the toolkit, 58 checks (the reference's
  VU regression programs on both units, and its VIF write-cycle cases), all pass after three
  fixes it found: the branch integer-register delay covers up to 4 consecutive writes to the
  same register (a 4x SQI loop), CL 0 with WL > 0 takes no data, WL 0 means 256. Committed in
  AntStation c6d779e. GS hooks for the TXR0 chat: gs_priv_read/write, gif_read_local, gs_vsync.
- tools/vuc.py (2026-11-18, AntStation 5th commit of the day): this game's 5 VU1 programs
  (1,361 / 825 / 112 / 1,152 / 1,400 pairs) become C functions in gen/vu_progs.c, calling the
  same semantics as the interpreter (runtime/vu_ops.h) with constant instruction words; found
  at run time by a hash of the uploaded bytes. Checked: tests/vu_prog_check.c, every program
  from every entry (after each E-bit end, and 0) on random states, 380 runs identical to the
  interpreter [verified]. Not yet checked in the game itself: the boot doesn't reach VU1 work
  before IOPMAIN's file loading works (run with --vu-check once it does).
- Speed is the next VU step: the semantics are still called out of line per pair (inlining them
  made each program one huge function; clang -O2 took 10+ minutes); vuc.py should emit per-op
  C for the common ops, checked by the same lockstep test. gen/vu_progs.c compiles in ~3.5 min.

### Open, carried into M1
- `.textWriteDMA`: runs in place, or copied elsewhere at run time? [guess: runs in place; it's
  in the ELF's second load segment at its link address]
- A proper R5900 Ghidra language (the community "emotionengine-reloaded" extension) would make
  Ghidra useful for decompiling here. It needs a download: ask the maintainer first.
- 429 jal targets don't look like function starts (no prologue, no return before them)
  [guess: functions placed after calls that never return]. Harmless, since a jal target is
  certainly an entry.
