# IOPMAIN.IRX command protocol (The Fast and the Furious, SLUS_214.49)

Reverse-engineered 2026-11-18 for a high-level C reimplementation in game/game.c (no IOP CPU).
Every claim is tagged **[verified]** with its evidence or **[guess]**.

IOP addresses below are **module-relative** (IOPMAIN is a relocatable IRX linked at 0; the real
load base is added at run time). EE addresses are absolute. "wN" = 32-bit word N of a 256-byte
message block (byte offset 4*N).

## 0. Files in this folder

| file | what |
|---|---|
| `irxdis.py` | IRX disassembler: relocations at base 0, import stubs, %hi/%lo and string notes. Writes `irx.asm`, `imports.txt`, `callers.txt`, `irx.bin` |
| `import_names.txt` | import index -> function name used by the listings |
| `irx.asm` | full annotated IOP disassembly (~18k lines) |
| `decomp.c` | Ghidra 12.1.4 decompile of all 304 IOP functions (raw `irx.bin`, MIPS:LE:32, base 0; `scripts/IrxDecomp.java`, project `gproj/`) |
| `ace0.c` | the sound RPC command switch (FUN_0000ace0) |
| `eedec.sh`, `scripts/EeDecomp.java` | decompile EE functions from the saved `work/ghidra-proj` (poor on EE: lq/sq; the translated `gen/f_*.c` was used instead) |
| `cdfiles.py`, `cdfiles.txt` | CDFILES.DAT decoder and its full output (7748 entries) |

## 1. Module overview

IOPMAIN is Eutechnyx C++ code (strings `Eutechnyx_Release`, `bad_alloc`, `Cmemfile::SeekTo`,
`Cnfile-*`, `ThreadedQueue::PushData`) containing:

1. a **message channel** to/from the EE built on raw SIF commands (not RPC) [verified, §2];
2. a **file controller** that opens/reads files from the DVD (sceCdSearchFile + sceCdRead),
   from host/ioman paths, or as byte windows into one big archive file, and DMAs data straight
   to EE memory [verified, §3];
3. a **sound driver** (`SOUND_*` strings: ADPCM/PCM streams, SPU2 via libsd) behind a normal
   SIF RPC server, sid **0x12345** [verified, §6]. Not needed for the CDFILES.DAT boot step.

### Imports [verified by the import table at .text 0x11dfc-0x12194; names from PS2SDK numbering]

Names confirmed by call arguments are marked (c).

- sifcmd v1.01: #6 sceSifGetSreg (c: `GetSreg(0x1f)` at 0x10dcc), #8 sceSifSetCmdBuffer (c: `(buf,0x20)`),
  #10 sceSifAddCmdHandler (c: `(0,fn,data)`), #12 sceSifSendCmd (c: `(0x80000001,pkt,0x18,0,0,0)`),
  #13 isceSifSendCmd (c), #14 sceSifInitRpc, #17 sceSifRegisterRpc (c: sid 0x12345), #19 sceSifSetRpcQueue, #22 sceSifRpcLoop
- sifman: #5 sceSifInit, #7 sceSifSetDma (c), #8 sceSifDmaStat (c), #29 sceSifCheckInit
- cdvdman: #4 sceCdInit, #5 sceCdStandby, #6 sceCdRead, #7 sceCdSeek, #8 sceCdGetError, #9 sceCdGetToc,
  #10 sceCdSearchFile (c), #11 sceCdSync, #12 sceCdGetDiskType (c), #13 sceCdDiskReady, #14 sceCdTrayReq (c: `(2,&x)`),
  #28 sceCdStatus, #37 sceCdCallback, #75 sceCdMmode
- ioman: #4 open (c: `(name, 1 | 0x602)`), #5 close, #6 read, #7 write, #8 lseek (c: `(fd,0,2)` for size)
- thbase: #4 CreateThread, #6 StartThread, #10 TerminateThread, #20 GetThreadId, #33 DelayThread, #34 GetSystemTime, #40 SysClock2USec
- thsemap: #4 CreateSema, #5 DeleteSema, #6 SignalSema, #7 iSignalSema, #8 WaitSema
- intrman #17/#18 CpuSuspendIntr/CpuResumeIntr; loadcore #5 FlushDcache; sysmem #4/#5/#7/#14;
  sysclib #5 longjmp?, #12 memcpy (c), #23 strcpy (c), #27 strlen; stdio #4 printf; vblank #5/#6
