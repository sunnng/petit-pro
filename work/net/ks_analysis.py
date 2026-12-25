import sys, struct, collections
sys.path.insert(0, r"D:\dev\projects\petit-pro\work\net")
from flowstat import read_pcap, parse_frame
import importlib.util
spec=importlib.util.spec_from_file_location("pk", r"D:\dev\projects\petit-pro\work\net\parse_kcp.py")
# reimplement quick parse
MAGIC=bytes.fromhex("83f40200")
def segs(payload):
    p=0; out=[]
    if not payload.startswith(MAGIC): return out
    while p<len(payload):
        if payload[p:p+4]!=MAGIC: break
        cmd=payload[p+8]; F,=struct.unpack('<I',payload[p+12:p+16]); G,H,I,J=struct.unpack('<IIII',payload[p+16:p+32])
        out.append((cmd,G,payload[p+32:p+32+I])); p+=32+I
    return out
c2s=[]; s2c=[]
for ts,lt,f,orig in read_pcap(r"D:\dev\projects\petit-pro\work\net\game.pcap"):
    r=parse_frame(lt,f)
    if not r or r[0]!='udp': continue
    _,src,dst,sp,dp,_,_,_,payload=r
    if dp==5341:
        for cmd,sn,pl in segs(payload):
            if cmd==0x51: c2s.append((sn,pl))
    elif sp==5341:
        for cmd,sn,pl in segs(payload):
            if cmd==0x51: s2c.append((sn,pl))
# dedupe by sn
def uniq(lst):
    d={}
    for sn,pl in lst: d.setdefault(sn,pl)
    return [d[k] for k in sorted(d)]
C=uniq(c2s); S=uniq(s2c)
print("c2s msgs",len(C),"s2c msgs",len(S), "bytes", sum(map(len,C)), sum(map(len,S)))
allp=C+S
# autocorrelation equality at lag L
for L in [1,2,4,8,16,32,64,128,256,512,1024]:
    eq=0; tot=0
    for p in allp:
        for i in range(len(p)-L):
            tot+=1
            if p[i]==p[i+L]: eq+=1
    print(f"lag {L:4d}: eq rate {eq/tot:.4f}")
# distribution of ciphertext bytes overall
cnt=collections.Counter(b for p in C for b in p)
print("c2s top bytes",cnt.most_common(10))
for pos in range(0,24):
    cc=collections.Counter(p[pos] for p in C if len(p)>pos)
    print(pos, cc.most_common(4))
