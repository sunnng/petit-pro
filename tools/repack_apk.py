#!/usr/bin/env python3
"""Repack the official Petit Planet APK with the wrapper + helper dex + assets.

Reads the original APK, swaps in:
  * lib/arm64-v8a/libmain.so   -> our wrapper
  * lib/arm64-v8a/libmain_orig.so -> original libmain.so (renamed)
  * classes<N>.dex              -> helper dex (naiwa.Overlay), first free slot
  * AndroidManifest.xml         -> optional already-patched manifest
  * assets/<name>               -> every file under --assets-dir

The output is unsigned and unaligned; scripts/package.ps1 does zipalign + apksigner.
"""
import argparse
import os
import sys
import zipfile

ELF_MACHINE_AARCH64 = 0xB7
DEX_MAGIC = b"dex\n"
WRAPPER_LIB = "lib/arm64-v8a/libmain.so"
ORIG_LIB = "lib/arm64-v8a/libmain_orig.so"


def die(msg):
    sys.stderr.write("repack: error: %s\n" % msg)
    sys.exit(2)


def pick_dex_slot(existing, requested):
    """Return a classesN.dex name (N >= 2) that does not collide with the base APK."""
    if requested and requested != "auto":
        if requested == "classes.dex" or not requested.startswith("classes") or not requested.endswith(".dex"):
            die("--dex-slot must look like classes5.dex (never the primary classes.dex)")
        if requested in existing:
            die("%s already exists in the base APK; pick another --dex-slot" % requested)
        return requested
    n = 2
    while "classes%d.dex" % n in existing:
        n += 1
    return "classes%d.dex" % n


def main():
    ap = argparse.ArgumentParser(description="Repack Petit Planet APK with wrapper native lib + helper dex")
    ap.add_argument("--apk", required=True, help="original signed APK (base package)")
    ap.add_argument("--wrapper", required=True, help="our libmain.so (arm64 ELF shared object)")
    ap.add_argument("--dex", required=True, help="helper classes.dex produced by d8")
    ap.add_argument("--manifest", default=None, help="patched binary AndroidManifest.xml (optional)")
    ap.add_argument("--assets-dir", default=None, help="directory whose files are added under assets/ (optional)")
    ap.add_argument("--out", required=True, help="output APK path (unsigned, unaligned)")
    ap.add_argument("--dex-slot", default="auto", help='"auto" (first free classesN.dex, N>=2) or an explicit classesN.dex')
    args = ap.parse_args()

    for label, path in (("apk", args.apk), ("wrapper", args.wrapper), ("dex", args.dex)):
        if not os.path.isfile(path):
            die("%s not found: %s" % (label, path))
    if args.manifest and not os.path.isfile(args.manifest):
        die("manifest not found: %s" % args.manifest)
    if args.assets_dir and not os.path.isdir(args.assets_dir):
        die("assets dir not found: %s" % args.assets_dir)

    wrapper_bytes = open(args.wrapper, "rb").read()
    if len(wrapper_bytes) < 20 or wrapper_bytes[:4] != b"\x7fELF":
        die("wrapper is not an ELF file: %s" % args.wrapper)
    if int.from_bytes(wrapper_bytes[18:20], "little") != ELF_MACHINE_AARCH64:
        die("wrapper is not AArch64 (e_machine != 0xB7)")
    dex_bytes = open(args.dex, "rb").read()
    if not dex_bytes.startswith(DEX_MAGIC):
        die("dex does not start with 'dex\\n': %s" % args.dex)
    manifest_bytes = open(args.manifest, "rb").read() if args.manifest else None

    out_path = os.path.abspath(args.out)
    os.makedirs(os.path.dirname(out_path) or ".", exist_ok=True)
    tmp_path = out_path + ".tmp"

    with zipfile.ZipFile(args.apk, "r") as zin:
        names = set(zin.namelist())
        if WRAPPER_LIB not in names:
            die("base APK has no %s" % WRAPPER_LIB)
        if "AndroidManifest.xml" not in names:
            die("base APK has no AndroidManifest.xml")
        if "lib/arm64-v8a/libil2cpp.so" not in names:
            sys.stderr.write("repack: warning: base APK has no lib/arm64-v8a/libil2cpp.so (unexpected package?)\n")
        orig_main = zin.read(WRAPPER_LIB)
        dex_name = pick_dex_slot(names, args.dex_slot)

        assets = []
        if args.assets_dir:
            for root, _dirs, files in os.walk(args.assets_dir):
                for fn in sorted(files):
                    full = os.path.join(root, fn)
                    rel = os.path.relpath(full, args.assets_dir).replace(os.sep, "/")
                    assets.append((rel, full))
            assets.sort()
            for rel, _full in assets:
                if rel in names:
                    die("asset already exists in base APK: assets/%s" % rel)

        skip = {ORIG_LIB, dex_name}
        if assets:
            skip.update("assets/" + rel for rel, _full in assets)

        with zipfile.ZipFile(tmp_path, "w", zipfile.ZIP_DEFLATED, allowZip64=True) as zout:
            for zi in zin.infolist():
                name = zi.filename
                if name == "AndroidManifest.xml" and manifest_bytes is not None:
                    zout.writestr(zi, manifest_bytes)
                elif name == WRAPPER_LIB:
                    zout.writestr(zi, wrapper_bytes)
                elif name in skip:
                    continue
                else:
                    zout.writestr(zi, zin.read(name))

            zi_orig = zipfile.ZipInfo(ORIG_LIB)
            zi_orig.compress_type = zipfile.ZIP_DEFLATED
            zi_orig.external_attr = 0o644 << 16
            zout.writestr(zi_orig, orig_main)

            zi_dex = zipfile.ZipInfo(dex_name)
            zi_dex.compress_type = zipfile.ZIP_DEFLATED
            zi_dex.external_attr = 0o644 << 16
            zout.writestr(zi_dex, dex_bytes)

            for rel, full in assets:
                data = open(full, "rb").read()
                za = zipfile.ZipInfo("assets/" + rel)
                za.compress_type = zipfile.ZIP_DEFLATED
                za.external_attr = 0o644 << 16
                zout.writestr(za, data)
                print("added assets/%s (%d bytes)" % (rel, len(data)))

    os.replace(tmp_path, out_path)
    print("replaced libmain.so (%d bytes)" % len(wrapper_bytes))
    print("added libmain_orig.so (%d bytes)" % len(orig_main))
    print("added %s (%d bytes)" % (dex_name, len(dex_bytes)))
    if manifest_bytes is not None:
        print("replaced AndroidManifest.xml (%d bytes)" % len(manifest_bytes))
    print("wrote %s (%d bytes)" % (out_path, os.path.getsize(out_path)))


if __name__ == "__main__":
    main()
