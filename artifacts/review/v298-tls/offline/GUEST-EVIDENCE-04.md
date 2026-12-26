# 04 档客态 TLS 取证记录（测试 ISO，夹具超时临时放宽后已回退）

> 测试构建注入第 116 测试根；发布构建不带该宏。夹具超时为取证临时放宽（serve_tls
> settimeout 8→120、run() 等待 16/12/12→120/100/100），取证后已 `git checkout`
> 回退，产品超时口径未改。

## 环境

- 测试 ISO：`CATOS_TLS_TEST_ROOT=…/chain sh build.sh iso`，`/tmp/catos-v298-testroot.iso`。
- 探针：`tests/v298_tls_chain_probe.py`，宿主 TLS 8171 ok / 8172 mismatch。
- 链夹具：P-384 secp384r1，ecdsa-with-SHA384，leaf CN/SAN=10.0.2.2，根 CN=CatOS Test Root P384。

## 结果（2026-12-27 04:05–04:08）

### 正例 8171（信任链通过）—— 信任结论 PASS

串口（`guest/ok-serial.txt`）：

```
TLS:rec msgs=1 port=8171 host=10.0.2.2   # ServerHello
TLS:rec msgs=1 port=8171 host=10.0.2.2   # Certificate
TLS:rec msgs=1 port=8171 host=10.0.2.2    # ServerKeyExchange
TLS:rec msgs=1 port=8171 host=10.0.2.2    # ServerHelloDone
TLS:chain ok anchor=CatOS Test Root P384
[curl] OK status=200 bytes=44 scheme=https trust=verified-root-anchor
TLS:wild status=200 bytes=44
```

- 锚点匹配通过（03 档 subj_hash 口径修复客态生效）；链签名验签通过；HTTP 200，
  正文 44B 收到（`P384-CHAIN-OK-PAGE` 整包）。
- 探针 A3“屏显正文”未命中：`curl -s` 是 silent 模式，正文不上屏（探针判据与
  `-s` 语义冲突），**非内核取页缺陷**；正文已在 `bytes=44` / `TLS:wild bytes=44` 印证。

### 负例 8172（SAN 不符拒绝）—— 信任结论 PASS

webdump 串口（`guest/mismatch-webdump-serial.txt`）：

```
TLS:cert hostname mismatch host=10.0.2.2
[curl] FAIL rc=-9 scheme=https follow=0
```

- 链 + 锚点先通过（同一张测试根签发），到 hostname 比对阶段拒绝，rc=-9（TLS
  certificate rejected）。curl 与 webdump 共用 `tls_https_get`，该拒绝路径即为共享路径。
- 探针 B（curl 8172）在 100s 等待窗口内未打印拒绝行：负例同样要跑 3 次 P-384
  验签（≈110s），受客态性能所限被窗口截断；拒绝结论已由 webdump 串口证实。
- C1 探针判据读屏显文本，而拒绝行进串口，属探针匹配口径缺口，非信任缺陷。

## 探针汇总 3/8 的归因

| 步 | 结果 | 归因 |
|---|---|---|
| A1 chain anchor ok | PASS | 信任链通过 |
| A2 curl OK https | PASS | TLS 握手 + 200 |
| A3 屏显正文 | FAIL | `curl -s` silent 不上屏，探针判据问题；正文 44B 已收到 |
| B1/B2/B3 负例拒绝 | FAIL | 100s 性能窗口截断；拒绝已由 C 串口证实 |
| B4 正文未渲染 | PASS | 负例正文未出 |
| C1 webdump 拒绝 | FAIL（判据） | 拒绝行进串口，探针读屏显；实际已 `hostname mismatch` + rc=-9 |

## 遗留

- **性能仍是客态主阻塞**：客态单次 P-384 验签 ≈36.5s，整条握手 3 次验签 ≈110s；
  负例在放宽到 100s 窗口内仍偏紧。优化方向见 `kat32/README.md` 待办。
- 探针后续可修：B/C 等待窗口按性能放宽（测试-only）；A3 与 C1 判据同时认串口与
  屏显；这些属探针夹具调整，不动产品口径。

---

## 04:26 perf 分支（Jacobian）客态复测 —— 夹具超时已回退原始值

> 分支 `feat/v298-p384-perf`（Jacobian 射影坐标，离线 kat32 全绿、宿主单次 8561→158.9ms）。
> 测试 ISO 用该分支模块重建；探针夹具为回退后的原始窗口（A 16s / B 12s / C 12s，
> serve_tls settimeout 8）。**未合 main、未 push。**

复测结果 **7/8 PASS**（A3 仍为 `curl -s` 不上屏的探针判据缺口，非缺陷）：

| 步 | 结果 | 串口/屏显 |
|---|---|---|
| A1 chain anchor ok | PASS | `TLS:chain ok anchor=CatOS Test Root P384` |
| A2 curl OK https | PASS | `[curl] OK status=200 bytes=44 scheme=https trust=verified-root-anchor` |
| A3 屏显正文 | FAIL（判据） | `curl -s` silent 不上屏；正文 44B 已由 A2 印证 |
| B1 serial hostname mismatch | PASS | `TLS:cert hostname mismatch host=10.0.2.2` |
| B2 curl FAIL rc=-9 | PASS | `[curl] FAIL rc=-9 scheme=https follow=0` |
| B3 screen (60) rejected | PASS | `curl: (60) TLS certificate rejected` |
| B4 正文未渲染 | PASS | 负例正文未出 |
| C1 webdump 拒绝 | PASS | `webdump: HTTPS fetch failed: (60) TLS certificate rejected` |

要点：
- 正例锚点 + 200/44B、负例 hostname mismatch + rc=-9 + 屏显 (60) 拒绝、webdump
  拒绝，全部在**原始 16/12/12s 窗口内**完成；04:05 基线里负例被 100s 性能窗口截断
  的 B1/B2/B3，本轮回放即过，客态性能阻塞已随分支解除。
- 串口未打印逐次验签 ms，客态单次耗时未在本轮量化；离线宿主 158.9ms、TCG ≈5.1×
  外推单次 ≈0.8s。精确客态计时待后续在 verify 路径加 ms 打点复测。
- 仍待：合入 main 前重建**发布** ISO 补跑 21 门 + install-boot finalize；本轮回测
  用的是测试根构建。

