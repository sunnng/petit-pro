import sys, struct, collections
sys.path.insert(0, r"D:\dev\projects\petit-pro\work\net")
from flowstat import read_pcap, parse_frame
MAGIC = bytes.fromhex("83f40200")
pkts=[]
for ts, lt, f, orig in read_pcap(r"D:\dev\projects\petit-pro\work\net\game.pcap"):
    r = parse_frame(lt, f)
    if not r or r[0] != 'udp': continue
    _, src, dst, sp, dp, _, _, _, payload = r
    if not (dp == 5341): continue   # client->server only
    pkts.append((ts,payload))
print("c2s datagrams", len(pkts))
offs=collections.Counter()
segs=[]
bad=0
for ts,d in pkts:
    if not d.startswith(MAGIC):
        print("non-magic datagram len", len(d), d[:24].hex()); continue
    offs[len(d)%32]+=1
    p=0
    while p < len(d):
        if d[p:p+4]!=MAGIC:
            print("desync at", p, "of", len(d), d[p:p+16].hex()); bad+=1; break
        A=d[p:p+4]; conv=d[p+4:p+8]; cmd=d[p+8]; D=struct.unpack('<H',d[p+9:p+11])[0]; E=d[p+11]; F=struct.unpack('<I',d[p+12:p+16])[0]
        G,H,I,J=struct.unpack('<IIII', d[p+16:p+32])
        if p+32+I>len(d):
            print("bad len at",p,"I",I,"remain",len(d)-p); bad+=1; break
        segs.append((ts,cmd,D,E,F,G,H,I,J,d[p+32:p+32+I]))
        p+=32+I
print("segs",len(segs),"bad",bad,"len%32 dist",dict(offs))
for i,s in enumerate(segs[:40]):
    ts,cmd,D,E,F,G,H,I,J,pl=s
    print(f"{i:3d} cmd={cmd:02x} D={D:04x} E={E} F={F:08x} G={G} H={H} I={I:4d} J={J:08x} plhead={pl[:24].hex()}")
print("cmd counts", collections.Counter(s[1] for s in segs))
print("E-F-G-H patterns", collections.Counter((s[1],s[3]) for s in segs).most_common(12))
# payload first byte distribution
print("payload first bytes", collections.Counter(s[9][0] for s in segs if s[9]).most_common(16))
