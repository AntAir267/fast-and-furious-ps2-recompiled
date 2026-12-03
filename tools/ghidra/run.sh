#!/bin/sh
# Headless Ghidra over the game ELF; writes work/funcs-ghidra.tsv. Log: work/ghidra.log.
# --list-only: skip analysis and list functions from the saved project (work/ghidra-proj).
# REA refuses PS2 MIPS, so Ghidra is run directly. Ghidra has no R5900 language: the
# generic 64-bit MIPS with 32-bit addresses decodes everything but MMI/lq/sq/COP2 macro ops.
set -e
here=$(cd "$(dirname "$0")/../.." && pwd)
gh=${GHIDRA_INSTALL_DIR:-$HOME/.local/opt/ghidra_12.1.4_PUBLIC}
proj=$here/work/ghidra-proj
mkdir -p "$proj"
export JAVA_HOME=${JAVA_HOME:-$(ls -d /usr/lib/jvm/java-25* 2>/dev/null | head -1)}
export FAF_OUT="$here/work/funcs-ghidra.tsv"
if [ "$1" = "--list-only" ] && [ -d "$proj/faf.rep" ]; then
    # reuse the saved analysis
    "$gh/support/analyzeHeadless" "$proj" faf -process SLUS_214.49 -noanalysis -readOnly \
        -scriptPath "$here/tools/ghidra" -postScript FafListFunctions.java \
        > "$here/work/ghidra-list.log" 2>&1
else
    "$gh/support/analyzeHeadless" "$proj" faf -overwrite \
        -import "$here/work/disc/SLUS_214.49" \
        -processor MIPS:LE:64:64-32addr \
        -scriptPath "$here/tools/ghidra" -postScript FafListFunctions.java \
        > "$here/work/ghidra.log" 2>&1
fi
