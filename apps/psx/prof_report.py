#!/usr/bin/env python3
"""Reads the PlayStation app's profile windows (psx_prof.c, /sd/review/prof/wNN.txt) and prints where
each core spent its time: per function of the app's ELF, the JIT's code cache as one line, and other
addresses (launcher, ROM, idle) by 4 KB page.

    python apps/psx/prof_report.py build/apps/psx/psx.elf w05.txt [w06.txt ...] [--top 40]
        [--launcher launcher/build_p4v1_sdio/launcher_p4v1_sdio.elf]   (the board's exact launcher build)
Windows given together are added up. Needs pyelftools."""
import argparse, bisect, collections, sys
from elftools.elf.elffile import ELFFile


def launcher_symbols(elf_path):
    with open(elf_path, "rb") as f:
        elf = ELFFile(f)
        tab = elf.get_section_by_name(".symtab")
        syms = sorted((s["st_value"], s["st_size"], s.name) for s in tab.iter_symbols()
                      if s["st_info"]["type"] == "STT_FUNC" and s.name and s["st_value"])
    return syms


def symbols(elf_path):
    with open(elf_path, "rb") as f:
        elf = ELFFile(f)
        tab = elf.get_section_by_name(".symtab")
        syms = sorted((s["st_value"], s["st_size"], s.name) for s in tab.iter_symbols()
                      if s["st_info"]["type"] in ("STT_FUNC", "STT_NOTYPE") and s.name and s["st_value"]
                      and not s.name.startswith((".L", "$")))
        code = [(sec["sh_addr"], sec["sh_addr"] + sec["sh_size"]) for sec in elf.iter_sections()
                if sec["sh_flags"] & 4 and sec["sh_size"]]     # SHF_EXECINSTR
    anchor = next(v for v, _, n in syms if n == "psx_prof_mark")
    syms = [s for s in syms if any(lo <= s[0] < hi for lo, hi in code)]
    return syms, anchor, code


def region(pc):
    """The P4's address map, for PCs outside the app"""
    if 0x4ff00000 <= pc < 0x4ffc0000:
        return "SRAM (launcher/IDF IRAM, idle)"
    if 0x4fc00000 <= pc < 0x4fc20000:
        return "ROM"
    if 0x40000000 <= pc < 0x44000000:
        return "flash (launcher)"
    if 0x48000000 <= pc < 0x50000000:
        return "PSRAM"
    return "?"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("elf")
    ap.add_argument("windows", nargs="+")
    ap.add_argument("--top", type=int, default=40)
    ap.add_argument("--launcher")
    a = ap.parse_args()
    syms, elf_anchor, code = symbols(a.elf)
    addrs = [s[0] for s in syms]
    lsyms = launcher_symbols(a.launcher) if a.launcher else []
    laddrs = [s[0] for s in lsyms]
    hist = [collections.Counter(), collections.Counter()]
    total = [0, 0]
    for w in a.windows:
        with open(w) as f:
            anchor = int(f.readline().split()[1], 16)
            _, jb, js = f.readline().split()
            jb, js = int(jb, 16), int(js)
            f.readline()
            off = anchor - elf_anchor
            for line in f:
                parts = line.split()
                pc, core, n = int(parts[0], 16), int(parts[1]), int(parts[2])
                total[core] += n
                if jb <= pc < jb + js:
                    name = "[JIT code]"
                else:
                    e = pc - off
                    i = bisect.bisect_right(addrs, e) - 1
                    if 0 <= i and any(lo <= e < hi for lo, hi in code):
                        name = syms[i][2]
                    else:
                        j = bisect.bisect_right(laddrs, pc) - 1
                        if lsyms and j >= 0 and pc < lsyms[j][0] + max(lsyms[j][1], 4):
                            name = "launcher " + lsyms[j][2]
                        else:
                            name = "[other %s %08x]" % (region(pc), pc & ~0xffff)
                hist[core][name] += n
    for core in (0, 1):
        if not total[core]:
            continue
        print("core %d: %d samples (%.1f s at 2 kHz)" % (core, total[core], total[core] / 2000))
        for name, n in hist[core].most_common(a.top):
            print("  %5.1f %%  %s" % (100.0 * n / total[core], name))
        print()


if __name__ == "__main__":
    sys.exit(main())
