# v298 链签名 P-384 验签冻结 — 排查与修复（离线）

## 现象

测试 ISO（`tests/v298_tls_chain_probe.py`，端口 8171）握手走到证书链
P-384 验签时内核冻结：

| 调用 | 公钥 | 摘要 | 签名 | 客态结果 |
|------|------|------|------|----------|
| SKE 验签（`leaf_verify_ske`） | leaf `ec_pub384` | SHA-256 32B | 104B | `rc=1` 通过 |
| 链签名验签（`cert_signed_by(leaf, root)`） | root `ec_pub384` | SHA-384 48B | 103B | 打印 `p384-verify entry siglen=103` 后冻结，无 `rc=`、无后续串口/GUI 帧停 |

## 排查结论

### 已排除：模块算法 / -m32 代码生成 / 数组边界

宿主无法链接运行 32 位进程（环境无 multilib / 32 位 libc 头），因此用
两种方式在宿主复现与压测：

1. **64 位 ASan + UBSan**（`san_main.c`，真实 root→leaf DER）：链级验签
   通过、篡改 r 被拒，无越界读/写、无未定义行为。
2. **-m32 freestanding 裸静态 harness**（`harness32_all.c` + `vectors_all.c`，
   自带 `_start` 与本地 stdint stub，`-nostdlib -static`，对齐主树 CFLAGS）：
   旧 KAT 全量 12 例（3 正例 SHA-384、1 正例 SHA-256、8 反例/畸形）在
   32 位代码生成下结果全部与期望一致（12/12），无崩溃、无挂起。

模块 `tls_p384.c` 与旧交付逐字节一致；其最深调用栈帧（-m32 `.su`）：
`tls_p384_ecdsa_verify` 1152B → `af_mul` 344B → `af_add` 576B →
`mod_inv` 344B，最深约 2.4 KiB。

### 根因：`tls_https_get` 栈上 16 KiB 临时数组撑爆 8 KiB 内核栈

`kernel_v25/src/tls.c` 应用数据接收循环里，`junk[16384]`（用于静默丢弃
握手 ticket 等 type=22 记录）是**局部栈数组**；同段对称的 `inner[16384]`、
`frag[16384]`、`resp[20480]`、`dchunk[24576]` 都已是 `static`，唯独
`junk` 漏标。

-m32 下该函数栈帧（`-fstack-usage`）：

- 修复前：**18 288 B**（编译器为 `junk` 生成逐页栈探针循环，下探
  16 384B），单帧即远超 8 KiB 内核栈（`task.c` `task_kstacks[][8192]`）。
- 链验签调用栈再叠加 P-384 模块最深约 2.4 KiB 帧，栈向下越界踩穿任务栈
  下方相邻 .bss；第二次（链签名）路径栈更深，破坏关键状态后内核冻结、
  不再返回。SKE 首次验签时尚未触达该越界区，故先通过。

> 历史背景：`junk[16384]` 自 2026-11-23 起就在栈上；P-256 时代验证走
> uECC（小帧），越界写入落在空闲 .bss 未踩关键数据。P-384 模块多出的
> ~2.4 KiB 帧把栈水位推过临界，暴露了这一既有缺陷。

## 修复

`kernel_v25/src/tls.c`：

- `junk[16384]` 改为 `static uint8_t junk[16384]`（与 `inner`/`frag` 同语义；
  TLS 串行单连接，无重入问题）。
- 一并移除定位期间插入的全部 `TLS:dbg …` 临时串口标记（保留既有的
  `TLS:cert …` 诊断输出）。

修复后 `tls_https_get` 栈帧 **18 288 B → 1 920 B**（-m32 `.su`）。
TLS 链验签主体栈深估算：`http_fetch` 1264 + `tls_https_get` 1920 +
`cert_signed_by` 112 + `verify_ecdsa_p384` 176 + 模块链 ≈ 2416 ≈ 5.9 KiB，
留在 8 KiB 内核栈内。

## 回归

```sh
sh artifacts/review/v298-tls/offline/kat32/run_kat32.sh
```

- 64 位 ASan/UBSan 链级：root→leaf 验签通过、篡改 r 拒绝，2/2。
- -m32 freestanding 全量 KAT：12/12 与期望一致。
- 模块 -m32 单 TU 编译：无错误（仅主树既有告警）。

## 剩余 / 待客态验证

- **锚点匹配口径已修（commit b66ff8af）**：`gen_test_chain.py` 原先按完整 Name
  TLV（含 0x30 tag+len）算 subj SHA-256，与内核 `name_extract` / `mk_roots` 的
  Name **content-only** 口径不一致，导致第 116 测试根 `no trusted root anchor`。
  生成器已剥掉外层 tag+长度，重生成链夹具与离线链向量；离线锚点哈希核对一致。
