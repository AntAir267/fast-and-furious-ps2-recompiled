/* The Fast and the Furious (NTSC-U SLUS_214.49) on ps2box: what the toolkit needs to know about
   this game, and its own IOP module, IOPMAIN.IRX. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel.h"
#include "game.h"
#include "iop.h"

/* IOPMAIN.IRX, the game's own IOP module (its file system and streaming). At start it publishes
   the IOP address of its command ring in SIF software register 31; the game DMAs 256-byte
   command blocks there (ring slot * 256) and sends SIF command 0 [verified 2026-11-06:
   f_00217678 waits for sreg 31; 0x217700 sends cid 0 with 256 bytes to sreg31 + slot * 256].
   Command 0 is an init carrying EE addresses; command 1 asks for "\CDFILES.DAT;1" (the archive
   index). The commands are M2 work: logged for now. */
#define IOPMAIN_RING 0x001a0000u
/* The EE's own 16-slot receive ring for IOPMAIN's replies [verified: work/iopmain/SPEC.md,
   f_00217650 sends it in a SET_SREG]. Messages are SIF cid 0 with a 32-byte packet: +4 the
   256-byte block's address, +0xc the message type, +0x10 a sequence number. IOPMAIN takes
   type 44 (block word 0 = command); the EE takes type 10 (file replies). */
#define EE_RING 0x005fd8c0u
static u32 ee_slot, ee_seq;
static void to_ee(u32 type, const u32 *block) {
    u32 at = EE_RING + (ee_slot++ & 15) * 256;
    sif_ee_write(at, block, 256);
    u32 pkt[8] = { 0x20 | (0x100 << 8), at, 0, type, ee_seq++, 0, 0, 0 };
    sif_ee_packet(pkt);
}

/* open files: a byte window [base, base + size) of the disc (LSN * 2048 + offset) */
typedef struct File { int used; u64 base; u32 size; } File;
static File files[64];
static u64 archive_base; static int have_archive;

static int file_new(u64 base, u32 size) {
    for (int h = 1; h < 64; h++) if (!files[h].used) { files[h] = (File){1, base, size}; return h; }
    LOG("IOPMAIN: out of file handles");
    return 0;
}

static void read_bytes(u64 at, u8 *dst, u32 n) {
    static u8 sec[2048];
    while (n) {
        u32 lsn = (u32)(at / 2048), o = (u32)(at % 2048), take = 2048 - o;
        if (take > n) take = n;
        if (cd_read(lsn, 1, sec) != 0) { memset(dst, 0, take); LOG("IOPMAIN: read past the disc at lsn %u", lsn); }
        else memcpy(dst, sec + o, take);
        dst += take; at += take; n -= take;
    }
}

static void iopmain_cmd(u32 cid, const u8 *pkt) {
    u32 w[8];
    memcpy(w, pkt, 32);
    if (cid != 0 || w[3] != 44) { LOG("IOPMAIN: message cid %u type %u not handled", cid, w[3]); return; }
    u32 b[64];
    memcpy(b, g_iop_ram + (w[1] & 0x1fffffu), 256);
    switch (b[0]) {
    case 0: case 4: case 10: case 13:                   /* init, close, memory stats, abort */
        if (b[0] == 4 && b[2] < 64) files[b[2]].used = 0;
        return;
    case 1: {                                            /* open: by name (w7 = -1) or archive member */
        u32 reply[64] = { 5, b[2], 0, 0 };
        if (b[7] == 0xffffffffu) {
            char name[64]; memcpy(name, &b[8], 63); name[63] = 0;
            u32 lsn, size;
            if (name[0] == '\\' && cd_find(name, &lsn, &size) == 0) { reply[2] = file_new((u64)lsn * 2048, size); reply[3] = size; }
            else LOG("IOPMAIN: open \"%s\" not found", name);
            LOG("IOPMAIN: open \"%s\" -> handle %u, %u bytes", name, reply[2], reply[3]);
        } else {
            if (!have_archive) LOG("IOPMAIN: archive member %u opened before the archive", b[7]);
            reply[2] = file_new(archive_base + b[8], b[9]); reply[3] = b[9];
            TRACE("IOPMAIN: open member %u at +%#x, %u bytes -> handle %u", b[7], b[8], b[9], reply[2]);
        }
        to_ee(10, reply);
        return;
    }
    case 2: {                                            /* read: handle, EE destination, size, position */
        File *f = b[2] < 64 && files[b[2]].used ? &files[b[2]] : NULL;
        u32 n = 0;
        if (f && b[5] < f->size) { n = f->size - b[5]; if (n > b[4]) n = b[4]; }
        if (n) {
            static u8 tmp[1 << 20];
            for (u32 done = 0; done < n; ) {
                u32 take = n - done > sizeof tmp ? (u32)sizeof tmp : n - done;
                read_bytes(f->base + b[5] + done, tmp, take);
                sif_ee_write(b[3] + done, tmp, take);
                done += take;
            }
        }
        TRACE("IOPMAIN: read handle %u pos %u size %u -> %u bytes to %08x", b[2], b[5], b[4], n, b[3]);
        b[0] = 6;
        to_ee(10, b);
        return;
    }
    case 11: {                                           /* open the global archive */
        u32 lsn, size;
        if (cd_find("\\ARCHIVE.AR;1", &lsn, &size) == 0) { archive_base = (u64)lsn * 2048; have_archive = 1; }
        LOG("IOPMAIN: archive %s (lsn %u)", have_archive ? "open" : "NOT FOUND", (u32)(archive_base / 2048));
        return;
    }
    }
    static int unk; if (unk++ < 20) LOG("IOPMAIN: command %u not handled", b[0]);
}

