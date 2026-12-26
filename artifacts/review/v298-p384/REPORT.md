# v2.98 P0 — P-384 / secp384r1 证书验签 · 验收报告

- 工作树：`/home/user/wt/p384`（分支 `feat/v298-p384`，基线 `c532dcb6`）
- 范围：为 CatOS 内核 TLS 补齐 NIST P-384（secp384r1）ECDSA 证书验签能力
- 日期：2026-12-26

## 1. 交付改动

| 文件 | 说明 |
| --- | --- |
| `kernel_v25/src/tls_p384.c`（新增） | 384 位素域算术 + 仿射坐标点群 + ECDSA P-384 验签，freestanding |
| `kernel_v25/include/tls_p384.h`（新增） | 公共验签 API 声明 |
| `kernel_v25/src/tls.c`（修改） | SPKI 识别 `secp384r1`；按父证书曲线路由 P-384 验签；48+48 签名解码；SKE 分支 |
| `kernel_v25/build.sh`（修改） | 源文件清单与 `KERNEL_OBJS` 各加入 `tls_p384.c` / `tls_p384.o`（编译顺序、CFLAGS 未改） |
| `artifacts/review/v298-p384/kat/` | 可复跑的宿主 KAT 生成器、harness、计时程序与运行日志 |

未改动：GUI、浏览器、门禁脚本、`crypto.c`（SHA-384 复用现有实现）、第三方 uECC（P-256 路径保持不变）。未跑全量 `build.sh`、未起 QEMU、未 push。

## 2. 实现要点

### 2.1 素域算术（`tls_p384.c`）
- 定宽 `12 × uint32_t` limb（小端 limb，`v[0]` 最低有效位）；无浮点、无 SSE/x87、无 libc、无递归。
- 加减（`badd`/`bsub` + 域内条件约简）、进位感知的长除余数 `rem_mod`（768-bit 被除数对 384-bit 模数，保留最高溢出位参与比较）。
- 模乘 `mul_mod`（schoolbook `bmul24` + `rem_mod`）；模逆走 Fermat 小定理 `a^{-1} = a^{p-2} mod p` / `a^{-1} = a^{n-2} mod n`（p、n 均素数），`pow_mod` 双加二进制。
- 大端 48 字节 → limb：`be_to_bw`（大端组字）。

### 2.2 点群（仿射坐标）
- 曲线 `y² = x³ − 3x + b`（`a = −3`）。
- 仿射加法：共点判重、`P + (−P)` 返无穷；倍增斜率 `λ = (3x² − 3)/(2y)`；一般加 `λ = (y₂−y₁)/(x₂−x₁)`。
- 标量乘：双加（MSB first），结果落到仿射点；`on_curve` 校验 `y² = x³ − 3x + b mod p`。
- 选择仿射而非 Jacobian：点群公式短、可审计；代价是每个加/倍点做一次 Fermat 求逆（见 §6 性能风险）。
- 曲线参数（p、n、Gx、Gy、b）取自标准 NIST P-384 常量，宿主 KAT 阶段与 pycryptodome `_curves['P-384']` 逐值比对。

### 2.3 ECDSA 验签
- 输入：公钥 X/Y（48+48 大端）、摘要、r、s（各 48 字节大端）。
- 校验 `1 ≤ r,s < n`；摘要取左起 `min(384, hlen)` 位，短摘要左侧补零（ANSI X9.62）。
- `w = s⁻¹ mod n`，`u₁ = z w mod n`，`u₂ = r w mod n`，`Q = u₁G + u₂P`；`Q` 无穷则拒绝；`Q.x mod n == r` 判有效。
- 返回：`1` 有效 / `0` 无效（篡改、错摘要、错公钥、越界）/ `−1` 畸形（离线点、r/s 为 0、不可求逆）。

