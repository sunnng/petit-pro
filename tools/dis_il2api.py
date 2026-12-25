#!/usr/bin/env python3
"""Disassemble il2cpp_get_api_table's first instructions (needs capstone, ARM64).

Usage:
  dis_il2api.py --lib <path to libil2cpp.so>
"""
import argparse
import struct


def main():
    ap = argparse.ArgumentParser(description="Disassemble il2cpp_get_api_table in libil2cpp.so (ARM64)")
    ap.add_argument("--lib", required=True, help="path to an extracted libil2cpp.so")
    args = ap.parse_args()
    try:
        import capstone
    except ImportError:
        raise SystemExit("missing dependency: python -m pip install capstone")

    with open(args.lib, "rb") as f:
        d = f.read()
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
    va = size = None
    for i in range(n):
        st_name, st_info, st_other, st_shndx, st_value, st_size = struct.unpack_from("<IBBHQQ", sym, i * 24)
        if st_name:
            name = strtab[st_name:strtab.find(b"\0", st_name)].decode("utf-8", "replace")
            if name == "il2cpp_get_api_table":
                va, size = st_value, st_size
                break
    if va is None:
        raise SystemExit("il2cpp_get_api_table not found in .dynsym")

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

    def v2o(x):
        for v, off, sz, fl in segs:
            if v <= x < v + sz:
                return off + (x - v)
        return None

    o = v2o(va)
    if o is None:
        raise SystemExit("cannot map vaddr 0x%x to file offset" % va)
    code = d[o:o + size]
    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    ins = list(md.disasm(code, va))
    print("total insns", len(ins))
    for i in ins[:40]:
        print("%x: %-8s %s" % (i.address, i.mnemonic, i.op_str))
    print("...last 15...")
    for i in ins[-15:]:
        print("%x: %-8s %s" % (i.address, i.mnemonic, i.op_str))


if __name__ == "__main__":
    main()
