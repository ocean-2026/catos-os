from cryptography import x509
from cryptography.hazmat.primitives.serialization import Encoding
import hashlib

def der_len(b, i):
    l=b[i]; i+=1
    if l&0x80:
        n=l&0x7f; l=int.from_bytes(b[i:i+n],'big'); i+=n
    return l,i
def walk(b, i):
    tag=b[i]; i+=1; l,i=der_len(b,i); return tag,l,i,i+l

root=x509.load_der_x509_certificate(open("artifacts/review/v298-tls/chain/root.der","rb").read())
leaf=x509.load_der_x509_certificate(open("artifacts/review/v298-tls/chain/leaf-ok.der","rb").read())
rp=root.public_key().public_numbers()
pub=rp.x.to_bytes(48,'big')+rp.y.to_bytes(48,'big')
lb=leaf.public_bytes(Encoding.DER)
walk(lb,0)
top=walk(lb,0); a=walk(lb,top[2]); b=walk(lb,a[3]); c=walk(lb,b[3])
tbs=lb[a[2]:a[3]]; sig=lb[c[2]+1:c[3]]
rt,rl,ri,rend=walk(sig,0)
rs,rsl,rsi,rsend=walk(sig,ri)
ss,ssl,ssi,ssend=walk(sig,rsend)
def norm(x):
    while len(x)>1 and x[0]==0: x=x[1:]
    return x.rjust(48,b"\x00")
r=norm(sig[rsi:rsend]); s=norm(sig[ssi:ssend])
digest=hashlib.sha384(tbs).digest()
print("tbs",len(tbs),"sig",len(sig),"digest",len(digest))
for n,v in [("root_pub",pub),("leaf_tbs_digest",digest),("leaf_r",r),("leaf_s",s)]:
    open(f"/tmp/p384dbg/{n}.bin","wb").write(v)
