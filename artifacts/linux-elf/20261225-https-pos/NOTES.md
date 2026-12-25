# 2026-12-25 Links HTTPS / 内核 TLS（H1+H2）工作现场 NOTES

线：linux-elf-l3 · 分支 `feat/linux-elf-l3-1224` · 基线 HEAD `a09b840f`（含本线 `7fd35198`）
工作树：`/home/user/wt/linux-elf-l3`
归属边界：本代理只改 `tls.c / crypto.c / net.h / tls.h / tls_roots*.c/.h / tools/tls/*`；
**未改** `netstack.c / shell.c / extapp/curl.c`（b5-rem 所有）。

## 一句话结论
**HTTPS 未打通到实测**：内核 TLS 客户端代码（根表 + 真链锚点校验 + 响应层解码）已落地并通过
kernel 构建 / 宿主 crypto 自测 / 宿主固定点；但 QEMU 客态在到达 TLS ClientHello 之前就被
网络层挡住 —— 域名解析失败（rc=-2）、直连主机:8443 TCP 三次握手失败（rc=-3），
`TLS:chain ok anchor=` 与 reject 路径本轮**尚未在客态实测观察到**。根因在 netstack.c/net.c
（DNS 与 TCP connect，属 b5-rem），不在本代理的 TLS 代码。

## 本轮已落地（源码）
### H1 内置根表 + 真链校验
- `tools/tls/mk_roots.py`：PEM bundle → 可复跑/可审计的 C 根表（根 DER + subject-name SHA-256 + CN）。
- `kernel_v25/src/tls_roots.c` / `include/tls_roots.h`：**115 个根**，DER 共 **121,335 B（118.5 KiB）**，
  C 字面量源 755 KB；`tls_roots[]` / `tls_roots_n`。
- `tls_verify_peer`（tls.c:865）改为真链校验：
  1. 有效期：leaf + 所有中间 + 锚点根都在窗口内 → `TLS:cert expired/not-yet-valid`。
  2. 扩展策略：leaf 必须 CA:FALSE；EKU 存在须含 serverAuth；keyUsage 存在须含 digitalSignature；
     中间 CA 必须 CA:TRUE 且（KU 存在时）含 keyCertSign；CA 缺 EKU 视为不限 →
     `TLS:cert EKU/keyUsage/basicConstraints reject`。
  3. 链签名：逐段 `cert_signed_by(child, parent)` → `TLS:cert chain signature verify failed`。
  4. 锚点：顶证书 subject 名哈希命中根表 → 解析根 DER → 根在有效期 + CA:TRUE + 根公钥验顶证书签名；
     未命中 → `TLS:cert no trusted root anchor`。
  5. 主机名：SAN dNSName → CN，左标签通配（保持既有）→ `TLS:cert hostname mismatch`。
  6. 成功：`TLS:chain ok anchor=<CN>`。
- 扩展解析：BasicConstraints(cA)、keyUsage(digitalSignature/keyCertSign)、EKU(serverAuth)。
- 既有 SKE 签名校验逻辑保留未动。

### H2 响应层（tls.c）
- `Content-Length` 截断；`Transfer-Encoding: chunked` 解组（`http_dechunk`，自写，未动 netstack）；
  `Content-Encoding: gzip`（剥 10B 头 + 可选 FEXTRA/FNAME/FCOMMENT/FHCRC，去 8B 尾）/ `deflate`
  经 `dfl_inflate` 解码；请求头改 `Accept-Encoding: gzip, deflate`。
- 3xx：`tls_https_last_location()`（tls.c:1114）暴露 Location；3xx 仍返 `-4` 且 `*status_out=code`。
- 解码失败回退为原始截断 body（不丢响应）。

## 构建 / 自测（已过）
- `cd kernel_v25 && sh build.sh iso`：链接/布局 OK，`kernel.bin` = **3,186,020 B**（1556 扇区），
  `catos.iso` 13,953,024 B。根表增量约 118.5 KiB DER（rodata）。
- `tools/verify_bootstrap.sh --host`：CC2==CC3 固定点 PASS（宿主侧未回归）。
- crypto.c 宿主 `CRYPTO_SELFTEST`：sha256/sha512/aes/x25519/ed25519/hmac 全 PASS，0 failures。
- 注意：草稿期试过 SHA-384（sha512 worker + 独立 IV），KAT 不通过；**已移除** `crypto_sha384`
  与 IV，crypto.c 回到已测的 sha512-only，不留未验证的摘要原语。

## 实测证据（`artifacts/linux-elf/20261225-https-pos/`）
- `serial.log`：去噪后仅保留 curl/网络行（原始 600 KB 启动噪声已剔除，单文件 <100 KB）。
- `screen.txt`：客态屏幕快照（第二次：直连主机 8443 自签 s_server，rc=-3）。
- `neg.crt / neg.key`：本地 `openssl s_server` 自签测试证书（CN=10.0.2.2, IP SAN），供复测拒绝路径。
- 两次客态启动观察：
  1. `curl https://example.com/` → `[curl] FAIL rc=-2 scheme=https`（域名解析失败；
     DNS 服务器 10.0.2.3，本机 10.0.2.15，网关 10.0.2.2）。
  2. `curl https://10.0.2.2:8443/`（本机 openssl s_server 自签）→ `[curl] FAIL rc=-3 scheme=https`
     （TCP SYN 无回应，未到 TLS）。