/* LGDEVW.IRX: Logitech's USB steering-wheel driver (RPC 0x046d046d; enumeration, reads, force
   feedback; its user is the wheel poll 0x21b428). lgDevInit halts the game unless fn 12's reply
   word 1 is 0x010c0200 (1.12.002) [verified: 0x114e58]. Enumeration (fn 1, from 0x1150d8) asks for
   device 0, 1, 2... while reply word 0 >= 0: answer "no device" (negative) [verified loop; the
   exact Logitech error code is a guess]. No wheel is passed through yet. */
static void rpc_lgdev(u32 fno, const u8 *in, u32 insize, u8 *out, u32 *outsize, u32 ee_recv) {
    (void)in; (void)insize; (void)ee_recv;
    if (fno == 12 && *outsize >= 8) { u32 ver = 0x010c0200; memcpy(out + 4, &ver, 4); return; }
    if (fno == 1 && *outsize >= 4) { u32 none = 0x80000001u; memcpy(out, &none, 4); return; }
    static int seen[64]; if (fno < 64 && !seen[fno]++) LOG("LGDEV fn %u (%u bytes back): zeros", fno, *outsize);
}

/* Online play is removed (DESIGN.md decision 13). 0x2224e0 would load the network and voice
   modules and start the SN stack; instead set the game's own "DEV9 failed / no network adapter"
   flag, which every net-status query respects; its only caller ignores the result [verified:
   work/online/REMOVAL.md]. */
int hook_no_network(CPU *c) { (void)c; WRF32(0x4d9a2c, 1); return 1; }

/* IOPMAIN's sound driver (RPC 0x12345, docs/IOPMAIN.md §6): fn 0 runs a command list
   `s16 count; { u16 cmd; s16 nargs; u16 args[nargs]; }...` and replies with the status block
   (IOP 0x279e4). Answered with zeros for now; the commands are logged, each distinct one once. */
static void rpc_sound(u32 fno, const u8 *in, u32 insize, u8 *out, u32 *outsize, u32 ee_recv) {
    (void)out; (void)outsize; (void)ee_recv;
    const u16 *p = (const u16 *)in, *end = (const u16 *)(in + insize);
    if (fno != 0 || insize < 2) { LOG("SOUND fn %u not handled", fno); return; }
    int count = (s16)*p++;
    static u32 seen[256]; static int nseen;
    for (int i = 0; i < count && p + 2 <= end; i++) {
        u16 cmd = p[0]; int n = (s16)p[1]; p += 2;
        if (n < 0 || p + n > end) break;
        u32 key = cmd | (u32)(n ? p[0] : 0) << 16; int dup = 0;
        for (int k = 0; k < nseen; k++) if (seen[k] == key) dup = 1;
        if (!dup && nseen < 256) {
            seen[nseen++] = key;
            char s[160]; int o = snprintf(s, sizeof s, "SOUND cmd %#x (%d args):", cmd, n);
            for (int k = 0; k < n && k < 24 && o < (int)sizeof s - 6; k++) o += snprintf(s + o, sizeof s - o, " %04x", p[k]);
            LOG("%s", s);
            if (cmd == 0x1f && n > 3) LOG("SOUND cmd 0x1f name \"%.*s\"", (int)(2 * (n - 3)), (const char *)(p + 3));
        }
        p += n;
    }
}