### 2.4 tls.c 接线
- OID：`secp384r1 = 1.3.132.0.34 = {0x2b,0x81,0x04,0x00,0x22}`（5 字节）；`ecdsa-with-SHA384 = 1.2.840.10045.4.3.3` 已在既有 OID 表中。
- `spki_parse()`：namedCurve 同时接受 secp256r1 / secp384r1；P-384 接受 97 字节未压缩点 `0x04 ‖ X(48) ‖ Y(48)`，存入 `ec_pub384[96]` 并置 `ec_is_p384`；P-256 路径仍写 `ec_pub[64]`。
- `cert_signed_by()`：父证书为 P-384 时走 `verify_ecdsa_p384()`；否则维持原 uECC P-256；RSA 路径不变。
- `leaf_verify_ske()`：叶证书为 P-384 时用 P-384 验签（32 字节 SHA-256 握手摘要），否则维持原路径。
- 新增 `der_read_int48` / `ecdsa_decode_rs384`：解码 P-384 签名 SEQUENCE 的两个 INTEGER（允许前导 `0x00` 补字节，最长 48 字节，右对齐）。
- 摘要：`crypto_sha384` 复用 `crypto.c` 既有 FIPS 180-4 实现（`crypto.h` 已声明），未在 `crypto.c` 新增代码。

### 2.5 许可与红线
- `tls_p384.c/.h` 为本次新写，`SPDX-License-Identifier: BSD-2-Clause`；算法公式属公开领域教材（ANSI X9.62 / SEC1 / FIPS 186-4）。未引入 GPL/AGPL 代码，未抄第三方实现。
- 栈：所有临时量为栈局部；`apt`/`bw` 为定宽结构，单帧远小于 8 KiB；`.rodata` 仅放曲线常量，无静态大数组。

## 3. 向量来源（独立预言机）
- `kat/gen_vectors.py` 使用 Python `cryptography`（OpenSSL 后端）生成 P-384 密钥与签名；签名/摘要不由内核实现产生，作为独立对照。
- 消息、密钥、链证书均随机生成；根→叶为真实 DER X.509 链（根自签 CA，叶由根签发，签名 `ecdsa-with-SHA384`）。
- 向量二进制格式见 `gen_vectors.py` 头注释：`pub[96] | dlen | digest[48] | r[48] | s[48] | expect`。

## 4. 验收命令与真实输出

### 4.1 单 TU 32 位 freestanding 编译自检
命令（见 `freestanding_build.log`）：
```
gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -mno-sse -mno-sse2 \
    -O2 -std=c99 -Wall -Iinclude -c src/tls_p384.c -o /tmp/p384.o
```
结果：`RC=0`，无告警，目标文件 6524 字节。本机 32 位 gcc 可用（`-m32` 成功），未降级到 `-m64`。

### 4.2 宿主 KAT（正例 / 反例 / 畸形）
命令：`sh artifacts/review/v298-p384/kat/run_kat.sh`（Python 重生向量 → gcc 64 位编 harness → 回放）。
真实输出（`kat_run.log`）：

```
PASS  pos-0                  verify=1 expect=1
PASS  pos-1                  verify=1 expect=1
PASS  pos-2                  verify=1 expect=1
PASS  neg-r-flip             verify=0 expect=0
PASS  neg-s-flip             verify=0 expect=0
PASS  neg-wrong-digest       verify=0 expect=0
PASS  neg-wrong-pub          verify=0 expect=0
PASS  neg-r-out-of-range     verify=0 expect=0
PASS  neg-s-out-of-range     verify=0 expect=0
PASS  neg-off-curve          verify=-1 expect=-1
PASS  neg-r-zero             verify=0 expect=0
PASS  pos-sha256-digest      verify=1 expect=1
PASS  chain: root -> leaf DER signature verified (host 8529.428 ms)
PASS  chain: mutated r rejected

=== KAT summary: 14 passed, 0 failed ===
```

