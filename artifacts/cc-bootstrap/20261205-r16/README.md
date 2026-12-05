# R16 备料（2026-12-05 夜，零 QEMU）

## 已落改动（feat/cc-bootstrap，未 push、未过 14 门）
1. **P0** `kernel_v25/src/task.c:2134`：`sizeof(wbuf)`（指针 = 4）→ `sizeof(e3_fw_buf[0])`（=4096）。
   → 16 KiB 的 `file_write` 从此切成 4 段而不是 4,096 段。
2. `kernel_v25/extapp/cc.c`：
   - `ob8()` 静默丢弃 → `g_ob_ovf` 溢出标志 + `save_image` 开头显式报错退出（不再产出"合法但半截"的镜像）；
   - `TOK_MAX/TOK_HEAP` 28,000 → 28,500（新增代码把源推到 27,946 tokens，逼近 28,000 上限；九项 1,358,304 ≤ 1,371,104，slack 12,800）；
   - 落盘高度校验放在宿主侧（`ce_diff.py` 比 header `image_size` 与真实体长），cc 侧不调 `fsize`——宿主 build 的 api 表 slot 24 未必存在，直接调会段错误（本轮实测踩到，已回退该写法）。

## 构建与自检（宿主，无 QEMU）
- `sh kernel_v25/build.sh` → rc=0，`catos.iso` 12,566,528 B
- `check_link_layout.py --strict` → **RC=0**（两条 arena 警告为既有）
- `sh tests/cc_self_probe.sh` → **probe_rc=0**，`133,709 B / 27,946 tokens / code 118,923 / data 88,154 / image 207,101 B`
- `kernel.bin` sha256 `84e35eed59aa2b26528bf9b3c95eeaa6fa317d402237aa6ce7f39fe9bf87e14a`

## 打点补丁（窗口一到直接 apply）
- `patches/002-sys-file-write-trace.patch`：`SYS_FILE_WRITE` 入口打 `E a2/sz/m`、出口打 `X rc/landed/t(ms)`
- 应用：`git apply artifacts/cc-bootstrap/20261205-r16/patches/002-sys-file-write-trace.patch && sh kernel_v25/build.sh`
- 还原：`git checkout -- kernel_v25/src/task.c` **注意**：这会连 P0 一起退掉，还原请用
  `git checkout -- kernel_v25/src/task.c && git apply patches/000-p0-only.patch`（P0-only 补丁见下）
- `patches/001-p0-sizeof-wbuf.patch`：P0 单行补丁（用于"只回退打点、保留 P0"）

## 窗口到手后的执行顺序
1. apply 002 → build → 跑一次 stage1-only，抓串口：**第 7 块有没有 `E` 行**
2. 按 §18.19 的判据表判读（无 E=guest 侧；有 E 无 X=内核卡住；rc<0=拒绝；rc=0 但落盘短=短写）
3. revert 002（保留 P0）→ `--strict` + **全量 14 门**
4. 门禁绿后跑 `verify_bootstrap.sh --determinism` → `verify_bootstrap.sh`（cc2 vs cc3）
