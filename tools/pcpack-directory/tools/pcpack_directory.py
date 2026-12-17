#!/usr/bin/env python3
"""Original, read-only PCPACK directory parser and gate checker (Lane 7).

The layout below was derived empirically on 2026-12-15 from the four packs
held from the player's own dump, using the strict DDS scan in
pcpack_scan.py as ground truth.  No third-party parser code, tool, or
format constant was used.  See ../RECORD.md for the evidence and limits.

Observed layout (all little-endian u32):
  24: header-chunk offset (48 in every held pack)
  28: payload base (= 48 + header-chunk size at 56)
  64: 15 count pairs, 8 bytes each: zero field, count | (1 << 24).
      count[1] = directory entries, count[2] = textures.
  directory at 768 + align8(count[0] * 4), 16 bytes per record:
      id, type, offset relative to payload base, size.  Type 6 = DDS.
  then a texture subtable, 12 bytes per type-6 entry in directory order:
      id, (size << 8) | 1, relative offset.

count[0]'s element size is inferred from only two observed values (0 and
11), so nothing here is trusted on layout alone: any structural, bounds,
overlap, subtable or DDS mismatch rejects the whole directory, and the
caller is expected to fall back to the scan.  Rejecting wholesale rather
than dropping one entry keeps scan-index selection stable.
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from pcpack_scan import scan, validate_dds  # noqa: E402

HEADER_CHUNK_OFFSET = 48
COUNT_PAIRS_AT = 64
COUNT_PAIRS = 15
FIXED_HEADER_END = 768
TEXTURE_TYPE = 6


class DirectoryError(ValueError):
    pass


def _u32(data, offset):
    if offset < 0 or offset + 4 > len(data):
        raise DirectoryError(f"u32 read out of bounds at {offset}")
    return struct.unpack_from("<I", data, offset)[0]


def parse_directory(data):
    if len(data) < FIXED_HEADER_END:
        raise DirectoryError("file smaller than the fixed header")
    if _u32(data, 24) != HEADER_CHUNK_OFFSET:
        raise DirectoryError("header-chunk offset field is not 48")
    base = _u32(data, 28)
    if base != HEADER_CHUNK_OFFSET + _u32(data, 56):
        raise DirectoryError("payload base != 48 + header-chunk size")
    if not (FIXED_HEADER_END <= base <= len(data)):
        raise DirectoryError("payload base out of bounds")
    if _u32(data, 60) != 0xFFFF:
        raise DirectoryError("header-chunk marker at 60 is not 0xffff")

    counts = []
    for i in range(COUNT_PAIRS):
        if _u32(data, COUNT_PAIRS_AT + i * 8) != 0:
            raise DirectoryError(f"count pair {i} pointer field is nonzero")
        raw = _u32(data, COUNT_PAIRS_AT + i * 8 + 4)
        if raw >> 24 != 1:
            raise DirectoryError(f"count pair {i} top byte is not 1")
        counts.append(raw & 0xFFFFFF)

    entry_count, texture_count = counts[1], counts[2]
    if entry_count > len(data) // 16 or texture_count > entry_count:
        raise DirectoryError("implausible entry/texture counts")
    start = FIXED_HEADER_END + ((counts[0] * 4 + 7) & ~7)
    subtable = start + entry_count * 16
    if subtable + texture_count * 12 > base:
        raise DirectoryError("directory/subtable overrun the header chunk")

    entries = []
    for i in range(entry_count):
        ident, kind, rel, size = struct.unpack_from("<4I", data, start + i * 16)
        offset = base + rel
        if size == 0 or offset < base or offset + size > len(data):
            raise DirectoryError(f"entry {i} extent out of bounds")
        entries.append({"directory_index": i, "id": ident,
                        "id_hex": f"0x{ident:08x}", "type": kind,
                        "offset": offset, "size": size, "end": offset + size})

    ordered = sorted(entries, key=lambda e: e["offset"])
    for a, b in zip(ordered, ordered[1:]):
        if b["offset"] < a["end"]:
            raise DirectoryError("directory entries overlap")

    textures = [e for e in entries if e["type"] == TEXTURE_TYPE]
    if len(textures) != texture_count:
        raise DirectoryError("type-6 count != count[2]")
    for i, e in enumerate(textures):
        ident, packed, rel = struct.unpack_from("<3I", data, subtable + i * 12)
        if (ident, rel) != (e["id"], e["offset"] - base) or \
                e["size"] >= (1 << 24) or packed != (e["size"] << 8) | 1:
            raise DirectoryError(f"texture subtable mismatch at {i}")
        dds = validate_dds(data, e["offset"])
        if not isinstance(dds, dict):
            raise DirectoryError(f"type-6 entry {i} is not a valid DDS: {dds}")
        if dds["size"] != e["size"]:
            raise DirectoryError(f"type-6 entry {i} DDS size != directory size")
        e["dds"] = {k: dds[k] for k in
                    ("width", "height", "format", "mip_count_field", "levels")}
    # Scan index is file order, not directory order.
    for i, e in enumerate(sorted(textures, key=lambda t: t["offset"])):
        e["scan_index"] = i
    return {"payload_base": base, "counts": counts, "directory_offset": start,
            "entries": entries}


def gate(path):
    data = Path(path).read_bytes()
    parsed = parse_directory(data)
    scanned, rejected, overlaps = scan(data)
    scan_set = {(e["offset"], e["size"]) for e in scanned}
    dir_set = {(e["offset"], e["size"]) for e in parsed["entries"]
               if e["type"] == TEXTURE_TYPE}
    return {
        "pack": Path(path).name,
        "file_size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "payload_base": parsed["payload_base"],
        "counts": parsed["counts"],
        "directory_offset": parsed["directory_offset"],
        "entry_count": len(parsed["entries"]),
        "types": {str(t): sum(1 for e in parsed["entries"] if e["type"] == t)
                  for t in sorted({e["type"] for e in parsed["entries"]})},
        "gate": {
            "scan_dds": len(scan_set),
            "directory_textures": len(dir_set),
            "byte_exact": scan_set == dir_set,
            "missing": sorted(scan_set - dir_set),
            "extra": sorted(dir_set - scan_set),
            "scan_rejected_magics": len(rejected),
            "scan_overlaps": overlaps,
            "directory_overlaps": 0,  # parse_directory rejects any
            "all_entries_in_bounds": True,
        },
        "entries": parsed["entries"],
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("packs", nargs="+")
    ap.add_argument("--out-dir")
    args = ap.parse_args()
    rc = 0
    for pack in args.packs:
        try:
            m = gate(pack)
        except DirectoryError as exc:
            print(f"{Path(pack).name}: DIRECTORY REJECTED ({exc}); use scan")
            rc = 1
            continue
        g = m["gate"]
        print(f"{m['pack']}: base {m['payload_base']}, directory at "
              f"{m['directory_offset']}, {m['entry_count']} entries "
              f"{m['types']}, DDS {g['directory_textures']}/{g['scan_dds']} "
              f"byte-exact={g['byte_exact']}")
        if not g["byte_exact"]:
            rc = 1
        if args.out_dir:
            out = Path(args.out_dir)
            out.mkdir(parents=True, exist_ok=True)
            (out / (Path(pack).stem + ".directory.json")).write_text(
                json.dumps(m, indent=2) + "\n")
    return rc


if __name__ == "__main__":
    sys.exit(main())
