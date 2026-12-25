import sys
sys.path.insert(0, r"D:\dev\projects\petit-pro\work\net")
from flowstat import read_pcap, parse_frame
n=0
for ts, lt, f, orig in read_pcap(r"D:\dev\projects\petit-pro\work\net\game.pcap"):
    r = parse_frame(lt, f)
    if not r or r[0] != 'udp': continue
    _, src, dst, sp, dp, _, _, _, payload = r
    if not (dp == 5341 or sp == 5341): continue
    n += 1
    if n <= 14 or n in (30, 31, 32, 60, 61, 100, 150, 200, 221):
        print(f"[{n}] {src}:{sp}->{dst}:{dp} len={len(payload)} {payload[:48].hex()}")
print("total datagrams", n)
