import re
data=open(r"D:\dev\projects\petit-pro\work\net\libs\libkcpnet.so","rb").read()
strs=re.findall(rb"[\x20-\x7e]{4,}", data)
kw=re.compile(rb"(?i)(aes|rsa|ecdh|diffie|crypt|cipher|secret|private|publickey|hmac|sha1|sha256|md5|key|iv|nonce|salt|token|conv|magic|version|shake|auth|encrypt)")
seen=[]
for s in strs:
    if kw.search(s) and len(s)<100 and b'_Z' not in s and s not in seen:
        seen.append(s)
print(len(seen))
for s in seen[:120]: print("  ",s.decode('latin1'))
