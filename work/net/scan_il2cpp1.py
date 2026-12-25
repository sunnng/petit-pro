import re, mmap, collections
p=r"D:\dev\projects\petit-pro\work\net\libs\libil2cpp.so"
f=open(p,'rb'); mm=mmap.mmap(f.fileno(),0,access=mmap.ACCESS_READ)
def find_all(pat, limit=60):
    out=[]; start=0
    rx=re.compile(pat)
    while len(out)<limit:
        m=rx.search(mm,start)
        if not m: break
        s=m.start(); e=mm.find(b'\x00', s, s+200)
        out.append((s, mm[max(s-40,0):min(e,s+120)].replace(b'\x00',b'|').decode('latin1')))
        start=m.end()
    return out
for pat in [rb'kcp_client_send_packet', rb'kcp_client_try_deque_event', rb'kcp_client_connect', rb'KcpNet', rb'KcpClient']:
    hits=find_all(pat, 10)
    print('###',pat,len(hits))
    for a,s in hits[:6]: print('  ',hex(a),repr(s[:160]))
