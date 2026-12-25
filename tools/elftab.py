#!/usr/bin/env python3
"""Locate il2cpp_get_api_table in libil2cpp.so and print its first bytes.

Usage:
  elftab.py --lib <path to libil2cpp.so>
"""
import argparse
import struct


def main():
    ap = argparse.ArgumentParser(description="Inspect il2cpp_get_api_table symbol in libil2cpp.so")
    ap.add_argument("--lib", required=True, help="path to an extracted libil2cpp.so")
    args = ap.parse_args()
    with open(args.lib, "rb") as f:
        d = f.read()

    # ELF header
    e_shoff = struct.unpack_from("<Q", d, 40)[0]
    e_shentsize = struct.unpack_from("<H", d, 58)[0]
    e_shnum = struct.unpack_from("<H", d, 60)[0]
    e_shstrndx = struct.unpack_from("<H", d, 62)[0]

    def sh(i):
        o = e_shoff + i * e_shentsize
        return struct.unpack_from("<IIQQQQIIQQ", d, o)

    shs = [sh(i) for i in range(e_shnum)]
    shstr = d[shs[e_shstrndx][4]:shs[e_shstrndx][4] + shs[e_shstrndx][5]]

    def nm(off):
        e = shstr.find(b"\0", off)
        return shstr[off:e].decode()

    sections = {}
    for i, s in enumerate(shs):
        sections[nm(s[0])] = s

    dynsym = sections[".dynsym"]
    dynstr = sections[".dynstr"]
    strtab = d[dynstr[4]:dynstr[4] + dynstr[5]]
    sym = d[dynsym[4]:dynsym[4] + dynsym[5]]
    n = len(sym) // 24
    target = None
    for i in range(n):
        st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", sym, i * 24)
        if st_name:
            name = strtab[st_name:strtab.find(b"\0", st_name)].decode("utf-8", "replace")
            if "il2cpp_get_api_table" in name or ("il2cpp" in name and "api" in name):
                print("sym", name, "info=0x%x" % st_info, "bind", st_info >> 4, "type", st_info & 0xf,
                      "shndx", st_shndx, "value=0x%x" % st_value, "size", st_size)
                target = (name, st_value, st_size, st_info)

    # map vaddr to file offset via program headers
    e_phoff = struct.unpack_from("<Q", d, 32)[0]
    e_phentsize = struct.unpack_from("<H", d, 54)[0]
    e_phnum = struct.unpack_from("<H", d, 56)[0]
    segs = []
    for i in range(e_phnum):
        o = e_phoff + i * e_phentsize
        p_type, p_flags = struct.unpack_from("<II", d, o)
        p_offset, p_vaddr, p_paddr, p_filesz, p_memsz = struct.unpack_from("<QQQQQ", d, o + 8)
        if p_type == 1:
            segs.append((p_vaddr, p_offset, p_filesz, p_flags))

    def v2o(va):
        for v, off, sz, fl in segs:
            if v <= va < v + sz:
                return off + (va - v)
        return None

    if target:
        _, va, sz, info = target
        o = v2o(va)
        print("file off", hex(o) if o else None, "first bytes", d[o:o + 32].hex() if o else None)
    else:
        print("il2cpp_get_api_table not found in .dynsym")
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
