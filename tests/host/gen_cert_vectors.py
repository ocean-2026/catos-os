#!/usr/bin/env python3
"""Generate X.509 DER vectors for the CatOS TLS cert-verify host test.

Outputs (into a dir passed as argv[1], default /tmp/catos_tls_vec):
  ca.der          self-signed CA (CA:TRUE, RSA-2048)
  leaf_good.der   leaf signed by CA, SAN DNS=example.com, CN=example.com
  leaf_self.der   lone self-signed leaf, CN=example.com (must be rejected)
  leaf_mismatch.der CA-signed, SAN DNS=other.example (hostname mismatch)
  leaf_exp.der    CA-signed but validity already expired
"""
import os, sys, datetime
from cryptography import x509
from cryptography.x509.oid import NameOID
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import rsa

OUT = sys.argv[1] if len(sys.argv) > 1 else "/tmp/catos_tls_vec"
os.makedirs(OUT, exist_ok=True)

def make_key():
    return rsa.generate_private_key(public_exponent=65537, key_size=2048)

def save_der(name, cert):
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(cert.public_bytes(serialization.Encoding.DER))

# CA
ca_key = make_key()
ca_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "CatOS Test CA")])
ca = (x509.CertificateBuilder()
      .subject_name(ca_name).issuer_name(ca_name)
      .public_key(ca_key.public_key())
      .serial_number(x509.random_serial_number())
      .not_valid_before(datetime.datetime(2020, 1, 1))
      .not_valid_after(datetime.datetime(2035, 1, 1))
      .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
      .sign(ca_key, hashes.SHA256()))
save_der("ca.der", ca)

def leaf_builder(cn, san, issuer, issuer_key, not_before, not_after):
    key = make_key()
    b = (x509.CertificateBuilder()
         .subject_name(x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)]))
         .issuer_name(issuer.subject if hasattr(issuer, "subject") else issuer)
         .public_key(key.public_key())
         .serial_number(x509.random_serial_number())
         .not_valid_before(not_before).not_valid_after(not_after)
         .add_extension(x509.SubjectAlternativeName([x509.DNSName(san)]), critical=False))
    return b.sign(issuer_key, hashes.SHA256())

good = leaf_builder("example.com", "example.com", ca, ca_key,
                    datetime.datetime(2020, 1, 1), datetime.datetime(2035, 1, 1))
save_der("leaf_good.der", good)

mismatch = leaf_builder("other.example", "other.example", ca, ca_key,
                        datetime.datetime(2020, 1, 1), datetime.datetime(2035, 1, 1))
save_der("leaf_mismatch.der", mismatch)

exp = leaf_builder("example.com", "example.com", ca, ca_key,
                    datetime.datetime(2000, 1, 1), datetime.datetime(2005, 1, 1))
save_der("leaf_exp.der", exp)

# self-signed lone leaf
ss_key = make_key()
ss_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "example.com")])
ss = (x509.CertificateBuilder()
      .subject_name(ss_name).issuer_name(ss_name)
      .public_key(ss_key.public_key())
      .serial_number(x509.random_serial_number())
      .not_valid_before(datetime.datetime(2020, 1, 1))
      .not_valid_after(datetime.datetime(2035, 1, 1))
      .add_extension(x509.SubjectAlternativeName([x509.DNSName("example.com")]), critical=False)
      .sign(ss_key, hashes.SHA256()))
save_der("leaf_self.der", ss)

print("vectors written to", OUT)
