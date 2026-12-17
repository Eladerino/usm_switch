#!/usr/bin/env python3
"""Desk comparison for the TexMod hash-log instrument. No TPF reading, no mod files.

Usage: texhash_compare.py texmod_hashes.txt HASHES [HASHES...]

HASHES is a text file the player supplies: an extracted texmod.def (lines
0xHASH|path), or a plain list with one 0xHASH a line. Paths are ignored and
never opened. 64-bit uMod hashes are reported and skipped, never truncated.

Prints matched/total per list and overall, the unmatched hashes, and the log's
own last summary. A clear majority of a suit pack and a UI pack is the gate for
even designing a loader; near zero means pitch or timing, and stopping. One
pack matching is not full support, and a TRUNCATED log proves nothing by absence.
"""
import re, sys
from pathlib import Path

HASH = re.compile(r"0[xX]([0-9A-Fa-f]+)")

def read_log(path):
    seen, summary = {}, None
    for line in Path(path).read_text(errors="replace").splitlines():
        if line.startswith("# summary"):
            summary = line
        elif line.startswith("0x"):
            f = line.split()
            if len(f) >= 4:
                seen.setdefault(int(f[0], 16), f[1:4])  # w h format, first line for the hash
    return seen, summary

def read_hashes(path):
    hashes, skipped64, junk = [], 0, 0
    for line in Path(path).read_bytes().decode("utf-8", "replace").splitlines():
        line = line.strip(" \t\r\n\x00")
        if not line:
            continue
        m = HASH.match(line.split("|", 1)[0].strip())
        if not m:
            junk += 1
        elif len(m.group(1)) > 8:
            skipped64 += 1
        else:
            hashes.append(int(m.group(1), 16))
    return hashes, skipped64, junk

def main(argv):
    if len(argv) < 3:
        print(__doc__); return 2
    seen, summary = read_log(argv[1])
    print(f"log: {len(seen)} unique hashes")
    print(f"last {summary}" if summary else "last summary: NONE (session killed early? lines still count)")
    if summary and "TRUNCATED" in summary:
        print("WARNING: log hit the unique cap; an absent hash proves nothing")
    total = matched = 0
    for path in argv[2:]:
        hashes, s64, junk = read_hashes(path)
        uniq = list(dict.fromkeys(hashes))
        hit = [h for h in uniq if h in seen]
        total += len(uniq); matched += len(hit)
        print(f"\n{path}: {len(hit)}/{len(uniq)} matched"
              + (f" ({100*len(hit)/len(uniq):.1f}%)" if uniq else "")
              + f", {len(hashes)-len(uniq)} duplicate lines, {s64} 64-bit skipped, {junk} unreadable lines")
        for h in hit:
            w, ht, fmt = seen[h]; print(f"  match 0x{h:08X} {w}x{ht} format {fmt}")
        for h in uniq:
            if h not in seen: print(f"  absent 0x{h:08X}")
    print(f"\noverall: {matched}/{total} matched")
    return 0

if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
