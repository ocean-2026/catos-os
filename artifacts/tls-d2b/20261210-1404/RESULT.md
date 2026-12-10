# TLS D2b/R4 进度与证据 — 20261210-1404

## 环境与分支
- 工作树：`/home/user/work/catos-tls`（`git worktree add` 自 `main`，分支 `feat/tls-d2b`，HEAD dbb4be4）
- 主线只读参考：`/home/user/work/catos-merge`（未改其文件）
- 宿主工具：gcc 11.4.0、python3 3.12、openssl 3.x、libcrypto 头文件在；QEMU 6.2.0 仅在拿到窗口后使用（本阶段未起虚机）
- 纪律：未 push；commit 信息前缀 `feat(tls):` / `fix(tls):`

## 开工前静态读码结论（全部为 NOT RUN，未在虚机/宿主跑过内核路径）

### 1. SNI（对应验收项 1）
- `kernel_v25/src/tls.c` 657–666 行：ClientHello 已写入 `server_name` 扩展（ext type 0x0000，host_name 类型 0，长度前缀 + host 字符串）。
- **待证**：该扩展是否真出现在线上字节流。当前仅有静态代码证据；真实抓包/`openssl s_server -servername` 侧判定需要 QEMU 窗口。宿主侧先做 CH 字节构造 harness 做离线解析证明。

### 2. 0xC02F AES-128-GCM（验收项 2）
- 现状：tls.c 内含 `gf_mul128 / ghash_blocks / gcm_tag / gcm_ctr`（189–260 行），记录层 `gcm_on` 分支在 295–314（发）、370–387（收）。
- 已知问题：
  - GCM 块原语 `aes_block` 复用 tiny-AES 的 **CBC 路径 + 零 IV** 来近似单次 ECB 加密（206–212 行），不是直连 ECB 块原语。
  - GHASH/AAD/显式 nonce/tag 校验的正确性**未用向量对过**。
- 待办：把 GCM 原语下沉到 `tls_aes.c`，直连 ECB 块；宿主侧对 OpenSSL/libcrypto 参考向量做 seal/open 往返与 tag 校验。

### 3. 证书链 + 主机名（验收项 3）
- 现状：`cert_parse_message` 只读第一张叶子，只抽 ECDSA P-256 公点（467–498 行）；RSA 叶子公钥**未解析**；`crypto.c` 内**无 RSA 模数指数运算**。
- SKE 签名：ECDSA 路径 `ske_verify_ecdsa` 验签失败仅 `TLS:warn` 并继续握手（755–758 行）；RSA 套件（0xC027/0xC02F）签名**根本未验**。
- 有效期、CN/SAN 主机名校验：**完全缺失**。

### 4. 自签 MITM 拒绝（验收项 4，硬验收）
- 现状：证书校验失败不会中止握手（warn-only），不满足硬验收。待证书路径落地后：任一校验失败 → 显式错误码 + 中止，不降级。

### 5. curl `-X/-d/-H/-o`（验收项 5）
- 现状：`shell.c cmd_curl`（4136 行）只把整串当 URL 传给 `net_http_get`；`netstack.c http_fetch_once` 固定 `GET`，无 method/body/额外 header/落盘参数。HTTPS 路径 `tls_https_get` 请求行同样固定 GET（tls.c 855 行）。

## 20261210-1410 进展：SNI 离线字节流证明（验收项 1，宿主侧）

### 做了什么
- 把 tls.c 内联的 ClientHello 字节构造抽成纯函数 `build_clienthello(host, crandom, out, max)`（无传输/RNG 依赖），握手路径改为调用它。
- 新增宿主单测 `tests/host/host_ch_test.c`：编入**真实** kernel `src/tls.c`，用固定 host=`example.com` + 确定性 random 构造 CH，逐扩展解析。