- libsd v1.05: #4 sceSdInit, #5 sceSdSetParam (c: `SetParam(0x981, vol)`), #6 GetParam, #7 SetSwitch,
  #8 GetSwitch, #9 SetAddr, #10 GetAddr, #11 SetCoreAttr, #15 ProcBatch, #17 VoiceTrans, #18 BlockTrans,
  #19 VoiceTransStatus, #20 BlockTransStatus, #23 SetEffectAttr, #25 ClearEffectWorkArea, #26 SetTransIntrHandler
  (libsd names other than SetParam are [guess]).

### Module start (entry 0x11d44) [verified, decomp.c FUN_00011d44]

```
FlushDcache; sceSifInitRpc(0); run C++ static constructors (FUN_00012214)
FUN_00010c40   msg channel: SetCmdBuffer(0x29014, 32 entries); AddCmdHandler(0, 0x10b98); AddCmdHandler(1, 0x10be4)
FUN_00002b30   CD layer: 3 semas, 3 sector caches (0x8000/0x10000/0x8000), 2 threads, "Cdvd-Request" queue
FUN_0000149c   file controller: message type 44 -> 0x154c; queues "FileController-Read" (prio 0x13)
               and "FileController-Open/Close" (prio 0x11), 16 items x 256 bytes each
FUN_00002fb8   ioman file queues "Cnfile-Reads", "Cnfile-Open/Close"
FUN_0001081c   sound RPC thread (sid 0x12345)
FUN_00010d8c   SIF cmd 0x80000001 (SET_SREG) to the EE: EE sreg 31 = IOP address of base+0x2a524 (its receive ring)
FUN_00010db8   spin until the IOP's own sreg 31 != 0 (set by the EE: the EE receive ring), store at 0x2b524
```
The EE side matches: boot code 0x1165a0..0x116600 calls f_00217548 (EE channel init), f_00211730
(registers its message handlers), f_00217650 (SET_SREG on the IOP: sreg 31 = **0x5fd8c0**),
then f_00217678 (spin until EE sreg 31 != 0, store at 0x5c59d0) [verified, gen/f_001.c 0x1165a0-0x1165f8,
f_026.c 0x217650, 0x2175d8 sends cid 0x80000001 with +16 = 31, +20 = 0x5fd8c0].
(Open question [guess]: the IOP start blocks until the EE sets sreg 31, so the EE must load IOPMAIN
without waiting for its start to finish. Irrelevant to the C version, which sets EE sreg 31 itself.)

## 2. Transport (both directions use the same library) [verified]

Each side owns a **send ring** (16 slots x 256-byte data + 16 x 32-byte packets) and a **receive
ring** (16 x 256 bytes) whose address it gives the other side through software register 31.

| | EE | IOP (module-relative) |
|---|---|---|
| receive ring (other side writes here) | **0x5fd8c0** (16 x 0x100) | 0x2a524 (16 x 0x100) |
| send data slots | 0x5feac0 + slot*0x100 | 0x29524 + slot*0x100 |
| send packets | 0x5fe8c0 + slot*0x20 | 0x29324 + slot*0x20 |
| send slot index | 0x5c59c8 (wraps at 16) | 0x292e0 (wraps at 16) |
| sequence counter | 0x4d9978 | 0x15038 |
| other side's ring (from sreg 31) | 0x5c59d0 | 0x2b524 |
| cid-0 type table (4 bytes/type) | 0x5fd620 | 0x291ac |
| cid-1 var table (8 bytes/type: dst, size) | 0x5fd660 | 0x29260 |

Send (EE f_002176e8 / interrupt variant f_002177d8; IOP FUN_00010f3c, cid 1 variant FUN_000110cc):
advance slot, wait for that slot's previous DMA, write packet `+0x0c = type`, `+0x10 = seq++`,
copy up to 256 bytes into the slot, then
`sceSifSendCmd(cid 0, pkt, 0x20, slotdata, other_ring + slot*0x100, 0x100)` — always 256 bytes.

The 32-byte SIF packet as received:

