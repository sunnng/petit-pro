#!/usr/bin/env python3
"""List NDK packages and archive sizes from a saved Android SDK repository XML.

Usage:
  find_ndk.py --xml <repository2-3.xml> [--limit 10]
"""
import argparse
import re


def main():
    ap = argparse.ArgumentParser(description="List Windows NDK packages in an Android SDK repository XML")
    ap.add_argument("--xml", required=True, help="saved repository XML (e.g. repository2-3.xml)")
    ap.add_argument("--limit", type=int, default=10, help="show the last N packages (default 10)")
    args = ap.parse_args()
    with open(args.xml, encoding="utf-8", errors="replace") as f:
        d = f.read()
    res = []
    for m in re.finditer(r'<remotePackage path="(ndk;[^"]+)"(.*?)</remotePackage>', d, re.S):
        p, b = m.group(1), m.group(2)
        for a in re.finditer(r"<archive>(.*?)</archive>", b, re.S):
            if "windows" in a.group(1):
                u = re.search(r"<url>([^<]+)</url>", a.group(1))
                sz = re.search(r"<size>(\d+)</size>", a.group(1))
                res.append((p, u.group(1) if u else "", int(sz.group(1)) // 1048576 if sz else 0))
    for r in res[-args.limit:]:
        print(r)


if __name__ == "__main__":
    main()