### 验的怎么验 / 原始输出
- 编译：`gcc -std=c11 -fno-builtin -Ikernel_v25/include -Ikernel_v25/src tests/host/host_ch_test.c crypto.c tls_aes.c uECC.c tiny-aes/aes.c -o /tmp/host_ch_test`（RC=0）。
- 运行日志：`artifacts/tls-d2b/20261210-1404/host_ch_test.log`，关键片段：
  ```
  extensions length: 113
    ext 0x000A len=4
    ext 0x000D len=42
    ext 0x0000 len=16
      SNI type=0 name_len=11 name="example.com"
      SNI raw hex: 000e00000b6578616d706c652e636f6d
  RESULT: PASS -- SNI present on the assembled ClientHello wire bytes
  ```
- 同次断言：0xC02F、0xC027 套件仍在通告列表；supported_groups、ALPN 在位。

### 结论
- **宿主离线判定：PASS**（组装出的 CH 字节流内含 server_name 扩展且主机名一致）。
- **NOT RUN（待 QEMU 窗口）**：客户机经 slirp 真发网络时，`openssl s_server -servername` 侧/抓包是否收到 SNI——这是线上判定，宿主 harness 不能替代。

## 20261210-1419 进展：GCM 记录层 / RSA 验签 / 证书链宿主对拍（验收项 2、3、4 离线部分）

### GCM（验收项 2）
- 改动：`tls_aes.c` 新增 `tls_gcm128_seal/open`（直连 ECB 块原语，GHASH + CTR，inc32(J0)=2 起算）；tls.c 的 GCM 发/收记录层切换到新 API，删除旧本地 CBC 近似实现。tiny-aes `aes.h` 把 `ECB` 从 0 改为 1。
- 对拍：`tests/host/host_gcm_test.c` 对 libcrypto `EVP_aes_128_gcm`：RFC5116 §4.1 空 PT/AAD KAT、随机向量密文+tag 双匹配、open 还原 PT、篡改 CT 拒绝、篡改 tag 拒绝——6 项全 PASS。
- 日志：`host_gcm_test.log`（`RESULT: PASS -- AES-128-GCM seal/open matches EVP, tamper rejected`）。
- **NOT RUN**：内核内 0xC02F 真实握手（需 QEMU 窗口）。

### RSA PKCS#1 v1.5 SHA256 验签（验收项 3 底层）
- 改动：`crypto.c` 新增 freestanding 2048 位 bignum（65 limbs）+ `crypto_rsa_pkcs1_sha256_verify`（PKCS#1 v1.5，SHA256 DigestInfo 前缀）。
- 对拍：`tests/host/host_rsa_test.c` 用 libcrypto 生成密钥/签名：有效签名通过、错摘要拒绝、篡改签名拒绝、他钥公钥拒绝——全 PASS。
- 日志：`host_rsa_test.log`（`RESULT: PASS -- RSA PKCS#1 v1.5 SHA256 verify matches libcrypto`）。

### 证书链 / 有效期 / CN-SAN / 自签拒绝（验收项 3、4 离线部分）
- 改动：tls.c 重写 X.509 解析（`tls_cert_t`：RSA n/e、EC 公点、DN 哈希、CN、SAN、有效期、TBS 原始字节、证书签名）；`cert_parse_message` 支持多张证书；`tls_verify_peer` 顺序：有效期 → 孤叶拒绝 → 逐级链签名 → 自签（issuer_hash==subj_hash）拒绝 → SAN 否则 CN 主机名匹配（左标签 `*` 通配、大小写不敏感）。握手流程：Certificate 解析失败 / SKE 签名失败 / 链校验失败均返回 `-8`（不再 warn-only）。
- 向量：`tests/host/gen_cert_vectors.py` 生成 RSA-2048 链到 `/tmp/catos_tls_vec/`：`ca.der`、`leaf_good.der`（SAN=example.com）、`leaf_mismatch.der`（SAN=other.example）、`leaf_exp.der`（2000–2005 过期）、`leaf_self.der`（孤叶自签）。
- 对拍：`tests/host/host_cert_test.c` 编入真实 tls.c，按 TLS Certificate 消息成帧后调 `cert_parse_message` + `tls_verify_peer`，rtc 桩固定 2026-12-10：
  | 用例 | 期望 | 实际 |
  |---|---|---|
  | CA 签发、主机名匹配 | 0 信任 | PASS 0 |
  | 孤叶自签 | -1 拒绝 | PASS -1 |
  | 主机名不匹配 | -1 拒绝 | PASS -1 |
  | 证书过期 | -1 拒绝 | PASS -1 |
  | 好链错主机 | -1 拒绝 | PASS -1 |
