# Handoff — CatOS v2.93.0 收口 → 下一阶段：HTTPS 完整化（最高优先级）

> 交接时点：2026-12-25 18:00（vm 环境）。v2.93.0 已发布（ISO 冻结），收尾 6 项中 5 项完成/1 项定位固化；
> **新增最高优先级要求（用户 2026-12-25 指令）：内置 `curl` HTTPS 完整可用 + `webdump https://` 可用，不接受 `trust=chain-hostname-noroot` 半成品**。
> 本文件给出已交付基线、已完成项、HTTPS 方案/卡点/里程碑、下一条命令与禁 add 清单。

## 1. 已交付基线（不可覆盖）

- 仓库 `/home/user/Doubao/chats/38453665424926722/CatOs`（origin `https://github.com/ocean-2026/catos-os.git`）。
- 集成 worktree `/home/user/wt/integ`（分支 `integ/v2.93-1225`），当前 HEAD `aea6c4d2`（已 push 到 `origin/main`；其后另有本交接文档的提交）。
- **v2.93.0 ISO（冻结）**：`/home/user/wt/catos-v2.93.0.iso`、`CatOs/catos-v2.93.0.iso`、`CatOs/kernel_v25/catos-v2.93.0.iso`、`D:\CatOs\catos-v2.93.0.iso`
  13,807,616 B，sha256 `f1f601118a94234ebd4e6f569de824ca02ec32522890828d81efbc4a56f97f20`。
- `D:\CatOs`（Windows 环境「杨氏」`client:582478:2314927965500187`）：`main` 已 `--ff-only` 至 `941597de`（v2.93.0 代码），ISO 已放入根目录并核对哈希一致。
  本轮之后 `origin/main` 又前进到 `aea6c4d2`（仅源码/文档/证据，**未重建 ISO**）；下次切 Windows 时再 `git fetch && git merge --ff-only origin/main`。
- 子代理：B5=`s_0002bR2bToT`、linux-elf-l3=`s_0002bR2bXDo`、L3 自举=`s_0002bR2bi3a`、links-port=`s_0002bR2bxdx`（均 idle-resumable，可 send_message 唤醒）；QEMU 租约当前 FREE。
- cron 已删除，无需再巡检。

## 2. 本轮（continue）完成项

| 项 | 状态 | 证据 |
|---|---|---|
| ① Links `-dump http://` | **未通，根因定位收敛**（fd 表/dup 模型；见 §4） | `artifacts/linux-elf/20261225-links-http/NOTES.md` |
| ② B5 剩余结构体 | `f().i.u` 深层链 **PASS**（397/397，宿主固定点 256,496 B md5 `e5d2d112f775e6b440773a8c39ccfbdc`）；`struct S a=b;`/`q=f()` 本地初始化退化根因已固化（禁接）；`r=q=p` 链根因已明确（外层 bare 分支误判内层 lhs） | `kernel_v25/extapp/cc.c` commit `9a9c4a86`；`docs/developer/92-经验与判例/CatOS-内核问题清单.md` #23 |
| ③ 客态双探针（v2.93.0 ISO） | `verify_bootstrap` 客态 PASS（CC2==CC3 256,248 B md5 `8861e5b0…`，与宿主一致）；`l3_ldce_guest_probe` ALL PASS（`multi-module link OK`，三段 exit 0） | `artifacts/review/v293-integ/guest-fixedpoint/summary.txt`、`artifacts/l3/20261225-selfhost/guest/` |
| ④ 问题清单/交接 | 根 `CatOS-内核问题清单.md` 已追加 v2.93.0 收尾段 + v2.93.x 未决段；本文件 | 本文件 |
| ⑤ D:\CatOs 同步 | **完成**（main=941597de，ISO 13807616 B，sha256 一致） | Windows 实测 `Get-FileHash` |
| ⑥ push/证据 | `origin/main` = `aea6c4d2`（`46d3524b`→`15ec80ae`→`aea6c4d2`）；主机侧 `verify_bootstrap --host` PASS + conformance 397/397 PASS 在集成树复跑通过 | `/tmp/integ-host-fp.log` / `tests/cc_conformance/results.md` |

## 3. 最高优先级：HTTPS 完整化（方案 / 卡点 / 里程碑）