- 正例：3 组独立 P-384/SHA-384 签名 + 1 组 SHA-256 摘要 P-384 签名，全部 `verify=1`。
- 反例（全部拒绝且不崩溃）：
  - 篡改 r（`r ⊕ 2^200`）、篡改 s（`s ⊕ 2^150`）；
  - 换摘要（另一消息的 SHA-384）；
  - 换公钥（另一密钥的公钥）；
  - r = n、s = n（越界）；r = 0；
  - 离线点（保留 x，y+1，不在曲线上 → 返回 `−1`）。
- 链级：根公钥验证叶证书 DER 签名通过；篡改 r 后被拒。

### 4.3 链级 DER 从零验证
- `kat/kat_main.c` 内置与 `tls.c` 同构的 DER 遍历镜像：解析 root 证书 SPKI 公钥，提取 leaf 的 TBS 原始字节、SHA-384 摘要、签名 SEQUENCE，调用 `tls_p384_ecdsa_verify()` 从零验签，结果 `PASS`。
- 根/叶 DER 由 `gen_vectors.py` 落盘到 `kat/vectors/root.der`、`kat/vectors/leaf.der`（可重生，已 gitignore）。

### 4.4 性能（宿主量级）
命令：`./perf_main vectors/vectors.bin`（每个正例 best-of-3，宿主 x86_64）：
```
pos-0                  best-of-3 8227.5 ms
pos-1                  best-of-3 8065.6 ms
pos-2                  best-of-3 8157.1 ms
pos-sha256-digest      best-of-3 8193.6 ms
positive cases=4  avg best-of-3 8160.9 ms/verify
```
- 量级：宿主单次 P-384 验签约 **8.1 秒**（最佳 3 次）；链级一次验签约 8.5 秒。
- 慢的根因：仿射坐标每个加/倍点做一次 Fermat 模逆（384 位 `pow_mod`，约 576 次模乘），整条标量乘约数百次点运算叠加。
- 客态（32 位无 long mode、无 SSE/x87、内核帧）会更慢；这里只给出宿主量级作为上界参照，未在 QEMU/内核实测。

## 5. 验证覆盖与未覆盖
- 已覆盖：P-384/SHA-384、P-384/SHA-256 摘要；正例、篡改、错摘要、错公钥、越界、零标量、离线点；真实 DER 根→叶链。
- 未覆盖：
  - P-521（secp521r1）未实现；本次仅 P-384。
  - 未在内核/QEMU 实测握手；未跑全量内核构建与 21 道门禁（按边界由父代理合并后执行）。
  - 未做侧信道/计时攻击防护；标量与私钥不在本模块处理。
  - 标量乘为常数结构但数据相关分支（`if (bit)`），非常数时间。

## 6. 剩余风险与后续建议
1. **性能（首要）**：仿射 Fermat 求逆导致单次验签宿主约 8 秒，客态不可用于握手时延预算。建议后续把点群升级为 Montgomery 域 + Jacobian 射影坐标（点间不做求逆，仅最后仿射还原一次），预计可降两个数量级；素域 `mul_mod` 已隔离，替换点群层不影响 ECDSA 外层。
2. **曲线扩展**：若后续需要 P-521，limb 宽度（12×uint32=384）需参数化，当前结构按 384 位定宽。
3. **digest 边界**：摘要长度 >48 按 48 截；SHA-1/其他摘要宽度未在 P-384 路径专门测试。
4. **DER 健壮性**：签名 INTEGER 允许前导零补字节；超长/截断签名由解码层返回 `−1`。
5. 本报告数值来自宿主编译器 `-O2`；内核 `CFLAGS` 为 `-O2 -Wall`（无 `-Werror`），`tls_p384.c` 在其选项下 32 位编译干净。

## 7. 复跑方式
```
cd artifacts/review/v298-p384/kat
sh run_kat.sh                 # 重生向量 + 编 harness + 回放（14/14）
./perf_main vectors/vectors.bin   # 宿主耗时（best-of-3）
```
32 位自检：
```
cd kernel_v25
gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -mno-sse -mno-sse2 \
    -O2 -std=c99 -Wall -Iinclude -c src/tls_p384.c -o /tmp/p384.o
```