- 未取得：`Example Domain` 页面、`TLS:chain ok anchor=`、任何 reject 串口行。

## 算法支持现状（如实，未假通过）
- 已支持：ECDSA P-256 SHA-256（uECC_verify）、RSA PKCS#1 v1.5 SHA-256、SHA-256、HMAC-SHA256、SHA-512。
- **未实现**：SHA-1、SHA-384、SHA-512 摘要参与 RSA 验签；RSA PKCS#1 v1.5 SHA-1/384/512；
  ECDSA SHA-384；**P-384 曲线**（uECC 不支持，需另加曲线）。
- 根证书若是 P-384 / Ed25519 / 其他非 P-256/RSA 密钥，`cert_parse_one` 失败 → 拒绝（不误信）。
- 网关切链（环境实测）：leaf EC P-256 ecdsa-with-SHA256 → 自签 CA "CN=alb-outbound-gateway CA"
  EC P-256 ecdsa-with-SHA256；落在已支持算法内。

## 父代理三问答复
### 1) /bin/curl.ce 走内核 http_get 的入口函数与行号
调用链（CE ABI → 内核）：
- `extapp/curl.c:37` `api->http_get(url, buf, ...)`
- `shell.c:4562` `net_http_get(arg, buf, ...)`（cmd_curl）
- `netstack.c:1390` `net_http_get` → `http_fetch`(:1361) → `http_fetch_once`(:1245)
- `netstack.c:1258` `tls_https_get(...)`（HTTPS 分支）
- TLS 客户端入口：**`tls_https_get`（tls.c:1246）**；对端校验调用点 `tls.c:1352` `tls_verify_peer`。
- 3xx Location 取用：`tls_https_last_location()`（tls.c:1114）；netstack 侧镜像 `net_http_last_location`。

### 2) 根锚点校验还缺什么
- 已有：内核 rodata 内置根存储（115 DER）；链到根的签名/有效期/CA:TRUE/主体名锚点比对。
- 仍缺：
  - 签名算法覆盖（见上“未实现”）：真实站点若出现 RSA-SHA1/SHA384/SHA512、ECDSA-SHA384、
    P-384，当前会验签失败而拒绝。
  - `pathLenConstraint` 未强制；IP SAN 匹配未做（仅 dNSName/CN）；OCSP/CRL 未做（本期不要求）。
  - 根存储为内存 rodata，无磁盘/Flash CA 存储、无运行时导入。
- 根解析失败（未知密钥类型）按拒绝处理，不假通过。

### 3) Links 重新带 TLS 构建所需库/工具是否在本机
- 宿主：OpenSSL 3.0.2 头 `/usr/include/openssl/ssl.h` 与 `libssl.a / libcrypto.a` **在位，但仅 x86_64**。
- Links 目标：i386 musl 静态 ELF；`tools/links/musl-i386-gcc` 工具链在位，但 **dpkg 无 i386/musl
  OpenSSL 静态库/头**。当前 `tools/links/build_links.sh` 配置为 **no SSL, no compression, no graphics**。
- 结论：本机**尚不能**直接产出带 TLS 的 i386-musl Links；需先自编译一份 i386/musl OpenSSL
  （或把内核侧最小 TLS 经 CE ABI 暴露给 Links）。缺：i386/musl openssl 静态库 + 对应头文件。

## 下一步清单（按依赖序）
1. **解锁网络（b5-rem，netstack.c/net.c）**：
   - `net_dns_lookup`（netstack.c:912）：UDP 53 到 10.0.2.3 的应答解析；确认 slirp DNS 转发是否回包。
   - `net_tcp_connect`（netstack.c:281）：SYN→SYN-ACK→ACK 路径；先确认能否连主机 10.0.2.2:8443。
2. 网络通后复跑 `tests/https_probe.py`（`HTTPS_URL` 环境变量可换目标）：
   - 正向：`curl https://example.com/` 期望串口 `TLS:chain ok anchor=` + 页面含 `Example Domain`。
   - 反向：`curl https://10.0.2.2:8443/`（自签）期望 `TLS:cert no trusted root anchor` 且 curl 非 0。
3. 补缺失签名算法（按真实链实际出现的优先级）：先 RSA PKCS#1 v1.5 SHA-256 已在，再补 SHA-384/512/1；
   ECDSA SHA-384；P-384 曲线按需另加。
4. `tls_https_get` 内同协议（https→https）跳转循环（≤5 跳、防环）；跨协议跳转仍由 netstack 处理。
5. 可选：IP SAN 匹配、`pathLenConstraint` 强制。

## 租约状态
- 本轮 QEMU 探测用毕即停；`qemu_lease.sh status` 当前属主记录为 `https-h3`（非本代理 owner 名），
  未由本代理 force 释放；留待 MainAgent 仲裁。本代理未绕过租约直启 QEMU。