### 3.1 现状代码盘点（已核实）
- 入口链：`shell.c:4562 cmd_curl` → `netstack.c:1390 net_http_get` → `http_fetch` → `tls.c:987 tls_https_get` → `tls.c:785 tls_verify_peer`。
- `tls.c`（1236 行）已有：ECDHE secp256r1；AES-128-CBC/HMAC-SHA256、AES-128-GCM、ChaCha20-Poly1305；X.509 解析；有效期；相邻链签名（RSA-SHA256 `cert_signed_by` tls.c:717；ECDSA-P256 724/734）；主机名匹配；自签/孤叶拒绝。
- `crypto.c:847` 已有 RSA PKCS#1 v1.5 SHA-256 verify（2048-bit bignum；`rsa_bn_*` 自实现）。
- `inflate.c` 已有 RFC1950/1951 zlib/deflate 解压 `dfl_inflate()`（PNG 路径在用）。
- `extapp/curl.c` 仅 50 行：调 `api->http_get(url, buf, sizeof(buf))`，buf 仅 1024 B，**无落盘/无重定向/无头解析**；`run /bin/curl.ce URL > file` 的输出由 shell 重定向决定（需核实 shell 重定向是否走 api）。
- Links：`tools/links/build_links.sh:84` 为 `--without-ssl --without-zlib --without-bzip2`；musl-i386 工具链在 `tools/links/musl-i386-gcc`（依赖 `third_party/musl-i386`）；宿主有 openssl 3.0.2 + libssl-dev（x86_64，**无 i386 静态 libssl**）。

### 3.2 缺口清单（按里程碑）
- **H1 根锚点验证（内核 tls.c）**：① 内置根 CA 表（当前 `certs[]` 只装对端链，孤叶直接 untrusted tls.c:794-797）；② 链顶 CA 与根锚点比对（根 SPKI 指纹/公钥验签到根）；③ 签名算法：补 RSA-SHA1、ECDSA P-384/SHA-384（Mozilla 根里仍有 RSA-SHA1 签的中间证书）；④ EKU serverAuth / keyUsage / BasicConstraints CA 校验；⑤ SAN dNSName + IP SAN（确认 `host_matches_leaf` 对 SAN 支持）。
- **H2 HTTP 响应层（netstack.c/http_fetch）**：chunked Transfer-Encoding 解组；Content-Encoding gzip/deflate（复用 `inflate.c`）；301/302/303/307/308 重定向（相对 Location `/x`、`//host/x`、`../`；http↔https 切换；循环上限 5）；`Content-Length` 与连接关闭两种结束条件；响应体上限与流式落盘。
- **H3 curl CLI（extapp/curl.c + shell）**：`curl [-L] [-s] [-o FILE] URL`，stdout 输出 body，`> file` 落盘；失败非 0 退出并打印 `curl: (60) TLS ...` 等错误；`-L` 跟随重定向。QEMU e1000+slirp 实测：`example.com`、gzip/chunked 站点（baidu / httpbin / cloudflare 端点）、自签/错主机名站点必须拒绝；`curl https://… > file` 落盘字节与宿主 curl 对比 hash。
- **H4 Links HTTPS / webdump**：架构取舍二选一（见 §3.3）。

### 3.3 卡点与取舍
- **Links 重建带 TLS**：musl-i386 无现成 libssl；需为 musl-i386 交叉编译 OpenSSL（`./Configure linux-386 no-shared no-dso no-tests` + `CC=tools/links/musl-i386-gcc`，耗时数分钟；静态 libcrypto+libssl ~3–4 MB → links-musl.elf 体积从 ~1.5 MB 涨到 ~5 MB，需确认 CatOS ELF 加载器/内存/`/bin` 镜像上限可承受；OpenSSL 3 对内核 syscall 面要求高：需 `getrandom`/`/dev/urandom`、`futex`、`mmap` 匿名、`mprotect` 等）。
  → **推荐先做替代路径（可落地）**：`webdump https://…` 与 Links 的 HTTPS 取页走**内核已补完整的 TLS 抓取**（`net_http_get` 落盘到 `/TMP/WEB.HTML` 或 `/DEV/SHM` 再交给 `links-musl.elf -dump file:///…`，或给 links 的 `file://` 路径喂本地文件）；HTTP 仍走 Links 自身 socket。明确写进规格：Links 自身未带 SSL 后端，HTTPS 由 shell 内置 webdump 走内核 TLS。
  → 若 OpenSSL-musl 交叉构建可行且体积可承受，再升级为 Links 原生 TLS（`--with-ssl`），并用 `-dump https://…` 直连复测。
