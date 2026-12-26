# v298 TLS 客态握手取证 — 离线 ClientHello 二分

## 结论（2026-12-27 01:40 本地）

客态探针首跑两口都在握手阶段被 `TLS:alert level=2 desc=40 host=10.0.2.2`、
`[curl] FAIL rc=-6`（send request failed，**不是** rc=-9 证书拒绝）。离线用真实
`build_clienthello()` 回放本地 OpenSSL 3.0.2 服务端，复现 `no shared cipher`
（statem_srvr.c:2220），握手死在 ServerHello 之前——锚点比对 / P-384 验签 /
SAN 主机名比对都还没走到。

**触发点定位：`supported_groups`（扩展 0x000A）只列了 secp256r1（0x17），
缺 secp384r1（0x18）。**

- 客人 CH 七个扩展的长度 / 字节序经切片解析全部 RFC 合法（见下「扩展解析」），
  SNI 0x0000、ALPN 0x0010、sigalgs 0x000D、point formats 0x000B、ticket
  0x0023、renegotiation_info 0xFF01 单独回放均不触发拒绝。
- 测试链是 P-384 ECDSA 叶证书。OpenSSL 3.0.2 服务端在证书参数兼容检查里
  （`tls1_check_cert_param` → `tls1_check_group_id`）要求：所加载 EC 叶证书自己
  的曲线必须出现在客户端 offered group 列表里。列表里只有 P-256、缺 P-384，
  于是没有任何套件被判定为与证书兼容，`ssl3_choose_cipher` 返回 NULL，报
  `no shared cipher` 并在 ServerHello 前中止。

## 修复

`kernel_v25/src/tls.c` `build_clienthello()` 的 supported_groups 列表由
`0x0017` 扩成 `0x0017 0x0018`（list len 4）。

- 离线回放确认：补 0x18 后，OpenSSL s_server 与 Python `ssl` 服务端都回
  ServerHello（record type 22），握手继续到 Certificate → ServerKeyExchange →
  HelloDone。
- 服务端实际协商出的 ECDHE 共享曲线仍是 **group 23（P-256）**，point len 65
  （`which_group3` 解析：`ServerKeyExchange curve_type=3 group=23 ptlen=65`）。
  即内核现有 P-256 ECDH 路径即可走完；P-384 只出现在证书 / SKE 签名验签路径。

## 已确认的边界（不是本次编码缺陷）

- 内核 ECDH **不能**推导 P-384 共享密钥：`tls_p384.c` 目前只有 ECDSA verify，
  SKE 解析段仍硬编码 `curve_id != 23` 拒绝。若将来有服务端选中 P-384 ECDH
  临时份额，需要补 P-384 ECDH（标量乘 + 48 字节 PMS），属独立特性，需 KAT
  与评审，夜间不自行拍板。
- 0x18 列入 advertised 列表是为过服务端证书曲线兼容闸；当前协商仍落 P-256。

## 离线复现

```sh
# 1. 编译 harness（仓库根目录）
gcc -std=c11 -Ikernel_v25/include \
  artifacts/review/v298-tls/offline/dump_ch.c \
  kernel_v25/src/crypto.c kernel_v25/src/tls_aes.c kernel_v25/src/tls_p384.c \
  kernel_v25/src/inflate.c kernel_v25/src/third_party/uecc/uECC.c \
  kernel_v25/src/third_party/tiny-aes/aes.c -o /tmp/dump_ch -lcrypto
/tmp/dump_ch                      # 写 /tmp/ch.bin

# 2. 回放（openssl s_server；加 --python 同时打 Python ssl 服务端）
python3 artifacts/review/v298-tls/offline/replay_offline.py --python
```

## 扩展解析（补丁后客人 CH，body 163 字节）

| 扩展 | 类型 | 数据 | 判定 |
|------|------|------|------|
| 0x000A groups | 6 | `0004 0017 0018` | 列表长 4，P-256 + P-384（修复后） |
| 0x000D sigalgs | 42 | `0028` + 40 字节，与 s_client 参考逐字节一致 | 合法 |
| 0x0000 SNI | 13 | `000b 0000 0008 31302e302e322e32` | list 11 / type 0 / name len 8 |
| 0x000B point formats | 2 | `01 00` | count 1 / uncompressed |
| 0x0023 ticket | 0 | 空 | 合法 |
| 0x0010 ALPN | 20 | `0012 08 http/1.1 08 http/1.0` | list 18，两条 8 字节 |
| 0xFF01 reneg | 1 | `00` | 空 secure-renegotiation |

## 二分矩阵（P-384 测试证书，离线回放首条记录）

| 客户端 offered groups | 服务端证书 | 结果 |
|------------------------|------------|------|
| 0x17 only（补丁前客人） | P-384 | ALERT 40 no shared cipher |
| 0x18 only | P-384 | OK16 ServerHello |
| 0x17 + 0x18 | P-384 | OK16，SKE group 23 |
| 0x17 only | P-256 自签 | OK16 |
| 0x18 only | P-256 自签 | ALERT |

交叉模式（证书曲线必须出现在客户端列表）印证上面的证书曲线兼容闸，而非套件
列表本身问题：客人套件 `CCA9 C02B CCA8 C02F C027` 与头段在「客人头 + 参考
扩展」骨架下回放即通过。
