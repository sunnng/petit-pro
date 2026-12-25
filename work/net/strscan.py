import re,sys
for lib in ["libkcpnet.so","libHoYoNetworkSDK.so","libMHYComboCrypto.so"]:
    data=open(r"D:\dev\projects\petit-pro\work\net\libs\\"+lib,"rb").read()
    strs=re.findall(rb"[\x20-\x7e]{5,}", data)
    print("=====",lib,"strings",len(strs))
    kw=re.compile(rb"(?i)(aes|rsa|ecdh|dh|key|handshake|crypt|encrypt|decrypt|cipher|kcp|conv|token|hello|magic|salt|md5|sha|hmac|nonce|seed|session|random|send|recv|packet|proxy|socks|http|tls|ssl|mhy|hoyo)")
    seen=set()
    for s in strs:
        if kw.search(s) and len(s)<160 and s not in seen:
            seen.add(s)
            print(" ",s.decode('latin1')[:150])
