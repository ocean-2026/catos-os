# v2.94.1 HTTPS/TLS 算法补齐 — 实测与交付备忘（2026-12-25）

工作树 `/home/user/wt/https-algos`，分支 `feat/https-algos-1225`，基线 v2.94.0 = `2f966835`。
本轮改动**尚未 git 提交**（见末尾「未完成项」）。

## 1. 代码改动（未提交）

| 文件 | 改动 |
|---|---|
| `kernel_v25/include/crypto.h` | 新增 `crypto_sha384`/`crypto_sha1` 声明；RSA 通用 `rsa_di_t` 枚举 + `crypto_rsa_pkcs1_verify` + SHA1/256/384/512 包装器声明 |
| `kernel_v25/src/crypto.c` | `crypto_sha384`（复用 sha512_worker + 专用 IV，48B）、`crypto_sha1`（FIPS 180-1）；RSA 验签重构为通用 DigestInfo 版本 + 四个哈希包装器；自测内 SHA1/SHA384 KAT 向量 |
| `kernel_v25/src/tls.c` | 签名算法 OID 解析、`SIG_*` 枚举、`tls_cert_t.sig_alg`、`sig_alg_digest`、RSA/ECDSA 验签分发；ECDSA 摘要按 P-256 内部 32B 截断；SKE 摘要保持 SHA-256（TLS1.2 transcript hash） |

新增测试/探测：
- `tests/host/host_rsa_algo_test.c` — RSA PKCS#1 v1.5 SHA1/256/384/512 对拍 libcrypto（有效 + 错摘要/篡改签名/外来公钥负例）。
- `tests/host/host_ecdsa_algo_test.c` — ECDSA P-256 SHA256/SHA384 对拍 libcrypto（有效 + 篡改摘要负例）。
- `tests/v2941_host_probe.py` — 宿主可达性 + 证书链算法探测，输出 `host-probe/`。
- `tests/v2941_https_sites.py` — 客态真实站点 + 三类负例探针（`--neg-only` / `--neg-target` 可选）。

## 2. 宿主 KAT（已跑通，宿主临时二进制 /tmp，不交付）

- `gcc -std=c11 -fno-builtin -Ikernel_v25/include tests/host/host_rsa_algo_test.c kernel_v25/src/crypto.c -o /tmp/host_rsa_algo_test -lcrypto` → **RESULT PASS**（RSA PKCS#1 v1.5 SHA1/256/384/512 与 libcrypto 一致）。
- `gcc -std=c11 -fno-builtin -Ikernel_v25/include -Ikernel_v25/src tests/host/host_ecdsa_algo_test.c kernel_v25/src/crypto.c kernel_v25/src/third_party/uecc/uECC.c -o /tmp/host_ecdsa_algo_test -lcrypto` → **RESULT PASS**（ECDSA P-256 SHA256/SHA384 与 libcrypto 一致）。
- CRYPTO_SELFTEST：`sha1(abc)/sha1(empty)/sha1(63B)`、`sha384(abc)/sha384(empty)/sha384(119B)` 全部 **PASS，0 failures**。

## 3. 客态实测（QEMU e1000 + slirp，最终 ISO）

ISO 已含本轮改动：`kernel_v25/catos.iso` 13,961,216 B（20:36 构建）。

### 3.1 真实站点（3 站，全部 PASS；证据 `sites/real-*.txt`）

| 站点 | 串口打点 | 状态/字节 | 锚点 |
|---|---|---|---|
| example.com | `TLS:chain ok anchor=alb-outbound-gateway CA`；`[curl] OK status=200 bytes=577 scheme=https trust=verified-root-anchor` | 200 / 577B | alb-outbound-gateway CA |
| httpbin.org | 同上 anchor；`[curl] OK status=200 bytes=8632 scheme=https trust=verified-root-anchor` | 200 / 8632B | alb-outbound-gateway CA |
| www.baidu.com | 同上 anchor；`[curl] OK status=200 bytes=227 scheme=https trust=verified-root-anchor` | 200 / 227B | alb-outbound-gateway CA |

> 注：宿主探测 baidu 为 2443B，客态取到 227B（网关拦截返回的精简页），200 + 锚点验证通过，不影响算法结论。

### 3.2 负例（证据 `sites/N-*.txt`）

| 负例 | curl 屏幕 | 串口 | webdump | 客态拒绝原因 |
|---|---|---|---|---|
| 自签 self (`:8161`) | `curl: (60) TLS certificate rejected` | `[curl] FAIL rc=-9 scheme=https follow=0` | `webdump: HTTPS fetch failed: (60) TLS certificate rejected`，`[webdump] FAIL rc=-9` | `TLS:cert no trusted root anchor` |
| 错主机名 mismatch (`:8162`) | `curl: (60) TLS certificate rejected` | `[curl] FAIL rc=-9 scheme=https follow=0` | **未采到**（客态被邻居代理按名杀 QEMU，见 §6） | `TLS:cert no trusted root anchor` |
| 过期 expired (`:8163`) | **未采到** | **未采到** | **未采到** | 证书已生成（`sites/expired.pem`，validity 2000-2005），客态握手未及执行 |

