#!/usr/bin/env python3
"""Compare our function discovery with Ghidra's.

  ghcheck.py SLUS_214.49 work/funcs-ours.tsv work/funcs-ghidra.tsv

Reports Ghidra starts we don't have (split by whether they fall inside one of ours, i.e. we
would still translate the code but not as its own entry point) and our starts Ghidra lacks,
each broken down by how we found them.
"""
import bisect, collections, sys
sys.path.insert(0, __file__.rsplit("/", 1)[0])
from ps2elf import Elf


def load(path, with_how=False):
    out = {}
    for line in open(path):
        if line.startswith("addr"):
            continue
        f = line.rstrip("\n").split("\t")
        out[int(f[0], 16)] = (int(f[1]), f[2] if len(f) > 2 else "")
    return out


def main():
    elf = Elf(sys.argv[1])
    ranges = [(a, b) for n, a, b in elf.code_ranges()]
    incode = lambda a: any(x <= a < y for x, y in ranges)
    ours = load(sys.argv[2])
    gh = {a: v for a, v in load(sys.argv[3]).items() if incode(a)}
    order = sorted(ours)
    print(f"ours {len(ours)}, ghidra {len(gh)} (in .text/.textWriteDMA)")
    print(f"both {len(set(ours) & set(gh))}")

    miss = sorted(set(gh) - set(ours))
    print(f"\nghidra starts not ours: {len(miss)}")
    for a in miss[:25]:
        i = bisect.bisect_right(order, a) - 1
        o = order[i]
        w = elf.u32(a)
        print(f"  {a:08x} ghidra size {gh[a][0]:6}  inside ours {o:08x} (+{a - o:#x}, {ours[o][1]})  first word {w:08x}")

    extra = sorted(set(ours) - set(gh))
    by = collections.Counter(ours[a][1] for a in extra)
    print(f"\nour starts not ghidra's: {len(extra)} {dict(by)}")
    for how in by:
        sample = [a for a in extra if ours[a][1] == how][:6]
        print(f"  {how}: " + " ".join(f"{a:08x}" for a in sample))


if __name__ == "__main__":
    main()
