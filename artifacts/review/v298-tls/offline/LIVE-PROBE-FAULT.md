# 客态探针复测状态（2026-12-27 02:35 本地，未闭环）

## 已闭环：ClientHello 扩展块

见同目录 `README.md`。补丁：`tls.c::build_clienthello()` supported_groups 由
仅 `0x17` 扩为 `0x17 0x18`。离线 s_server / Python ssl 均回 ServerHello，握手到
Certificate → SKE → HelloDone；SKE 协商 group=23（P-256），kernel P-256 ECDH
路径可继续。

## 未闭环：链签名 P-384 验签在内核内冻结

测试 ISO（`CATOS_TLS_TEST_ROOT=…/chain`）跑 `tests/v298_tls_chain_probe.py`，
8171 正例串口分步标记（`TLS:dbg …`，临时插入 `tls.c`，定位后移除）：

```
TLS:rec msgs=1 port=8171 host=10.0.2.2      # ServerHello
TLS:rec msgs=1 port=8171 host=10.0.2.2      # Certificate
TLS:dbg parsed[0] bc=1 ca=0 ku=1 eku=1 san=1 tbs=325   # leaf
TLS:dbg parsed[1] bc=1 ca=1 ku=1 eku=0 san=0 tbs=298   # root
TLS:rec msgs=1 …                            # ServerKeyExchange
TLS:dbg ske group=23 blen=176
TLS:dbg ske sig ok                          # SKE 签名验签通过（leaf 公钥，P-384）
TLS:rec msgs=1 …                            # HelloDone
TLS:dbg verify_peer entry n=2
TLS:dbg v-valid now=1798306518
TLS:dbg v-policy ok
TLS:dbg v-prechain n=2
TLS:dbg signed_by sigalg=6 parent_rsa=0 parent_p384=1 siglen=103
TLS:dbg p384-verify entry siglen=103
```

之后串口再无任何输出（连 GUI 帧也停），内核冻结/硬故障；**没有**打印
`p384 verify rc=`，也没有 `chain signature verify failed` 或 `chain ok anchor=`。

### 两个 P-384 验签调用对比

| 调用 | 公钥 | 摘要 | 签名 | 结果 |
|------|------|------|------|------|
| SKE 验签（`leaf_verify_ske`） | leaf `ec_pub384` | SHA-256 32B | 104B | `rc=1` 通过 |
| 链签名验签（`cert_signed_by(leaf, root)`） | root `ec_pub384` | SHA-384 48B | 103B | 内核冻结，未返回 |

- 离线 OpenSSL：`openssl verify -CAfile chain-ok.pem leaf-ok.der` = OK，夹具链有效。
- 宿主 64 位直接链 `tls_p384.c` 调 `tls_p384_ecdsa_verify` 不崩溃（子代理 KAT
  链级真实 DER 根→叶验签 14/14 通过）；疑似 `-m32` freestanding 集成/栈/越界
  读取问题，而非模块数学本身。
- 提取的链级输入在 `p384-chain/`（`root_pub.bin` 96B、`leaf_r.bin`/`leaf_s.bin`
  48B、`leaf_tbs_digest.bin` 48B；`extract.py` 重生成）。注意本目录 digest 切片
  口径与内核 `tbs` 可能有 2–4 字节偏差，复现以内核 `cert_parse_one` 实际切片为准。

## 排查结论（2026-12-27 离线闭环，待客态 ISO 复核）

**根因**：`tls_https_get()` 应用数据循环里的 `junk[16384]` 局部栈数组
（同段 `inner/frag/resp/dchunk` 均已 `static`，唯独它漏标）。-m32 下
`tls_https_get` 栈帧达 **18 288 B**（编译器为其生成逐页栈探针下探 16 KiB），
单帧即超 8 KiB 内核栈；链验签再叠加 P-384 模块最深约 2.4 KiB 帧，栈向下
越界踩穿任务栈下方 .bss，第二次（链签名）路径栈更深，破坏关键状态后冻结。

**模块已排除**：64 位 ASan/UBSan 链级 2/2 干净；-m32 freestanding 裸静态
harness 全量 KAT 12/12 匹配，无崩溃/挂起/越界。

**修复**（`kernel_v25/src/tls.c`）：`junk[16384]` → `static`；移除全部
`TLS:dbg` 临时标记。修复后 `tls_https_get` 帧 **18 288 → 1 920 B**。

详见 `offline/kat32/README.md`，回归脚本 `offline/kat32/run_kat32.sh`。

**待办**：重建测试 ISO 跑探针复核——正例 `TLS:chain ok anchor=CatOS Test Root
P384` + `[curl] OK`；负例 `TLS:cert hostname mismatch` + `[curl] FAIL rc=-9`。

## 待办（原始记录，已被上方结论取代）

- 定位第二次 P-384 验签在内核内冻结的根因（越界 / 栈 / 32 位代码生成）；
  修复后离线宿主 KAT 补一条真实链级 `-m32` 用例，再重建测试 ISO 跑探针。
- 探针期望：正例 `TLS:chain ok anchor=CatOS Test Root P384` + `[curl] OK`；
  负例 `TLS:cert hostname mismatch` + `[curl] FAIL rc=-9`。
- 定位完成后移除 `tls.c` 内所有 `TLS:dbg` 临时标记。

## 约束

跨夜闸门（22:00–06:00）：只本地改动 / 本地 commit / 本地门禁，**禁 push、禁
D:\CatOs 同步**。不引入 GPL/AGPL；CE ABI append-only；内核栈 8KiB。