- 日志：`host_cert_test.log`（`RESULT: PASS -- chain/hostname/self-signed/validity verdicts match`）。
- 修过的解析缺陷（均由宿主对拍暴露并修复）：UTCTime/GeneralizedTime 长度分界；SPKI 跳过 NULL 参数；TBS 签名摘要须覆盖含 tag+length 的整段 DER（此前只哈希内容）；模数 start-aligned 存储 + 验签前补 256 宽；SAN OID 为 2.5.29.17（`55 1d 11`）；兼容编码器对 `{OID, value}` 的嵌套 SEQUENCE 包裹；subject CN 与 issuer CN 分离。
- **NOT RUN**：内核线上证书路径（自签 MITM 中间人服务端探针、真实链握手）需 QEMU 窗口；当前拒绝路径为宿主 shim 验证，不等同实机判定。

## 20261210-1435 收尾：错误码与头文件注释

- 证书/信任拒绝返回码定为 **`-9`**（避开 netstack 既有 `-8`=redirect loop 的语义冲突）；tls.c 三处信任失败（Certificate 解析、SKE 验签、`tls_verify_peer`）均返回 `-9`，shell.c 错误码说明补充 `9=certificate/trust`。
- `include/tls.h` 顶部安全注释已更新：记录支持的 CBC/GCM 套件、链校验/主机名/SKE 验签行为与 `-9` 中止语义（旧注释「NO chain/hostname verification」已移除）。
- 宿主回归：ch / gcm / rsa / cert 四个 harness 全部 PASS；证书向量由 `gen_cert_vectors.py` 可再生成（/tmp 可能被清，不在则重跑）。
- 提交：`feat/tls-d2b` 分支 `cf1674b`（未 push；按纪律门禁另排窗口）。

## 未完成 / 下一步

### Task 5：curl `-X/-d/-H/-o`（未动工，待窗口前先写码）
计划贯通路径（现有 3 参 `net_http_get(url,out,max)` 保留为传 NULL opt 的包装，避免打断 task.c/browser.c/下载器）：
- 新增请求选项结构（method / body / 额外 header 行），贯穿 `shell.c cmd_curl` → `net_http_get` → `http_fetch` → `http_fetch_once` → `tls_https_get`。
- `cmd_curl` 解析 `-X <METHOD>`、`-d <data>`、`-H <header>`、`-o <file>`；其余位置参数为 URL；成功后按 `-o` 用内核文件写接口落盘（需先核对 shell.c 现有文件写 API）。
- 明文 HTTP 请求构造（netstack.c 1239–1260）与 TLS 请求构造（tls.c 1172–1181）都改用 opt：请求行 method、有 body 时带 `Content-Length` + body、追加额外 header；HTTPS 路径必须同样生效。
- 注意：`-d` 时默认 method 应为 POST；无 body 保持 GET。

### 已核对/已关闭
- netstack/shell 信任拒绝映射：已用 `-9`（见上节），旧 `-8` 仍为 redirect loop；`tls.h` 旧注释已更新。

### 需窗口真跑（当前全部 NOT RUN，不得写成 PASS）
1. slirp 线上 SNI 侧判定（`openssl s_server -servername` / 抓包）；
2. 0xC02F AES-128-GCM 真实握手；
3. 自签 MITM 服务端探针：客户端显式报错中止、不降级继续（硬验收）；
4. curl `-X/-d/-H/-o` 实机判定（含 HTTPS 与 `-o` 落盘）；
5. 最终「构建 + `check_link_layout.py --strict` RC=0 + `gate_all.sh` 全量 14 门（不许 `--subset`）」。