- **客态复核仍被 P-384 性能卡住（非挂起、非模块缺陷）**：客态 TCG 实测单次
  P-384 验签 SKE 36.45s、chain1 36.92s，两次累计 ≈73s，探针窗口仅 16s 必然超时。
  离线原生单次 6.73–8.16s，TCG 约 5.1×。模块阶段完整推进、公钥在曲线、r 求逆
  成功、两次均 rc=1。
- **性能优化待办**：
  1. ~~Jacobian 射影坐标~~ **已完成**（见上节，单次 8561ms→158.9ms）。
  2. 批量求逆（Montgomery trick）：若保留仿射，把多个点的求逆合并为一次求逆 +
     若干乘法。
  3. Montgomery 域乘法：`mul_mod` 当前 plain `bmul24 + rem_mod`，改 Montgomery
     形式可减少归约次数。
  4. 目标量级：宿主单次 <1s（**已达成**）、客态 TCG 单次数秒；同时复核射影坐标
     下最深栈帧仍 ≤8KiB（**已复核 ≈2.4KiB**）。
- digest TBS 切片口径（内核 `cert_parse_one` 与离线提取可能差 2–4 字节）以
  内核实际切片为准；离线链级向量仅用于边界/崩溃压测，不校验 digest 口径。

## 性能优化：Jacobian 射影标量乘（分支 `feat/v298-p384-perf`）

### 改造内容（`kernel_v25/src/tls_p384.c`）

标量乘由仿射坐标改为 Jacobian 射影坐标：

- 新增 `jpt` 射影点 `(X, Y, Z, inf)`；`jdbl`（射影倍点）、
  `jadd_mixed`（射影 + 仿射基点混合加）、`j_to_affine`（末尾一次回映）、
  `j_mul`（射影 double-and-add，结束才回映到仿射）。
- 倍点公式（a=−3）：`M=3XX−3Z1⁴`，`X3=M²−2S`，`Y3=M(S−X3)−8Y1⁴`，
  `Z3=2Y1Z1`。
- 混合加公式：`U2=x2Z1²`，`S2=y2Z1³`，`H=U2−X1`，`R=S2−Y1`，
  `X3=R²−HH(X1+U2)`，`Y3=R(X1HH−X3)−Y1H³`，`Z3=Z1H`。
- verify 路径：`T1=u1·G`、`T2=u2·P` 各走一次 `j_mul`，末尾一次
  仿射 `af_add(T1,T2)`。整条验签求逆次数从约 769 次降到 4 次
  （s 求逆 1 + 两次回映 2 + 最终仿射加 1）。
- 对外 API `tls_p384_ecdsa_verify` 签名/行为不变；`tls_p384.h` ABI 未改。

### 宿主单次验签耗时（同机 O1，best-of-3）

| 版本 | 单次验签 | 备注 |
|------|----------|------|
| 仿射（改造前，基线） | 8561 ms | 每个点加/倍点一次 Fermat 求逆 |
| Jacobian 射影（改造后） | **158.9 / 159.5 / 160.4 ms**（best 158.9 ms） | 求逆仅 4 次/验签，≈54× |

已达离线原生 <1s 量级目标；客态 TCG 耗时待重建 ISO 复核（射影乘法本身
省掉了绝大部分求逆，预期客态同步下降）。

### 栈帧复核（-m32 `-fstack-usage`）

最深帧：`tls_p384_ecdsa_verify` 1232 B → `j_mul` 1128 B（内含内联的
`jdbl.part.0` 720 B）；另一路径 `af_add` 384 B → `mod_inv` 344 B。
最深嵌套约 2.4 KiB，留在 8 KiB 内核栈硬限内（shell task0 32KiB 例外）。

### 回归

`sh artifacts/review/v298-tls/offline/kat32/run_kat32.sh` 全绿：

- 64 位 ASan/UBSan 真实 root→leaf DER：2/2（正例通过、篡改 r 拒绝）。
- 64 位内嵌真实链向量：正例 verify=1、篡改 r=0。
- -m32 freestanding 裸静态 harness：KAT 12/12 + 真实链全过。
- 模块单 TU -m32 编译 clean，无未用变量/告警。

### 未完成 / 可选后续

- 批量求逆（Montgomery trick）：当前最终仿射聚合与 s 求逆仍可后续合并。
- Montgomery 域乘法：`mul_mod` 仍为 plain `bmul24 + rem_mod`，归约次数
  可再降。
- Shamir 双标量乘（u1·G + u2·P 合并为一次扫描）可消掉最后一次仿射加。
- 客态 ISO 探针复核：本轮未重建 ISO；离线已绿，需在闸门外重建测试 ISO
  跑 `tests/v298_tls_chain_probe.py` 确认握手落进超时窗口。
