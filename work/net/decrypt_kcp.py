import sys, struct, importlib.util
sys.path.insert(0, r"D:\dev\projects\petit-pro\work\net")
from flowstat import read_pcap, parse_frame
import re, importlib.util
spec=importlib.util.spec_from_file_location("pb", r"D:\dev\projects\petit-pro\work\net\pbpeek.py")
# inline pb parse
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
            elif w==1: out.append((f,'64',b[i:i+8].hex())); i+=8
            elif w==2:
                l=0; sh=0
                while True:
                    c=b[i]; i+=1; l|=(c&0x7f)<<sh; sh+=7
                    if c<0x80: break
                out.append((f,'len',l,b[i:i+min(l,16)].hex())); i+=l
            elif w==5: out.append((f,'32',b[i:i+4].hex())); i+=4
            else: return ('badwire',f,w)
            if i>len(b): return ('overrun',out)
    except IndexError: return ('trunc',out)
    return out
key=open(r"D:\dev\projects\petit-pro\work\net\xor_key_2937.bin","rb").read()
def dec(c): return bytes(b ^ key[i%len(key)] for i,b in enumerate(c))
MAGIC=bytes.fromhex("a3f70200")
seen=set(); rows=[]
for ts,lt,f,orig in read_pcap(r"D:\dev\projects\petit-pro\work\net\game2.pcap"):
    r=parse_frame(lt,f)
    if not r or r[0]!='udp': continue
    _,src,dst,sp,dp,_,_,_,payload=r
    if dp!=5341 and sp!=5341: continue
    if not payload.startswith(MAGIC):
        print("handshake/other",len(payload),payload[:20].hex()); continue
    d='c2s' if dp==5341 else 's2c'; p=0
    while p<len(payload):
        if payload[p:p+4]!=MAGIC: break
        cmd=payload[p+8]; sn,una=struct.unpack('<II',payload[p+16:p+24]); ln=struct.unpack('<I',payload[p+24:p+28])[0]
        pl=payload[p+32:p+32+ln]; p+=32+ln
        if cmd==0x51 and pl:
            k=(d,sn)
            if k in seen: continue
            seen.add(k)
            pt=dec(pl)
            rows.append((d,sn,len(pt),pt))
print("unique data segments:",len(rows))
for d,sn,ln,pt in rows[:14]:
    print(f"{d} sn={sn} len={ln} plain={pt[:56].hex()}")
print("--- pb parse attempts")
ok=0
for d,sn,ln,pt in rows:
    pb=pb_parse(pt)
    if isinstance(pb,list) and pb: ok+=1
    if d=='c2s' and sn<8: print(d,sn,'->',str(pb)[:300])
print("parseable:",ok,"/",len(rows))