## 4. 算法矩阵（现状）

| 类别 | 算法 | 实现 | 验证方式 |
|---|---|---|---|
| 哈希 | SHA-1 | ✓ | 宿主 KAT（selftest 向量） |
| 哈希 | SHA-256 | ✓（基线） | 基线 + 宿主 KAT |
| 哈希 | SHA-384 | ✓（本轮新增） | 宿主 KAT（selftest 向量） |
| 哈希 | SHA-512 | ✓（基线） | 基线 |
| RSA PKCS#1 v1.5 验签 | SHA1 | ✓（本轮新增） | 宿主 KAT 对拍 libcrypto |
| RSA PKCS#1 v1.5 验签 | SHA256 | ✓ | 宿主 KAT 对拍 libcrypto |
| RSA PKCS#1 v1.5 验签 | SHA384 | ✓（本轮新增） | 宿主 KAT 对拍 libcrypto |
| RSA PKCS#1 v1.5 验签 | SHA512 | ✓（本轮新增） | 宿主 KAT 对拍 libcrypto |
| ECDSA P-256 验签 | SHA256 | ✓ | 宿主 KAT 对拍 libcrypto；客态真实链命中 |
| ECDSA P-256 验签 | SHA384 | ✓（本轮新增） | 宿主 KAT 对拍 libcrypto |
| ECDSA P-256 验签 | SHA512 | 分发已写，**未 KAT** | 边界：仅代码路径，未对拍 |
| 曲线 | secp256r1 (P-256) | ✓ | 客态真实链 + 宿主 KAT |
| 曲线 | secp384r1 (P-384) | **未实现** | 边界：uECC 未自带该曲线，SPKI 解析拒绝非 P-256 |

## 5. 边界与如实说明

1. **真实网络仅暴露 ECDSA-P256-SHA256**：本机出网经网关 TLS 拦截，所有外部站呈现的证书链都是 EC P-256 / `ecdsa-with-SHA256`、两级链，签发者 `C=CN, ST=Beijing, L=Beijing, O=volcengine, CN=alb-outbound-gateway CA`（已在内置根表 `root_cn_113`）。上游站点真实证书算法被网关掩盖，**客态无法直连验证 RSA / ECDSA-SHA384 / SHA512**；这些路径由宿主 KAT 覆盖。宿主探测原始 transcript：`host-probe/raw/`，汇总 `host-probe/summary.{json,md}`。
2. **错主机名判定在客态走不到 hostname 比对**：测试侧 CA 私钥不可得，客态不信任宿主自签 CA，mismatch 证书在 anchor 检查即被拒。hostname-mismatch 的判定由宿主 KAT 向量 `leaf_mismatch`（`tests/host/gen_cert_vectors.py` / `host_cert_test.c`）覆盖。
3. **P-384 (secp384r1) 未实现**：作为边界记录，本轮未硬上。
4. **ECDSA-SHA512**：摘要分发路径已写（`sig_alg_digest` / `verify_ecdsa`），但未做宿主 KAT 对拍。

## 6. 未完成项（交接）

- **过期负例客态证据未采到**：`expired.pem/key` 已就位；两轮客态在第二个负例前后被其他代理（`links-http`/`gui-perf` 等）按名杀掉 QEMU（共享单实例机器，租约被长租抢占）。重跑命令：`python3 tests/v2941_https_sites.py --neg-only --neg-target expired`（`--neg-target` 仅跑过期端点，缩短窗口）。期望串口：`TLS:cert expired/not-yet-valid host=10.0.2.2` + `[curl] FAIL rc=-9`；屏幕 `(60) TLS certificate rejected`。
- **mismatch webdump 证据未采到**：curl 侧已拒；webdump 行为与 self 一致（self 已证 webdump 同样失败不误报）。
- **回归 `tests/v294_https_verify.py` 未在最终 ISO 上重跑**：期望 15/15；本轮改动理论上不影响基线明文/gzip/deflate/重定向路径，但需在拿到空闲 QEMU 后补跑确认。
- **尚未 git 提交**：按规则只 `git add` 具体文件、不 push、不改 `integ/` 与主工作树。待补完上述客态证据 + 回归后再提交，交付 commit hash。
- `tests/host/host_cert_test.c` 在本树当前链接不通（缺 `net_tcp_reset` 桩 + `dfl_inflate`），属既有缺口，本轮未依赖。
