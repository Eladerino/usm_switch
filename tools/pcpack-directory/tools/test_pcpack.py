#!/usr/bin/env python3
"""Gate + negative tests.  Pass player-supplied packs; mutations in memory.

Expected counts are read from the packs themselves (scan vs directory),
not hard-coded, so this also works on a pack not held in Lane 7: a
directory that does not account byte-exactly for the scan fails here.
"""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pcpack_directory import DirectoryError, parse_directory  # noqa: E402
from pcpack_scan import scan  # noqa: E402

failures = 0


def check(name, cond):
    global failures
    print(f"  {name:<34} {'ok' if cond else 'FAIL'}")
    failures += not cond


def rejected(data):
    try:
        parse_directory(bytes(data))
        return False
    except DirectoryError:
        return True


for path in sys.argv[1:]:
    data = Path(path).read_bytes()
    parsed = parse_directory(data)
    scanned, bad, overlaps = scan(data)
    tex = [e for e in parsed["entries"] if e["type"] == 6]
    print(f"{Path(path).name}: {len(parsed['entries'])} entries, "
          f"{len(tex)} textures, {len(scanned)} scan DDS")
    check("byte-exact vs scan",
          {(e["offset"], e["size"]) for e in tex} ==
          {(e["offset"], e["size"]) for e in scanned})
    check("no rejected magics/overlaps", not bad and not overlaps)
    check("scan indices are 0..n-1",
          sorted(e["scan_index"] for e in tex) == list(range(len(tex))))
    check("empty rejected", rejected(b""))
    check("truncated header rejected", rejected(data[:400]))
    check("truncated payload rejected", rejected(data[:-4096]))
    check("zero file rejected", rejected(bytes(len(data))))

    def mutate(offset, value):
        m = bytearray(data)
        struct.pack_into("<I", m, offset, value)
        return m

    base = parsed["payload_base"]
    start = parsed["directory_offset"]
    check("corrupt base rejected", rejected(mutate(28, base + 16)))
    check("corrupt count[1] rejected",
          rejected(mutate(72 + 4, (1 << 24) | (parsed["counts"][1] + 1))))
    check("unexpected count[0] rejected",
          rejected(mutate(68, (1 << 24) | 3)))
    check("huge count rejected",
          rejected(mutate(76, (1 << 24) | 0xFFFFF)))
    first = parsed["entries"][0]
    check("entry overrun rejected",
          rejected(mutate(start + 12, len(data))))
    check("zero-size entry rejected", rejected(mutate(start + 12, 0)))
    if len(parsed["entries"]) > 1:
        other = parsed["entries"][1]
        check("overlapping entry rejected",
              rejected(mutate(start + 8, other["offset"] - base)))
    if tex:
        t = tex[0]
        m = bytearray(data); m[t["offset"]] = ord("X")
        check("corrupt DDS magic rejected", rejected(m))
        check("corrupt DDS width rejected",
              rejected(mutate(t["offset"] + 16, t["dds"]["width"] * 2)))
        sub = start + len(parsed["entries"]) * 16
        check("corrupt subtable rejected", rejected(mutate(sub + 4, 12345)))
        del first

print(f"FAILURES: {failures}" if failures else "all Python checks passed")
sys.exit(1 if failures else 0)
