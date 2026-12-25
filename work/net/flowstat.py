#!/usr/bin/env python3
"""Minimal pcap -> IP/TCP/UDP flow statistics (no external deps)."""
import struct, sys, socket, collections

def read_pcap(path):
    data = open(path, 'rb').read()
    magic = data[:4]
    if magic == b'\xd4\xc3\xb2\xa1': endian, nano = '<', False
    elif magic == b'\xa1\xb2\xc3\xd4': endian, nano = '>', False
    elif magic == b'\x4d\x3c\xb2\xa1': endian, nano = '<', True
    elif magic == b'\xa1\xb2\x3c\x4d': endian, nano = '>', True
    elif magic == b'\x0a\x0d\x0d\x0a':
        raise SystemExit('pcapng not supported here')
    else:
        raise SystemExit('bad magic %r' % magic)
    linktype = struct.unpack(endian + 'I', data[20:24])[0]
    off = 24
    n = len(data)
    while off + 16 <= n:
        ts, tus, incl, orig = struct.unpack(endian + 'IIII', data[off:off + 16])
        off += 16
        frame = data[off:off + incl]
        off += incl
        yield ts + tus / (1e9 if nano else 1e6), linktype, frame, orig

def ipstr(b):
    return socket.inet_ntop(socket.AF_INET if len(b) == 4 else socket.AF_INET6, b)

def parse_frame(linktype, f):
    if linktype == 1:  # ethernet
        if len(f) < 14: return None
        et = struct.unpack('!H', f[12:14])[0]; p = 14
        while et in (0x8100, 0x88a8):
            et = struct.unpack('!H', f[p + 2:p + 4])[0]; p += 4
    elif linktype == 113:  # linux cooked v1
        if len(f) < 16: return None
        et = struct.unpack('!H', f[14:16])[0]; p = 16
    elif linktype == 276:  # linux cooked v2
        if len(f) < 20: return None
        et = struct.unpack('!H', f[0:2])[0]; p = 20
    elif linktype == 101:  # raw ip
        et = None; p = 0
    else:
        return None
    ip = f[p:]
    if not ip: return None
    ver = ip[0] >> 4
    if ver == 4:
        if len(ip) < 20: return None
        ihl = (ip[0] & 0xf) * 4
        total = struct.unpack('!H', ip[2:4])[0]
        proto = ip[9]
        src, dst = ip[12:16], ip[16:20]
        frag = struct.unpack('!H', ip[6:8])[0]
        if frag & 0x1fff: return ('frag', ipstr(src), ipstr(dst), proto, b'', '')
        l4 = ip[ihl:total] if total else ip[ihl:]
    elif ver == 6:
        if len(ip) < 40: return None
        plen = struct.unpack('!H', ip[4:6])[0]
        proto = ip[6]
        src, dst = ip[8:24], ip[24:40]
        l4 = ip[40:40 + plen] if plen else ip[40:]
        hop = 0
        while proto in (0, 43, 60, 44) and hop < 4 and l4:
            proto = l4[0]; l4 = l4[(l4[1] + 1) * 8:] if proto != 44 else l4[8:]
            hop += 1
    else:
        return None
    if proto == 6 and len(l4) >= 20:
        sport, dport, seq, ack = struct.unpack('!HHII', l4[:12])
        doff = (l4[12] >> 4) * 4
        flags = l4[13]
        return ('tcp', ipstr(src), ipstr(dst), sport, dport, flags, seq, ack, l4[doff:])
    if proto == 17 and len(l4) >= 8:
        sport, dport, ulen = struct.unpack('!HHH', l4[:6])
        return ('udp', ipstr(src), ipstr(dst), sport, dport, '', 0, 0, l4[8:ulen if ulen else len(l4)])
    return ('ip', ipstr(src), ipstr(dst), proto, b'')

def main(path, sample=0):
    flows = collections.OrderedDict()
    t0 = None
    total = 0
    for ts, lt, f, orig in read_pcap(path):
        total += 1
        if t0 is None: t0 = ts
        r = parse_frame(lt, f)
        if not r: continue
        kind = r[0]
        if kind in ('frag', 'ip'):
            key = (kind, r[1], r[2], r[3]); flows.setdefault(key, [0, 0, 0, 0.0, ts, ts, b''])
            continue
        _, src, dst, sp, dp, flags, seq, ack, payload = r
        a = (src, sp); b = (dst, dp)
        if a <= b: key = (kind, a, b); direction = 0
        else: key = (kind, b, a); direction = 1
        fl = flows.get(key)
        if fl is None:
            fl = flows[key] = [0, 0, 0, 0.0, ts, ts, b'']  # pkts, bytes, payload_bytes, maxlen, first, last, sample
        fl[direction] += 1
        pl = len(payload)
        fl[1] += pl if pl else 0
        fl[2] += pl
        if pl > len(fl[6]) and len(fl[6]) < 64:
            pass
        fl[4] = min(fl[4], ts); fl[5] = max(fl[5], ts)
        if pl and not fl[6]:
            fl[6] = payload[:24]
    print(f'total frames={total} flows={len(flows)} duration={max(v[5] for v in flows.values())-t0:.1f}s t0={t0:.3f}')
    rows = []
    for k, v in flows.items():
        rows.append((v[2], k, v))
    rows.sort(key=lambda x: -x[0])
    for plbytes, k, v in rows:
        if k[0] == 'udp':
            ka, kb = k[1], k[2]
            print(f'UDP {ka[0]}:{ka[1]} <-> {kb[0]}:{kb[1]}  pk={v[0]}/{v[1]} payload={v[2]} t={v[4]-t0:.2f}..{v[5]-t0:.2f} sample={v[6][:16].hex()}')
        elif k[0] == 'tcp':
            ka, kb = k[1], k[2]
            print(f'TCP {ka[0]}:{ka[1]} <-> {kb[0]}:{kb[1]}  pk={v[0]}/{v[1]} payload={v[2]} t={v[4]-t0:.2f}..{v[5]-t0:.2f} sample={v[6][:16].hex()}')
        else:
            print(k, v[0], v[1])

if __name__ == '__main__':
    main(sys.argv[1])