- **H1 根 CA 体积**：Mozilla 根 ~140 个；全 DER 根表 ~150–200 KB（可裁剪为：subject+SPKI 公钥+有效期，或只存能验签的最小字段）；kernel.bin 现 3,041,164 B（v2.93.0），加 200 KB 可接受；需确认 CE 镜像/内核堆预算不受影响。
- **H2 的 gzip 需确认 inflate.c 的 gzip 头（RFC1952，10 字节头 + CRC32）是否支持**；`dfl_inflate` 是 zlib 封装（ADLER32），gzip 头需要额外解包层。
- **测试环境**：QEMU e1000 + slirp（`-netdev user` + `-device e1000`）；需确认 slirp 能访问外网 HTTPS（`-net user` 默认允许 443 出站）。

### 3.4 可验证中间里程碑（每步都有可跑探针）
1. **H1-a**：`tools/tls/build_roots.py` 生成 `kernel_v25/src/tls_roots_data.c`（根表 + 数量串口打印 `TLS:roots=N`），构建通过、不影响固定点（cc 不重编）。
2. **H1-b**：`tls_verify_peer` 接根锚点：`curl https://example.com` 在 QEMU 输出 `TLS:chain ok anchor=<root>` 且 HTTP 200；自签/错主机名站点串口明确 `TLS:cert ... rejected` 且 curl 非 0。
3. **H1-c**：补 RSA-SHA1 / ECDSA P-384 / SHA-384；实测能链到 Google/Cloudflare 类站点（根/中间用 P-384 或 SHA-384）。
4. **H2-a**：chunked 解组 + gzip 解压单测（宿主 sim 或 QEMU 内 `curl -s https://<gzip站点>` 字节与宿主一致）。
5. **H2-b**：重定向 http→https→http（相对 Location）实测，`-L` 生效、循环上限触发报错。
6. **H3**：`curl https://example.com > /TMP/X.HTML` 落盘，`ls -l` + 头部/尾部哈希与宿主一致；错误站点非 0 退出。
7. **H4**：`webdump https://example.com` 屏幕出页面文本、exit 0；不可信站点返回错误不误报成功。
8. **集成**：重建 ISO（新版本号，建议 **v2.94.0**，因为 v2.93.0 ISO 已冻结交付），在最终 ISO 上重跑：`verify_bootstrap --host/--iso`（客态固定点）、`l3_ldce_guest_probe`、linux_elf hello/file/sys、links ET_EXEC/PIE 本地 dump、`curl https`、`webdump https`、Links HTTP/HTTPS；证据入 `artifacts/review/v294-https/`。

## 4. Links HTTP 未通（转入 HTTPS 工作前的独立阻塞项）
- 现场：`artifacts/linux-elf/20261225-links-http/NOTES.md`（本轮回滚调试打印、剔除 42 万行 serial 后重写）。
- 已成立：DHCP 正常；`connect` `cr=0`（ESTABLISHED）；`getsockopt(SO_ERROR)` 写回 0/4；`select(142)` `ready=1 act=1 rx=0`；`clock_gettime` 正常。
- 根因（最可能）：fd 表生命周期/dup 模型未独立跟踪；read 回调派发到 fd7（内核空槽→`-EAGAIN`），TCP socket 在 fd5 但写回调未进派发集合，`sendto/write` 计数=0；`dup(41)/dup2(63)` 未实现。
- 下一步：`task.c` 补独立 fd 表 + `dup/dup2`；核对 Links `socket_and_bind`/`make_connection` 是否对 socket 保留第二 fd。

## 5. 下一条命令
```
cd /home/user/wt/integ && export PATH=/home/user/bin:$PATH
sh tools/qemu_lease.sh acquire integ 20
# H1-a: 生成根表 → 接 tls_verify_peer → （内核 tls.c 改后）构建新 ISO：
cd kernel_v25 && sh build.sh iso
```
（注意：`kernel_v25/src/tls.c` 改动不会影响 cc 固定点；只有 `extapp/cc.c` 改动才需要重跑 `verify_bootstrap --host`。）

## 6. 禁 add / 清理提示
- 勿 `git add -A`；串口原始日志 >100 KB 先截断/去噪再入库；`tests/l3_ldce_disk.img` 已被 `.gitignore`。
- 主工作树 `CatOs/artifacts/pf-repro-*`（45 个未跟踪旧目录）未处理，勿误提交。
- 证据目录名避免含 `-fp`（`.gitignore` 的 `artifacts/**/*-fp*/` 会忽略）——本轮已用 `guest-fixedpoint`。