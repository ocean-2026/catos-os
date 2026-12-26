#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""gen_test_chain.py -- 生成客态 TLS 验签用的「测试根 + 叶」证书链（默认 P-384）。

用途（v2.98 P0 两项验收的取证材料）：
  * P-384 / secp384r1 客态验签：整条链用 ecdsa-with-SHA384 签发；
  * 客态 SAN mismatch 真负例：受信测试根签发、SAN 与访问主机名不符的叶证书。

为什么要测试根：内核只信任内置 115 根锚点，宿主机不可能拿到真 CA 私钥，
所以"受信但主机名不符"在客态无法构造。内核提供 **仅测试构建** 的额外锚点：
构建时 `-DCATOS_TLS_TEST_ROOT -I<本脚本产物目录>`，`src/tls.c` 把
`tls_test_root_der[]` 当作第 116 个可信根参与锚点匹配（发布构建不带该宏，
行为与 115 根完全一致）。

用法：
  python3 tests/tls/gen_test_chain.py --out artifacts/review/v298-tls/chain
产物（目录内）：
  root.der              测试根（自签，CA:TRUE，keyUsage keyCertSign）
  leaf-ok.der           叶证书，SAN dNSName 10.0.2.2（客态正例）
  leaf-mismatch.der     叶证书，SAN dNSName other.example（客态负例）
  chain-ok.pem          叶 + 根（服务器 load_cert_chain 用）
  chain-mismatch.pem    同上
  ok.key / mismatch.key 叶私钥
  tls_test_root.h       内核测试构建注入头（DER 字节 + Subject 名 SHA-256）
  chain.json            机器可读清单（端口/主机名/期望结论）
