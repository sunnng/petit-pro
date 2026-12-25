#!/usr/bin/env python3
"""Add android.permission.SYSTEM_ALERT_WINDOW to a binary AndroidManifest.xml.

Usage:
  axml_add_perm.py --src <apk> --out <patched binary AndroidManifest.xml>
"""
import argparse
import struct
import sys
import zipfile

NEW = "android.permission.SYSTEM_ALERT_WINDOW"


def sp_parse(d, pos):
    t, hs, sz = struct.unpack_from("<HHI", d, pos)
    cnt, styles, flags, sstart = struct.unpack_from("<IIII", d, pos + 8)
    offs = [struct.unpack_from("<I", d, pos + hs + 4 * i)[0] for i in range(cnt)]
    base = pos + sstart
    out = []
    for o in offs:
        q = base + o
        if flags & 0x100:
            l = d[q]
            if l & 0x80:
                l = ((l & 0x7f) << 8) | d[q + 1]; q += 2
            else:
                q += 1
            out.append(d[q:q + l].decode("utf-8", "replace"))
        else:
            l = struct.unpack_from("<H", d, q)[0]; q += 2
            if l & 0x8000:
                l = ((l & 0x7fff) << 16) | struct.unpack_from("<H", d, q)[0]; q += 2
            out.append(d[q:q + l * 2].decode("utf-16le", "replace"))
    return out, flags, styles, sz, hs


def enc_len(n):
    if n > 0x7FFF:
        return struct.pack("<HH", (n >> 16) | 0x8000, n & 0xFFFF)
    return struct.pack("<H", n)


def main():
    ap = argparse.ArgumentParser(description="Add SYSTEM_ALERT_WINDOW to the binary manifest of an APK")
    ap.add_argument("--src", required=True, help="source APK")
    ap.add_argument("--out", required=True, help="output path for the patched binary AndroidManifest.xml")
    args = ap.parse_args()

    try:
        z = zipfile.ZipFile(args.src)
    except (OSError, zipfile.BadZipFile) as e:
        sys.stderr.write("axml: error: cannot open %s: %s\n" % (args.src, e))
        return 2
    d = z.read("AndroidManifest.xml")

    strings, flags, styles, pool_sz, hs = sp_parse(d, 8)
    assert flags == 0 and styles == 0, (flags, styles)
    assert NEW not in strings, "SYSTEM_ALERT_WINDOW already present in manifest"
    new_idx = len(strings)
    strings_all = strings + [NEW]

    offsets = []
    data = b""
    for s in strings_all:
        offsets.append(len(data))
        u = s.encode("utf-16-le")
        data += enc_len(len(u) // 2) + u + b"\x00\x00"
    strings_start = 28 + 4 * len(strings_all)
    pad = (4 - (strings_start + len(data)) % 4) % 4
    data += b"\x00" * pad
    pool_size = strings_start + len(data)
    pool = struct.pack("<HHIIIIII", 0x0001, 28, pool_size, len(strings_all), 0, 0, strings_start, 0)
    pool += struct.pack("<%dI" % len(offsets), *offsets)
    pool += data

    # --- locate first uses-permission element and copy its start+end chunks ---
    pos = 8
    elem = None
    while pos + 8 <= len(d):
        t, h, s = struct.unpack_from("<HHI", d, pos)
        if t == 0x0102:
            name = strings[struct.unpack_from("<I", d, pos + 20)[0]]
            if name == "uses-permission":
                elem = pos
                break
        pos += s
    assert elem is not None, "no uses-permission element found"
    esize = struct.unpack_from("<I", d, elem + 4)[0]
    # find following end element chunk
    epos = elem + esize
    t2, h2, s2 = struct.unpack_from("<HHI", d, epos)
    assert t2 == 0x0103, hex(t2)
    pair = bytearray(d[elem:epos + s2])
    # patch attribute rawValue + typedValue.data to new string index
    attr_start = struct.unpack_from("<H", d, elem + 24)[0]
    attr_count = struct.unpack_from("<H", d, elem + 28)[0]
    for i in range(attr_count):
        ao = 16 + attr_start + i * 20   # relative to elem start
        vt = pair[ao + 15]              # relative in pair
        if vt == 3:
            struct.pack_into("<I", pair, ao + 8, new_idx)
            struct.pack_into("<I", pair, ao + 16, new_idx)

    # --- also check resource map chunk after pool ---
    rm_pos = 8 + pool_sz
    rm_type, rm_hs, rm_sz = struct.unpack_from("<HHI", d, rm_pos) if d[rm_pos:rm_pos + 2] else (0, 0, 0)
    print("pool_size", pool_sz, "new_pool_size", pool_size, "strings", len(strings), "->", len(strings_all))
    print("resmap type", hex(rm_type), "size", rm_sz, "entries", (rm_sz - rm_hs) // 4)

    after_pool = d[8 + pool_sz:]
    insert_at = (epos + s2) - (8 + pool_sz)
    new_manifest = bytearray(d[:4] + struct.pack("<I", 0) + pool + after_pool[:insert_at] + pair + after_pool[insert_at:])
    total = len(new_manifest)
    struct.pack_into("<I", new_manifest, 4, total)
    with open(args.out, "wb") as f:
        f.write(new_manifest)
    print("wrote", args.out, len(new_manifest))
    return 0


if __name__ == "__main__":
    sys.exit(main())
