#!/usr/bin/env python3
"""Generate P-384 ECDSA KAT vectors for the CatOS kernel tls_p384.c verify core.

Outputs vectors.bin consumed by kat_main.c.  Each case carries:
  pub[96]  public key X||Y big-endian
  dlen     digest length (32 or 48)
  digest[48]
  r[48], s[48]
  expect   1 valid, 0 invalid, -1 malformed (off-curve / out of range)

Signatures/digests come from the cryptography package (OpenSSL backend), so
the oracle is independent of the kernel implementation.
"""
import hashlib
import os
import struct

from cryptography.hazmat.primitives import hashes
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.hazmat.primitives import serialization
from cryptography import x509
from cryptography.x509.oid import NameOID
import datetime

OUT = os.path.join(os.path.dirname(__file__), "vectors", "vectors.bin")

P = int("fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffeffffffff0000000000000000ffffffff", 16)
N = int("ffffffffffffffffffffffffffffffffffffffffc7634d81f4372ddf581a0db248b0a77aecec196accc52973", 16)


def bn384(x: int) -> bytes:
    return x.to_bytes(48, "big")


def _der_len(sig, i):
    b = sig[i]
    if b & 0x80 == 0:
        return b, i + 1
    n = b & 0x7F
    return int.from_bytes(sig[i + 1:i + 1 + n], "big"), i + 1 + n


def der_sig_to_rs(sig: bytes):
    # ECDSA Signature ::= SEQUENCE { r INTEGER, s INTEGER }
    assert sig[0] == 0x30
    _, i = _der_len(sig, 1)
    def read_int(i):
        assert sig[i] == 0x02
        ln, i = _der_len(sig, i + 1)
        v = int.from_bytes(sig[i:i + ln], "big")
        return v, i + ln
    r, i = read_int(i)
    s, i = read_int(i)
    return r, s


def make_key():
    return ec.generate_private_key(ec.SECP384R1())


def pub_bytes(key):
    pn = key.public_key().public_numbers()
    return bn384(pn.x) + bn384(pn.y)


def case(name, pub, digest, r, s, expect):
    return (name.encode(), pub, len(digest), digest.ljust(48, b"\x00"),
            bn384(r), bn384(s), expect)


def main():
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    cases = []
    messages = [b"CatOS v2.98 P-384 KAT message number one",
                b"secp384r1 certificate verification sanity check",
                b"the quick brown fox jumps over the lazy dog 0123456789"]

    keys = [make_key() for _ in messages]
    digests = [hashlib.sha384(m).digest() for m in messages]

    # a. positive: 3 independent keys / messages
    for i, (m, k, d) in enumerate(zip(messages, keys, digests)):
        sig = k.sign(m, ec.ECDSA(hashes.SHA384()))
        r, s = der_sig_to_rs(sig)
        cases.append(case(f"pos-{i}", pub_bytes(k), d, r, s, 1))

    # b. negative: tamper r, tamper s, wrong digest, wrong pub, out-of-range
    k0, d0 = keys[0], digests[0]
    sig0 = k0.sign(messages[0], ec.ECDSA(hashes.SHA384()))
    r0, s0 = der_sig_to_rs(sig0)
    pub0 = pub_bytes(k0)

    cases.append(case("neg-r-flip", pub0, d0, r0 ^ (1 << 200), s0, 0))
    cases.append(case("neg-s-flip", pub0, d0, r0, s0 ^ (1 << 150), 0))
    wrong_d = hashlib.sha384(b"another message entirely").digest()
    cases.append(case("neg-wrong-digest", pub0, wrong_d, r0, s0, 0))
    cases.append(case("neg-wrong-pub", pub_bytes(keys[1]), d0, r0, s0, 0))
    # r = n (out of range)
    cases.append(case("neg-r-out-of-range", pub0, d0, N, s0, 0))
    # s = n (out of range)
    cases.append(case("neg-s-out-of-range", pub0, d0, r0, N, 0))
    # off-curve point: keep x, y = y+1 (almost certainly not on curve)
    pn = k0.public_key().public_numbers()
    ybad = (pn.y + 1) % P
    cases.append(case("neg-off-curve", bn384(pn.x) + bn384(ybad), d0, r0, s0, -1))
    # r = 0 (invalid scalar)
    cases.append(case("neg-r-zero", pub0, d0, 0, s0, 0))

    # digest truncation path: 32-byte SHA-256 digest against a SHA-256 ECDSA
    # signature is still P-384 verify; expect valid when signed over SHA-256.
    k4 = make_key()
    m4 = messages[1]
    sig4 = k4.sign(m4, ec.ECDSA(hashes.SHA256()))
    r4, s4 = der_sig_to_rs(sig4)
    d4 = hashlib.sha256(m4).digest()
    cases.append(case("pos-sha256-digest", pub_bytes(k4), d4, r4, s4, 1))

    # ---- chain level: root -> leaf P-384 DER certificates -----------------
    root_key = make_key()
    leaf_key = make_key()
    now = datetime.datetime.utcnow()
    root_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "P384 KAT Root CA")])
    root_cert = (
        x509.CertificateBuilder()
        .subject_name(root_name)
        .issuer_name(root_name)
        .public_key(root_key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - datetime.timedelta(days=1))
        .not_valid_after(now + datetime.timedelta(days=3650))
        .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
        .sign(root_key, hashes.SHA384())
    )
    leaf_name = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, "p384-leaf.example")])
    leaf_cert = (
        x509.CertificateBuilder()
        .subject_name(leaf_name)
        .issuer_name(root_name)
        .public_key(leaf_key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(now - datetime.timedelta(days=1))
        .not_valid_after(now + datetime.timedelta(days=365))
        .sign(root_key, hashes.SHA384())
    )
    chain_dir = os.path.join(os.path.dirname(__file__), "vectors")
    with open(os.path.join(chain_dir, "root.der"), "wb") as f:
        f.write(root_cert.public_bytes(serialization.Encoding.DER))
    with open(os.path.join(chain_dir, "leaf.der"), "wb") as f:
        f.write(leaf_cert.public_bytes(serialization.Encoding.DER))

    with open(OUT, "wb") as f:
        f.write(struct.pack("<I", len(cases)))
        for name, pub, dlen, digest, r, s, expect in cases:
            f.write(struct.pack("<H", len(name)))
            f.write(name)
            f.write(pub)
            f.write(struct.pack("<B", dlen))
            f.write(digest)
            f.write(r)
            f.write(s)
            f.write(struct.pack("<b", expect))
    print(f"wrote {len(cases)} cases -> {OUT}")


if __name__ == "__main__":
    main()