/* Movies. The game's movie module (0x35ff28-0x362338) streams a .pss through IOPMAIN and decodes
   it with Sony's libmpeg on the IPU from a worker thread (0x361670). Its interface [verified:
   gen/ code of each function, 2026-11-18]: Play 0x360118(a0, name, a2) copies the name to
   0x664060 and sets the request 0x5c5e84; the per-frame update 0x361eb8 opens it (0x360178) and
   sets "playing" 0x5c5ea4; IsFinished 0x3605f0 = no request and ("ended" 0x5c5eb4 or not
   playing); PictureReady 0x3605e0 = 0x5c5eac. The front end (0x38f4e8, 0x38f5a4) plays, then waits
   for PictureReady or IsFinished and calls Stop 0x360578 once finished. The toolkit has no IPU,
   so every movie hung at its first picture (the black screen from VBLANK 7800). Returning
   without queueing leaves the state "finished" at once, as for a missing file. */
int hook_movie_play(CPU *c) {
    const char *name = guest_ptr((u32)c->r[5].d[0]);
    LOG("movie: %s skipped (no native player for this game yet)", name ? name : "?");
    /* test switch FAF_GIFLOG_AFTER_TITLE=K: the toolkit's PS2_GIFLOG logs the VBLANK K after the
       title movie is asked for (the title screen is up by then on any PC speed) */
    const char *k = getenv("FAF_GIFLOG_AFTER_TITLE");
    if (k && name && strstr(name, "title")) {
        extern long g_giflog_frame; extern u64 g_gs_frame;
        g_giflog_frame = (long)g_gs_frame + atol(k);
        LOG("FAF_GIFLOG_AFTER_TITLE: logging VBLANK %ld", g_giflog_frame);
    }
    return 1;
}

/* Test switch FAF_DEMO_NOW=1 (for 3D checks): the title screen starts its attract demo at once.
   AttractLauncherState's update (0x19d6e8), in its idle state, compares its start time (+532)
   with "now" (0x4ddbac) minus the idle delay (0x4d95f4, 30.0 s), and on timeout launches the
   next demo (0x19d7c0) [verified: gen/ code of 0x19d550 (constructor), 0x19d6e8, 0x19d7c0, and
   its vtable at 0x523fe8, 2026-11-27]. The hook runs just before the start time is read and
   makes it -1e30, so the delay has always passed. Off by default; the game is unchanged. */
void hook_demo_now(CPU *c) {
    static int on = -1;
    if (on < 0) { const char *e = getenv("FAF_DEMO_NOW"); on = e && *e == '1'; if (on) LOG("FAF_DEMO_NOW: the title starts its attract demo at once"); }
    if (on) WR32((u32)c->r[16].d[0] + 532, 0xf149f2cau);       /* -1e30f */
}

static rpc_fn rpc_server(u32 sid, const char **name) {
    if (sid == 0x046d046d) { *name = "LGDEV (Logitech wheel)"; return rpc_lgdev; }
    if (sid == 0x12345) { *name = "IOPMAIN sound"; return rpc_sound; }
    return NULL;
}

static void module_loaded(const char *path, int id) {
    (void)id;
    if (strstr(path, "IOPMAIN")) sif_set_ee_sreg(31, IOPMAIN_RING);
}

/* Test switch FAF_IOP_CORE=1: run LIBSD.IRX, SDRDRV.IRX (libsdr's RPC 0x80000701) and IOPMAIN.IRX for real on the toolkit's IOP core
   instead of the C IOPMAIN above (sound driver included). Needs cdvdman on the core. */
static const char *core_modules[4];
static void init(void) {
    const char *e = getenv("FAF_IOP_CORE");
    if (e && *e == '1') { core_modules[0] = "LIBSD.IRX"; core_modules[1] = "SDRDRV.IRX"; core_modules[2] = "IOPMAIN.IRX"; }
}

const Ps2Game g_game = {
    .name = "The Fast and the Furious",
    .boot = "SLUS_214.49",
    .share_dir = "fastfurious-native",
    .iso = "Fast and the Furious, The (USA).iso",
    .loadfile_version = "3000",     /* [verified 2026-11-06: 0x454a78 compares with "3000"] */
    .sif_user_cmd = iopmain_cmd,
    .module_loaded = module_loaded,
    .rpc_server = rpc_server,
    .init = init,
    .iop_modules = core_modules,
};