| off | field |
|---|---|
| +0x00 | psize 0x20 (low byte), dsize 0x100 (upper 24 bits) — filled by sifcmd |
| +0x04 | dest = address of the 256-byte block in the receiver's memory |
| +0x08 | cid: **0** (message) or 1 (variable copy) |
| +0x0c | opt = **message type** |
| +0x10 | sequence number (receivers ignore it) |
| +0x14..0x1f | unused (zero on the IOP side) |

Receive, cid 0 (IOP 0x10b98, EE f_002174a8): `table[pkt->opt](pkt->dest)` — the handler gets a
pointer to the 256-byte block. Runs in the SIF interrupt.
Receive, cid 1 (IOP 0x10be4, EE f_002174f0): `memcpy(var[opt].dst, pkt->dest, var[opt].size)`.

Registered types:
- IOP: type **44 (0x2c)** -> FUN_0000154c (only `jal` to the register function 0x10df4 is at 0x14c4)
  [verified]. No cid-1 vars (0x10e10 has no callers) [verified].
- EE: type **10** -> f_002304a8 (file replies), **12** -> f_002116b8 (name lookup), **13** -> f_002116a0
  (CD status) [verified: f_00230468 0x230494, f_00211730 0x211754/0x211764]; cid-1 var type 1 ->
  0x5c8fc0, 4 bytes (f_002176c8 at 0x1165bc) [verified], but the IOP never sends cid 1 (FUN_0001105c has no
  callers) [verified].
- EE also sends type **41** with 64 bytes `{?, 6, len, text...}` from f_002115f8 (a text channel);
  IOPMAIN has no handler for 41 (its table entry is zero) [verified], so retail never reaches it [guess].
  The C version should ignore any type other than 44.

## 3. EE -> IOP: type 44 commands (w0 = command)

FUN_0000154c dispatch [verified]: w0 = 2 -> "FileController-Read" queue (handler FUN_0000117c);
w0 = 8 and 13 handled at once in the interrupt; everything else -> "FileController-Open/Close"
queue (handler FUN_000012a0, switch on w0: 0, 1, 4, 10, 11; other values are silently ignored).
Queues copy the 256-byte block, so the ring slot can be reused.

### cmd 0 — init. No reply.
Builder: 0x116634-0x116650 [verified]. `w1 = -1`, `w2 = *(0x4d87b4)` (2 = DVD; 1 in the ELF data,
2 at run time), rest stack garbage (the observed 0x4e0000/0x5c94a8/0x10861c are leftovers).
IOP [verified FUN_000012a0 case 0]: `0x14c40 = w1` (ioman open retry limit, -1 = forever);
`0x14c70 = (w2 == 2) ? 0x14 : 0x12` (expected sceCdGetDiskType: PS2 DVD / PS2 CD, used by the
CD status check §4.3).

### cmd 1 — open. Reply: type 10, w0 = 5.

| word | by name (f_00230c00) | archive member (f_00230b58) |
|---|---|---|
| w0 | 1 | 1 |
| w2 | EE file object (echoed in the reply) | EE file object |
| w4 | garbage (copied to IOP obj+0, unused [guess]) | garbage |
| w6 | open mode (0 = read; 1 = write/create for ioman paths) | 0 |
| w7 | **-1** | archive index (>= 0) |
| w8 | — | byte offset in the archive file |
| w9 | — | size in bytes |
| +0x20 | file name, NUL-terminated (e.g. `\CDFILES.DAT;1`) | — |

w1, w3, w5 are stack garbage [verified: f_00230c00 stores only sp+0, 8, 24, 28, 32..; observed
block `00000001 3fb504f3 008e2200 ffffffff bf5105eb 3fb504f3 00000000 ffffffff "\CDFILES.DAT;1"`].
For the archive form the EE computes w8/w9 with f_0036e7e0: `w8 = off[idx] * 8`, `w9 = size[idx]` (§5).

