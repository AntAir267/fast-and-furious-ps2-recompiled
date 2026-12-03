#!/bin/bash
# Smoke route (DESIGN.md decision 18): build, then the demo route headless on the virtual clock
# with FAF_DEMO_NOW=1 into the attract demo's 3D (about VBLANK 4250-4500). Passes when it reaches
# VBLANK 4600 with no fatal error and no bad triangle (PS2_GS_PROBE=0,0:bad). About 7-10 minutes
# on a fast desktop CPU. Also the farm's cross-check smoke line.
set -u
cd "$(dirname "$0")/.."
mkdir -p work
make JOBS="${T7_JOBS:-8}" > work/smoke-build.log 2>&1 || { echo "smoke: build failed"; tail -20 work/smoke-build.log; exit 1; }
PS2_VCLOCK=2 FAF_IOP_CORE=1 FAF_DEMO_NOW=1 PS2_GS_PROBE=0,0:bad \
PS2_PAD_SCRIPT="1500:start:8,1700:start:8,1900:start:8,2100:start:8" \
    timeout 1200 build/faf --headless --frames 4600 > work/smoke-run.log 2>&1
rc=$?
log=work/smoke-run.log
if [ $rc -ne 0 ]; then echo "smoke: the game exited $rc"; tail -20 "$log"; exit 1; fi
grep -q -- '--frames 4600 reached' "$log" || { echo "smoke: VBLANK 4600 not reached"; tail -20 "$log"; exit 1; }
if grep -q -i 'FATAL\|fell off\|no translated function' "$log"; then echo "smoke: fatal error"; grep -i -m5 'FATAL\|fell off\|no translated function' "$log"; exit 1; fi
bad=$(grep -c 'gsbad VBLANK' "$log")
[ "$bad" -eq 0 ] || { echo "smoke: $bad bad triangles"; grep -m3 'gsbad VBLANK' "$log"; exit 1; }
grep -q 'FAF_DEMO_NOW: the title starts' "$log" || { echo "smoke: the title screen never came"; exit 1; }
echo "smoke: PASS (title, attract demo in 3D, no bad triangles)"
