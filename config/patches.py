# The Fast and the Furious: where the port changes the game's code (AntStation tools/eec.py).
# Online play is removed (the maintainer's decision, 2026-11-18: "remove any online code/menu references entirely").
# Patch points and evidence: work/online/REMOVAL.md (not in git) and DESIGN.md decision 13.
PATCH_ENTRY = {
    # network/voice start-up: loads NETCNF, EZNETCNF, DEV9, SNSTKREL and LGAUD, binds the SN
    # stack and ezNetCnf, starts the net thread. Skipped; sets the game's own "no network
    # adapter" flag (0x4d9a2c) that every net-status query respects.
    0x2224e0: 'if (hook_no_network(c)) return;',
    0x39f358: 'return;',                              # the only way into the online/LAN/sign-in screens
    0x223b70: 'c->r[2].d[0] = 0; return;',            # voice (LGAUD) start-up: the game's "startup failed"
    0x21ff00: 'return;',                              # per-frame GameSpy update (dormant offline)
    0x17b680: 'c->r[2].d[0] = 0; return;',            # per-frame Net::Update (dormant offline)
    # movies: Play(a0, name, a2) only queues the movie for the game's libmpeg/IPU player, which
    # needs an IPU the toolkit doesn't have. The hook skips it (the game's state then reads as
    # "finished", like a missing file) until a native player plays it. DESIGN.md decision 16.
    0x360118: 'if (hook_movie_play(c)) return;',
}
PATCH_AFTER = {
    # test switch FAF_DEMO_NOW=1: the title's attract launcher (AttractLauncherState update
    # 0x19d6e8) starts the next attract demo at once instead of after 30 s idle. DESIGN.md decision 20.
    0x19d734: 'hook_demo_now(c);',
}
PATCH_JUMP = {
    0x1a3074: 0x1a30c8,                               # main menu: no Sign In / Sign Out
    0x1a3888: 0x1a38e0,                               # Multiplayer: no LAN / Online (Split Screen, Back stay)
}
HOOKS = ['int hook_no_network(CPU *c);', 'int hook_movie_play(CPU *c);', 'void hook_demo_now(CPU *c);']