IOP (FUN_000012a0 case 1 -> wrapper open FUN_000006d0) [verified]: take a free wrapper from a
pool of 16 (0x252ec, 0x40 bytes each; heap if exhausted), then
- `w7 < 0`, name starts with `\`: **CD file** (class vtable 0x12670): `sceCdSearchFile(&fl, name)`
  retried every 100 vblanks **forever** until found (FUN_00001810); stores LSN and size.
- `w7 < 0`, other name: **ioman file** (vtable 0x12a4c) via the Cnfile queue: `open(name, w6==1 ? 0x602 : 1)`,
  retried every 50 vblanks up to `0x14c40` times (forever if -1); size = `lseek(fd,0,SEEK_END)`.
- `w7 >= 0`: **archive window** (vtable 0x123e0, "Cmemfile"): base = w8, size = w9, pos 0; all reads
  go to the single global archive file (§cmd 11) at `base + pos`.

Reply (type 10) [verified 0x12a0 case 1]: `w0 = 5, w1 = request w2 (EE object), w2 = IOP handle
(wrapper address; 0 on failure), w3 = file size in bytes (0 on failure)`; rest of the 256 bytes
is IOP stack garbage.

EE expects [verified f_002304a8, f_00230b58/f_00230c00]: before sending, it sets the pending object
`*(0x4d9b58) = obj`, then **WaitSema(*(0x4d9b50))**. The type-10 handler checks `w1 == *(0x4d9b58)`
(else prints an error and does nothing), stores `obj+56 = w2` (IOP handle), `obj+60 = w3` (size),
`*(0x4d9b54) = obj`, `*(0x4d9b58) = 0`, and iSignalSema(*(0x4d9b50)). The open call returns
`obj+56 != 0`. So the handle may be any nonzero value; the EE only stores it and sends it back.

### cmd 2 — read. Reply: type 10, w0 = 6.

Builder f_00230810 `read(obj, buf, size)` [verified]:
`w0 = 2, w1 = obj+20 (EE request object R), w2 = obj+56 (IOP handle), w3 = buf (EE destination),
w4 = size, w5 = file position (obj+52 before the read)`; then `obj+52 += size`. The EE only sends
it when `obj+52 < file size`; it does not clamp size (the IOP does). It prints a warning (no-op in
retail) when buf or size is not 128-byte aligned. A second builder f_002309d0 reads
min(size,1024, filesize-pos) into a 64-aligned temporary buffer with the same layout.

IOP (FUN_0000117c, Read thread) [verified]: `h = w2`; unless h was aborted (cmd 13):
if `tell(h) != w5` seek to w5; then `readToEE(h, w3, w4)` (wrapper FUN_000008ec): loop while
`pos < filesize` and `done < w4`: read `min(w4-done, 0x10000)` bytes into the IOP buffer
(0x15280), `sceSifSetDma({src, dst = w3 + done, size, 0}, 1)`, wait for it. So exactly
**min(w4, filesize - w5)** bytes land at EE w3..; nothing else is written.
Then the reply: **the request block copied unchanged except w0 = 6**, sent as type 10.

EE expects [verified f_002304a8 case 6, f_00230590, f_00230568]: `R = w1`; `R+24 = w3`, `R+4 = w4`,
`R+8 = 1` (done). R layout: +0 pos, +4 size, +8 done flag, +12 owns-temp-buffer, +16 in flight,
+24 destination, +28 temp buffer. The next operation on the file busy-polls `R+8` (with interrupts
enabled), so the reply must arrive through the SIF interrupt. The byte count actually read is not
reported (w4 is the requested size).

### cmd 4 — close. No reply.
f_00230ce0 [verified]: `w0 = 4, w1 = obj, w2 = IOP handle`; EE clears obj+56. IOP: wrapper close
(inner close; CD: LSN = -1), return the wrapper to the pool.

### cmd 8 — answer to the IOP's name lookup (type 12, §4.2). No reply.
Built by the EE type-12 handler f_002116b8 and sent with the interrupt sender (type 44) [verified]:
`w0 = 8, w1 = IOP sema (echo), w3 = IOP wrapper (echo), w4 = colB of the entry, w7 = lookup result,
w8/w9 = archive offset/size when w7 >= 0, +0x20 = resolved name`. Lookup (f_0036e500 on CDFILES.DAT):
`w7 >= 0` archive index; `-1` a loose disc file with +0x20 = `\NAME;1`; `-2` not in the index
(+0x20 = the name as given). IOP (FUN_0000154c, interrupt): copy the block to 0x2b570,
iSignalSema(w1). The waiting thread then sets `w6 = mode` and opens it with the cmd-1 rules.

### cmd 10 — memory stats. No reply.
FUN_00010a78 -> FUN_000035c0 computes heap figures and discards them [verified]. No EE builder found.

### cmd 11 — open the archive file. No reply.
f_003e0ff0 [verified]: `w0 = 11, +0x20 = name`; sent once by the CDFILES loader right after it closes
CDFILES.DAT, with the archive name from the index, **"ARCHIVE.AR"** (f_0036e404; `*(0x4dd924) = 1`
in the ELF data) [verified]. The EE does not wait.
IOP (FUN_00000174 -> wrapper method 0x1c = FUN_000007bc) [verified]: create the global archive
wrapper (0x15250) if needed, send **type 12** `{w0 = 7, w1 = sema, w2 = wrapper, +0x0c = name}` to the
EE, WaitSema, then open it from the cmd-8 answer. For "ARCHIVE.AR" the index entry 5517 is a loose
file (flags 0, dir `\`), so the answer is `w7 = -1, +0x20 = "\ARCHIVE.AR;1"` -> CD file
(sceCdSearchFile) [verified by cdfiles.txt and f_0036e500's path building]. All later archive-window
opens (cmd 1, w7 >= 0) read through this file.

### cmd 13 — abort. No reply.
f_00230970 [verified]: `w0 = 13, w1 = IOP handle`. IOP (interrupt): handle+0x38 = 1 (read loops stop;
later cmd 2 on it skip the read but still reply), inner abort (no-op for CD files).

## 4. IOP -> EE messages

### 4.1 type 10 — file replies (w0 = 5 open, w0 = 6 read). See cmd 1 / cmd 2.
### 4.2 type 12 — name lookup request: `w0 = 7, w1 = IOP sema id, w2 = IOP wrapper, +0x0c = name`.
Only from cmd 11 (FUN_000007bc) [verified]. EE answers with cmd 8.
### 4.3 type 13 — CD status, payload one word (4 bytes copied, 256 sent).
FUN_000023c0 [verified]: 6 tray open / sceCdStatus()==1, 4 no disc, 5 unknown or wrong disc type
(vs 0x14c70), 0 or 2 ok (4 when the caller passes 4, else 2); also 0 at CD init (FUN_00002b30), which
is dropped because the EE ring is not known yet. EE handler f_002116a0 stores it at **0x4d9698**
(initial value 0 in the ELF), read by f_002117c8 [verified]. The C version can leave it at 0.

## 5. CDFILES.DAT ("filP" v4) [verified: EE loader f_0036dd38, lookup f_0036e450/f_0036e500,
## name decoder f_0036dc38, index->offset f_0036e7e0; decoder cdfiles.py reproduces 7748 sane names]

All little-endian u32. Header (0x00-0x37):

| off | value | meaning |
|---|---|---|
| 0x00 | "filP" | magic |
| 0x04 | 4 | version (>= 4 expected) |
| 0x08 | 0x40000000 | flag bit meaning "archive member" (-> 0x5c5f20) |
| 0x0c, 0x10 | 1, 1 | each nonzero skips a 128-byte block before the names blob |
| 0x14 | 4 | length of the path prefix string (at 0x38; here "") |
| 0x18 | 4 | length of the path suffix string (at 0x3c; here ";1") |
| 0x1c | 1 | number of directories |
| 0x20 | 4 | directory string table length |
| 0x24 | 7747 (NA) | archive members |
| 0x28 | 12 | archive name length |
| 0x2c | 8 | offset multiplier |
| 0x30 | 7748 (NF) | name entries |
| 0x34 | 0x2ab80 | names blob present (nonzero) |

Then, in order: dir offsets u32[ndirs] (0x40), dir strings (0x44: `\`), archive name (0x48:
`ARCHIVE.AR`), **off u32[NA] at 0x54** (byte offset = off * 8), **size u32[NA] at 0x7960** (bytes),
then per name entry u32[NF] arrays: name offset (0xf26c), flags, colB, colC; then token count M
(2451), token blob size K, u32[M] token offsets, the token blob, a u32 and 2 x 128 bytes (version 4,
flags at 0x0c/0x10), and the names blob (0x35eac..end).

Name i = concatenation of tokens: read bytes from `names + nameoff[i]` until 0; a byte b < 0x80 is
token b, else token `((b & 0x7f) << 8) | next byte`; token t is the string at `blob + tokoff[t-1]`.
Names are sorted for a binary search with strcmp (f_00444af4) [verified]; the query is first passed
through f_00373920 (case folding [guess]).

Lookup of a name (f_0036e500): binary search -> entry i; `flags & 0x40000000` -> archive index
`flags & ~0x40000000` (offset/size from the arrays); else a disc path
`prefix + dir[flags] + name + ";1"` (or `dir[flags & ~0x20000000] + name + ";1"` when bit 29 is set).
In this disc 7747 entries are archive members (index = entry number, offsets non-overlapping, 8-aligned,
covering ARCHIVE.AR to its end) and one is loose: entry 5517 `ARCHIVE.AR -> \ARCHIVE.AR;1`.
colB looks like an unpacked/allocation size, colC a hash or id (-1 for some) [guess].
ARCHIVE.AR itself starts with "ARCP" 2; member 0 is at offset 0 [verified, hexdump].

IOPMAIN never parses CDFILES.DAT; the EE does, and sends byte windows (cmd 1, w7 >= 0) [verified].

## 6. Sound RPC (sid 0x12345) [verified FUN_0000942c, FUN_000093d8, FUN_0000ace0]
Thread prio 0x1e; receive buffer 0x271e4 (0x800 bytes until 0x279e4 [guess]). Function 0 runs a
command list: `s16 count; repeat { u16 cmd; s16 nargs; u16 args[nargs]; }`, cmds 0..0x51+
(ace0.c); other function numbers print "Driver error: unknown command". The reply buffer is
0x279e4 (status). The EE binds it at 0x21506c (client 0x5cda50); not called before the current stop
point (run log). Out of scope here.

## 7. What the C version must do

Runtime needs (ps2box, not this game's code): a way to queue a raw 32-byte packet to the EE with
`+4 dest`, `+8 cid`, `+0xc opt` set. `sif.c`'s `reply()` only fills psize and cid and puts the body
at +16, so it cannot express a message [verified, ps2box runtime/sif.c reply()]. Optionally a hook for
the EE's SET_SREG 0x80000001 to the IOP (currently ignored); the value is the constant 0x5fd8c0.

Per received cid 0 / opt 44 block (`blk = g_iop_ram + (pkt+4)`), synchronously:

1. **cmd 0**: remember w2 (disc type). No reply.
2. **cmd 1**: allocate a handle (nonzero). `w7 < 0` and name starts with `\`: find the ISO-9660 file
   (strip `;1`), size from the directory. `w7 >= 0`: window (base w8, size w9) over ARCHIVE.AR.
   Reply type 10: `{5, blk.w2, handle, size}` (handle 0, size 0 on failure; the real IOP would
   retry forever instead).
3. **cmd 2**: `n = min(w4, size - w5)` (0 if w5 >= size); copy n bytes from file offset w5 (window:
   base + w5) to EE w3; reply type 10 with the block, w0 = 6.
4. **cmd 4**: free the handle. **cmd 13**: mark aborted (or ignore). **cmd 10**: ignore.
5. **cmd 11**: open `\ARCHIVE.AR;1` as the archive file (the EE's lookup answer is fixed on this
   disc). Faithful variant: send type 12 `{7, sema-token, wrapper-token, name}` and finish the open
   when cmd 8 arrives.

Reply delivery: write the 256-byte block to EE `0x5fd8c0 + slot*0x100` (slot = own counter 0..15),
then queue packet `{0x20 | 0x100<<8, 0x5fd8c0 + slot*0x100, 0, 10, seq++, 0, 0, 0}`; the EE's SIF
interrupt then calls f_002304a8.

**Minimal set to get past the CDFILES.DAT load:** cmd 0 (ignore), cmd 1 by name (`\CDFILES.DAT;1`,
reply 5), cmd 2 (copy + reply 6), cmd 4 (ignore). Directly after it the loader sends cmd 11
("ARCHIVE.AR"); the next loads will be archive-window opens (cmd 1, w7 >= 0) and reads, so cmd 11
plus the window form of cmd 1 are the next requirement [guess: order of the following requests
not yet observed at run time].

## 8. Unverified / open
- Whether the read DMA rounds sizes up to 16 bytes on hardware (tail overwrite) [guess: sifman rounds
  to qwords; the EE's 64/128-byte buffer alignment suggests it]. The C version writes exactly n bytes.
- Why the EE's module load does not deadlock on IOPMAIN's sreg-31 wait (§1).
- colB/colC meaning in CDFILES.DAT.
