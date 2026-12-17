#!/usr/bin/env python3
"""Original, read-only PCPACK DDS baseline scanner (Lane 7, Phase 0).

Derived only from the standard public DDS header layout and the packs
supplied by the player on the command line.  No third-party parser code or
format constants for the PCPACK container are used here: this file knows
nothing about the container at all.  It scans for DDS magic, strictly
validates each candidate header, computes the exact payload extent from
dimensions/format/mip count, and emits a names/offsets-only manifest.
It never writes to, repacks, or extracts art from a pack.
"""
import argparse
import hashlib
import json
import struct
import sys
from pathlib import Path

DDS_MAGIC = b"DDS "
DDS_HEADER_TOTAL = 128          # 4 magic + 124 DDS_HEADER
DDSD_LINEARSIZE = 0x00080000
DDPF_FOURCC = 0x4
DDPF_RGB = 0x40
# DXT1 uses 8-byte 4x4 blocks; DXT3/DXT5 use 16-byte blocks (DDS standard).
BLOCK_BYTES = {"DXT1": 8, "DXT3": 16, "DXT5": 16}
# The one uncompressed layout observed in the held packs: 32 bpp BGRA masks.
BGRA_MASKS = (0x00FF0000, 0x0000FF00, 0x000000FF, 0xFF000000)
MAX_DIM = 8192


def level_bytes(fmt, width, height):
    if fmt in BLOCK_BYTES:
        return max(1, (width + 3) // 4) * max(1, (height + 3) // 4) * BLOCK_BYTES[fmt]
    return width * height * 4   # BGRA32, the only uncompressed case accepted


def validate_dds(data, offset):
    """Return an entry dict if a strictly valid DDS starts at offset, else
    a string saying why the candidate was rejected."""
    if offset + DDS_HEADER_TOTAL > len(data):
        return "truncated header"
    if data[offset:offset + 4] != DDS_MAGIC:
        return "bad magic"
    (hdr_size, flags, height, width, pitch_or_linear,
     depth, mip_count) = struct.unpack_from("<7I", data, offset + 4)
    if hdr_size != 124:
        return f"header size {hdr_size} != 124"
    if not (1 <= width <= MAX_DIM and 1 <= height <= MAX_DIM):
        return f"implausible dimensions {width}x{height}"
    if depth not in (0, 1):
        return f"unexpected depth {depth}"
    max_levels = max(width, height).bit_length()  # full chain down to 1x1
    if mip_count > max_levels:
        return f"mip count {mip_count} exceeds full chain {max_levels}"
    pf_size, pf_flags = struct.unpack_from("<2I", data, offset + 76)
    if pf_size != 32:
        return f"pixel-format size {pf_size} != 32"
    fourcc_raw = data[offset + 84:offset + 88]
    bit_count, = struct.unpack_from("<I", data, offset + 88)
    masks = struct.unpack_from("<4I", data, offset + 92)
    if pf_flags & DDPF_FOURCC:
        try:
            fmt = fourcc_raw.decode("ascii")
        except UnicodeDecodeError:
            return "non-ASCII FourCC"
        if fmt not in BLOCK_BYTES:
            return f"unsupported FourCC {fmt!r}"
    elif fourcc_raw == b"\x00\x00\x00\x00" and (pf_flags & DDPF_RGB):
        # Observed one-pixel ramps: null FourCC, 32 bpp, standard BGRA masks.
        # Accepted only in exactly this shape, never silently omitted.
        if bit_count != 32:
            return f"uncompressed bit count {bit_count} != 32"
        if tuple(masks) != BGRA_MASKS:
            return "uncompressed masks are not the observed BGRA layout"
        fmt = "BGRA32"
    else:
        return f"unrecognised pixel format flags={pf_flags:#x} fourcc={fourcc_raw!r}"

    levels = mip_count if mip_count else 1
    payload = 0
    w, h = width, height
    for _ in range(levels):
        payload += level_bytes(fmt, w, h)
        w = max(1, w // 2)
        h = max(1, h // 2)
    if flags & DDSD_LINEARSIZE:
        # In every held pack this field equals the level-0 byte count;
        # requiring that makes a false magic inside other data very unlikely.
        if pitch_or_linear != level_bytes(fmt, width, height):
            return (f"linear size field {pitch_or_linear} != computed level 0 "
                    f"{level_bytes(fmt, width, height)}")
    size = DDS_HEADER_TOTAL + payload
    if offset + size > len(data):
        return "payload overruns end of file"
    return {
        "offset": offset,
        "size": size,
        "end": offset + size,
        "width": width,
        "height": height,
        "format": fmt,
        "mip_count_field": mip_count,
        "levels": levels,
        "linear_size_field": pitch_or_linear,
        "flags": flags,
    }


def scan(data):
    """All strictly-valid DDS entries in file order, plus rejected magics."""
    entries, rejected = [], []
    start = 0
    while True:
        offset = data.find(DDS_MAGIC, start)
        if offset < 0:
            break
        result = validate_dds(data, offset)
        if isinstance(result, dict):
            entries.append(result)
            start = offset + result["size"]   # never rescan inside a payload
        else:
            rejected.append({"offset": offset, "reason": result})
            start = offset + 4
    overlaps = []
    for a, b in zip(entries, entries[1:]):
        if b["offset"] < a["end"]:
            overlaps.append([a["offset"], b["offset"]])
    for i, e in enumerate(entries):
        e["index"] = i
    return entries, rejected, overlaps


def manifest(path):
    data = Path(path).read_bytes()
    entries, rejected, overlaps = scan(data)
    gaps = [b["offset"] - a["end"] for a, b in zip(entries, entries[1:])]
    return {
        "pack": Path(path).name,
        "file_size": len(data),
        "sha256": hashlib.sha256(data).hexdigest(),
        "dds_count": len(entries),
        "rejected_magic_count": len(rejected),
        "rejected": rejected,
        "overlaps": overlaps,
        "payload_region": (
            {"first_offset": entries[0]["offset"],
             "last_end": entries[-1]["end"],
             "inter_payload_gaps": gaps,
             "trailing_bytes_after_last": len(data) - entries[-1]["end"]}
            if entries else None),
        "entries": entries,
    }


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("packs", nargs="+", help="player-supplied .PCPACK files (read-only)")
    ap.add_argument("--out-dir", help="write one <pack>.scan.json per pack here")
    args = ap.parse_args()
    rc = 0
    for pack in args.packs:
        m = manifest(pack)
        print(f"{m['pack']}: {m['file_size']} bytes, {m['dds_count']} valid DDS, "
              f"{m['rejected_magic_count']} rejected magics, "
              f"{len(m['overlaps'])} overlaps")
        if m["payload_region"]:
            r = m["payload_region"]
            print(f"  payloads {r['first_offset']}..{r['last_end']}, "
                  f"gaps {sorted(set(r['inter_payload_gaps']))}, "
                  f"trailing {r['trailing_bytes_after_last']}")
        if m["overlaps"]:
            rc = 1
        if args.out_dir:
            out = Path(args.out_dir)
            out.mkdir(parents=True, exist_ok=True)
            (out / (Path(pack).stem + ".scan.json")).write_text(
                json.dumps(m, indent=2) + "\n")
    return rc


if __name__ == "__main__":
    sys.exit(main())
