#!/usr/bin/env python3
"""Dump uses-permission elements of an APK's binary AndroidManifest.xml (read-only).

Usage:
  dump_manifest_perm.py --apk <apk>
"""
import argparse
import struct
import zipfile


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
            b = d[q:q + l]
            out.append(b.decode("utf-8", "replace"))
        else:
            l = struct.unpack_from("<H", d, q)[0]; q += 2
            if l & 0x8000:
                l = ((l & 0x7fff) << 16) | struct.unpack_from("<H", d, q)[0]; q += 2
            out.append(d[q:q + l * 2].decode("utf-16le", "replace"))
    return out, flags, styles, hs, sz


def main():
    ap = argparse.ArgumentParser(description="Dump uses-permission entries from an APK binary manifest")
    ap.add_argument("--apk", required=True)
    args = ap.parse_args()
    with zipfile.ZipFile(args.apk) as z:
        d = z.read("AndroidManifest.xml")
    strings, flags, styles, hs, sz = sp_parse(d, 8)
    print("flags", hex(flags), "styles", styles, "count", len(strings))
    print("SYSTEM_ALERT_WINDOW present:", any("SYSTEM_ALERT_WINDOW" in s for s in strings))
    print("has uses-permission:", sum(1 for s in strings if s == "uses-permission"))
    pos = 8
    while pos + 8 <= len(d):
        t, h, s = struct.unpack_from("<HHI", d, pos)
        if t == 0x0102:
            name = strings[struct.unpack_from("<I", d, pos + 20)[0]]
            if name == "uses-permission":
                print("uses-permission elem at", pos, "size", s)
                ac = struct.unpack_from("<H", d, pos + 28)[0]
                ast = struct.unpack_from("<H", d, pos + 24)[0]
                for i in range(ac):
                    o = pos + 16 + ast + i * 20
                    print("   attr ns=%d name=%s raw=%d vt=%d data=%d" % (
                        struct.unpack_from("<I", d, o)[0],
                        strings[struct.unpack_from("<I", d, o + 4)[0]],
                        struct.unpack_from("<I", d, o + 8)[0],
                        d[o + 15], struct.unpack_from("<I", d, o + 16)[0]))
        pos += s


if __name__ == "__main__":
    main()
