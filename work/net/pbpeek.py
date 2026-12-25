import sys, struct, collections
sys.path.insert(0, r"D:\dev\projects\petit-pro\work\net")
from flowstat import read_pcap, parse_frame
MAGIC = bytes.fromhex("83f40200")
def segs_of(payload):
    p=0; out=[]
    if not payload.startswith(MAGIC): return out
    while p < len(payload):
        if payload[p:p+4]!=MAGIC: break
        cmd=payload[p+8]; E=payload[p+11]
        F,=struct.unpack('<I',payload[p+12:p+16]); G,H,I,J=struct.unpack('<IIII',payload[p+16:p+32])
        out.append((cmd,F,G,H,I,payload[p+32:p+32+I])); p+=32+I
    return out

def pb_parse(b):
    i=0; out=[]
    try:
        while i<len(b):
            tag=0; sh=0
            while True:
                c=b[i]; i+=1; tag|=(c&0x7f)<<sh; sh+=7
                if c<0x80: break
            f=tag>>3; w=tag&7
            if f==0: return None
            if w==0:
                v=0; sh=0
                while True:
                    c=b[i]; i+=1; v|=(c&0x7f)<<sh; sh+=7
                    if c<0x80: break
                out.append((f,'v',v))
            elif w==1:
                out.append((f,'64',b[i:i+8].hex())); i+=8
            elif w==2:
                l=0; sh=0
                while True:
                    c=b[i]; i+=1; l|=(c&0x7f)<<sh; sh+=7
                    if c<0x80: break
                out.append((f,'len',l,b[i:i+min(l,24)].hex())); i+=l
            elif w==5:
                out.append((f,'32',b[i:i+4].hex())); i+=4
            else:
                return ('badwire',f,w)
            if i>len(b): return ('overrun',out)
    except IndexError:
        return ('trunc',out)
    return out

dirs={}
for ts, lt, f, orig in read_pcap(r"D:\dev\projects\petit-pro\work\net\game.pcap"):
    r=parse_frame(lt,f)
    if not r or r[0]!='udp': continue
    _,src,dst,sp,dp,_,_,_,payload=r
    if dp!=5341 and sp!=5341: continue
    d='c2s' if dp==5341 else 's2c'
    dirs.setdefault(d,[]).append((ts,payload))
for d,pk in dirs.items():
    ss=[]
    for ts,p in pk:
        ss += [(ts,)+s for s in segs_of(p)]
    data=[s for s in ss if s[1]==0x51]
    print('=====',d,'segments',len(ss),'data segs',len(data),'data bytes',sum(s[5] for s in data))
    # sort by F? G is sn. print first 12 data segs
    for s in data[:14]:
        ts,cmd,F,G,H,I,pl=s
        print(f'  F={F:08x} sn={G} una={H} len={I} head={pl[:32].hex()}')
    # try pb parse on first data payload
    for s in data[:6]:
        print('   PB sn',s[3],'len',s[5],'->',str(pb_parse(s[6]))[:300])
