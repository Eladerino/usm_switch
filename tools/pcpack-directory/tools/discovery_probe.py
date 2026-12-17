#!/usr/bin/env python3
"""Phase 1 correlation probe (desk only, never shipped as a heuristic).

Searches a pack's non-DDS-payload bytes for little-endian u32 encodings of
the scan's known offsets, ends and sizes, and reports where size hits
cluster.  This is how the directory was found; the runtime parser does not
use it.  Read-only.
"""
import collections
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pcpack_scan import scan  # noqa: E402


def probe(path):
    data = Path(path).read_bytes()
    entries, _, _ = scan(data)
    print(f"{Path(path).name}: {len(data)} bytes, {len(entries)} scan DDS")
    if not entries:
        return
    extents = [(e["offset"], e["end"]) for e in entries]
    index = collections.defaultdict(list)
    for o in range(0, len(data) - 3, 4):
        if not any(a <= o < b for a, b in extents):
            index[struct.unpack_from("<I", data, o)[0]].append(o)
    first = entries[0]["offset"]
    fields = {
        "absolute offset": lambda e: e["offset"],
        "offset+128": lambda e: e["offset"] + 128,
        "end": lambda e: e["end"],
        "offset-first (nonzero)": lambda e: e["offset"] - first or None,
        "size": lambda e: e["size"],
        "size-128": lambda e: e["size"] - 128,
    }
    for name, f in fields.items():
        hits = [index.get(f(e), []) if f(e) is not None else [] for e in entries]
        print(f"  {name}: {sum(1 for h in hits if h)}/{len(entries)} entries "
              f"have a non-payload u32 hit")
    size_hits = sorted({o for e in entries for o in index.get(e["size"], [])
                        if o < first})
    strides = collections.Counter(b - a for a, b in zip(size_hits, size_hits[1:]))
    print(f"  size hits before first payload: {size_hits[:24]}")
    print(f"  common strides between them: {strides.most_common(5)}")


if __name__ == "__main__":
    for pack in sys.argv[1:]:
        probe(pack)