"""
import argparse
import datetime
import hashlib
import json
import os

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec
from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID


def _name(cn):
    return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])


def make_root(cn="CatOS Test Root P384"):
    key = ec.generate_private_key(ec.SECP384R1())
    now = datetime.datetime(2026, 1, 1)
    cert = (x509.CertificateBuilder()
            .subject_name(_name(cn))
            .issuer_name(_name(cn))
            .public_key(key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now)
            .not_valid_after(datetime.datetime(2036, 1, 1))
            .add_extension(x509.BasicConstraints(ca=True, path_length=None),
                           critical=True)
            .add_extension(x509.KeyUsage(
                digital_signature=True, content_commitment=False,
                key_encipherment=False, data_encipherment=False,
                key_agreement=False, key_cert_sign=True, crl_sign=True,
                encipher_only=False, decipher_only=False), critical=True)
            .sign(key, hashes.SHA384()))
    return key, cert


def make_leaf(root_key, root_cert, san_dns, cn):
    key = ec.generate_private_key(ec.SECP384R1())
    now = datetime.datetime(2026, 1, 1)
    cert = (x509.CertificateBuilder()
            .subject_name(_name(cn))
            .issuer_name(root_cert.subject)
            .public_key(key.public_key())
            .serial_number(x509.random_serial_number())
            .not_valid_before(now)
            .not_valid_after(datetime.datetime(2035, 1, 1))
            .add_extension(x509.BasicConstraints(ca=False, path_length=None),
                           critical=True)
            .add_extension(x509.SubjectAlternativeName([x509.DNSName(san_dns)]),
                           critical=False)
            .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]),
                           critical=False)
            .add_extension(x509.KeyUsage(
                digital_signature=True, content_commitment=False,
                key_encipherment=False, data_encipherment=False,
                key_agreement=False, key_cert_sign=False, crl_sign=False,
                encipher_only=False, decipher_only=False), critical=True)
            .sign(root_key, hashes.SHA384()))
    return key, cert


def subject_der(cert):
    """取 Subject Name 的 DER **内容**（去掉外层 0x30 tag + 长度字节）。

    口径必须与内核 `tls.c::name_extract` / `tools/tls/mk_roots.py::subject_name`
    一致：三者都对 Name SEQUENCE 的 content 做 SHA-256（der_child 返回 content
    起点与 content 长度）。若用 `public_bytes()` 的完整 TLV（含 tag+len），
    哈希会与内核算出的 subj_hash 不一致，导致锚点匹配失败。
    """
    try:
        tlv = cert.subject.public_bytes()
    except TypeError:                      # 老版本需要 backend 参数
        from cryptography.hazmat.backends import default_backend
        tlv = cert.subject.public_bytes(default_backend())
    # 剥掉外层 tag 与长度字节，只留 content。
    l = tlv[1]
    h = 2
    if l & 0x80:
        n = l & 0x7f
        l = int.from_bytes(tlv[2:2 + n], "big")
        h = 2 + n
    return tlv[h:h + l]


def c_array(b, per=12):
    lines = []
    for i in range(0, len(b), per):
        chunk = ", ".join("0x%02x" % x for x in b[i:i + per])
        lines.append("    " + chunk + ",")
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", default="artifacts/review/v298-tls/chain")
    args = ap.parse_args()
    out = os.path.abspath(args.out)
    os.makedirs(out, exist_ok=True)

    root_key, root_cert = make_root()
    ok_key, ok_cert = make_leaf(root_key, root_cert, "10.0.2.2", "10.0.2.2")
    mm_key, mm_cert = make_leaf(root_key, root_cert, "other.example", "other.example")

    root_der = root_cert.public_bytes(serialization.Encoding.DER)
    ok_der = ok_cert.public_bytes(serialization.Encoding.DER)
    mm_der = mm_cert.public_bytes(serialization.Encoding.DER)
    root_pem = root_cert.public_bytes(serialization.Encoding.PEM)

    def w(name, data):
        p = os.path.join(out, name)
        with open(p, "wb") as f:
            f.write(data)
        return p

    w("root.der", root_der)
    w("leaf-ok.der", ok_der)
    w("leaf-mismatch.der", mm_der)
    w("chain-ok.pem", ok_cert.public_bytes(serialization.Encoding.PEM) + root_pem)
    w("chain-mismatch.pem", mm_cert.public_bytes(serialization.Encoding.PEM) + root_pem)
    for tag, k in (("ok", ok_key), ("mismatch", mm_key)):
        w("%s.key" % tag, k.private_bytes(serialization.Encoding.PEM,
                                          serialization.PrivateFormat.PKCS8,
                                          serialization.NoEncryption()))

    subj = subject_der(root_cert)
    subj_hash = hashlib.sha256(subj).hexdigest()
    header = """/* tls_test_root.h -- generated by tests/tls/gen_test_chain.py; DO NOT EDIT.
 *
 * 仅用于测试构建（-DCATOS_TLS_TEST_ROOT）：把一张 P-384 测试根当作额外可信
 * 锚点注入内核，用来在客态构造「受信根 + 主机名不符」的负例与 P-384 正例。
 * 发布构建不带该宏，本文件不参与编译。
 */
#ifndef TLS_TEST_ROOT_H
#define TLS_TEST_ROOT_H

#include <stdint.h>

static const uint8_t tls_test_root_der[] = {
%s
};
static const uint16_t tls_test_root_len = %d;
static const uint8_t tls_test_root_subj[32] = {
%s
};
static const char tls_test_root_cn[] = "CatOS Test Root P384";

#endif /* TLS_TEST_ROOT_H */
""" % (c_array(root_der), len(root_der),
       ", ".join("0x%02x" % b for b in bytes.fromhex(subj_hash)))
    w("tls_test_root.h", header.encode())

    manifest = {
        "root_cn": "CatOS Test Root P384",
        "root_der_sha256": hashlib.sha256(root_der).hexdigest(),
        "root_subject_sha256": subj_hash,
        "root_subject_der_len": len(subj),
        "leaf_ok_san": "10.0.2.2",
        "leaf_mismatch_san": "other.example",
        "signature_alg": "ecdsa-with-SHA384",
        "curve": "secp384r1",
        "expect": {
            "ok": "TLS:chain ok anchor=CatOS Test Root P384",
            "mismatch": "TLS:cert hostname mismatch host=10.0.2.2",
        },
    }
    with open(os.path.join(out, "chain.json"), "w") as f:
        json.dump(manifest, f, indent=2)
    print(json.dumps(manifest, indent=2))
    print("out:", out)


if __name__ == "__main__":
    main()
