#!/usr/bin/env python3
"""Ad-hoc probe: disassemble a few virtual addresses inside libil2cpp.so (ARM64, capstone).

Usage:
  dis_slot71.py --lib <libil2cpp.so> [--va 0x10e50b34 --va 0x10e1b1f4 ...] [--count 120]
"""
import argparse
import struct


def main():
    ap = argparse.ArgumentParser(description="Disassemble fixed virtual addresses in libil2cpp.so (ARM64)")
    ap.add_argument("--lib", required=True, help="path to an extracted libil2cpp.so")
    ap.add_argument("--va", action="append", help="virtual address (hex ok); repeatable")
    ap.add_argument("--count", type=int, default=120, help="bytes to disassemble per address (default 120)")
    args = ap.parse_args()
    try:
        import capstone
    except ImportError:
        raise SystemExit("missing dependency: python -m pip install capstone")

    with open(args.lib, "rb") as f:
        d = f.read()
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

    md = capstone.Cs(capstone.CS_ARCH_ARM64, capstone.CS_MODE_ARM)
    vas = [int(x, 0) for x in args.va] if args.va else [0x10e50b34, 0x10e1b1f4, 0x10e50b98]
    for va in vas:
        o = v2o(va)
        print("=== va", hex(va), "off", hex(o) if o else None)
        if o is None:
            continue
        for ins in md.disasm(d[o:o + args.count], va):
            print("  %x: %s %s" % (ins.address, ins.mnemonic, ins.op_str))


if __name__ == "__main__":
    main()
