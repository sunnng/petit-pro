import re
kw=re.compile(rb"(?i)(aes|rsa|ecdh|crypto|encrypt|decrypt|cipher|token|handshake|secret|public.?key|private.?key|magic|xxhash|crc32|compress|zstd|snappy|lz4|kcp|mhy|hoyo|http|tls|ssl|protobuf|dispatch|encrypt|decrypt)")
for lib in ["libHoYoNetworkSDK.so","libMHYComboCrypto.so","libkcpnet.so"]:
    data=open(r"D:\dev\projects\petit-pro\work\net\libs\\"+lib,"rb").read()
    strs=re.findall(rb"[\x20-\x7e]{4,}", data)
    out=[s.decode('latin1') for s in strs if kw.search(s) and len(s)<120 and not s.startswith(b'_Z')]
    seen=[]
    for s in out:
        if s not in seen: seen.append(s)
    print("=====",lib,len(seen))
    if lib!="libkcpnet.so":
        for s in seen[:150]: print("  ",s)
