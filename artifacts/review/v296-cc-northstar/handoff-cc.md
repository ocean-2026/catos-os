# v2.96 cc → Northstar 路线交接说明

- 交接日期：2026-12-26
- 分支：`exp/cc-chrome`（worktree `/home/user/wt/cc-chrome`，基线 `15678ed7` v2.95.0；本轮本地 commit 见 `git log -1` on `exp/cc-chrome`）
- 未触碰：`/home/user/wt/integ`；未 push 任何 main 分支
- 北极星口径：**本轮不宣称 cc 已能编译 Northstar**；只交付依赖清单、首版阻塞点、两个可运行最小证据。

## 1. 本轮完成项

1. 调研 Northstar（github.com/nordstjernen-web/northstar-web-browser）：克隆只读镜像到 `_northstar_src/`，核对 `meson.build`、`docs/Dependencies.md`、`docs/building.md`，整理必需/可选系统库、内嵌子项目引脚、C 标准与平台口径。确认 Northstar 树内 **无 Rust 解析器**（Rust 在旗舰 Nordstjernen / Southstar）；HTML 解析走 lexbor(C)，JS 走 QuickJS(C)。
2. 用宿主 cc 对 8 个代表性 Northstar `.c` 做逐字编译，全部卡在预处理头文件层（`matrix.log`）；bisection 定位到两个语言/语义阻塞。
3. 修掉两个挡住 lifted 模块的 cc 缺口（G-CAST-1 cast 类型、G-CONST-1 指针形参 const），改动在 `kernel_v25/extapp/cc.c`。
4. 剥离 GLib lifted 一个 Northstar 纯日期/解析模块（源自 `src/datetime.c`），编译并在 ce_sim 跑通，参考值独立对拍。
5. 回归门禁：conformance 401/401 FAIL=0；宿主 cc 自解析通过。
6. 保留并刷新上一轮 P1 证据（`probe_p1.c`，rc=89）。

## 2. 结论与 PASS/FAIL

| 项 | 结果 | 证据 |
|---|---|---|
| P1 样例（既有标准头真实 C 程序） | **PASS** rc=89，`RESULT.DAT=sum=62 best=27` | `probe/out/sim.log`、`probe/out/RESULT.DAT` |
| Northstar lifted 日期/解析模块（上一版） | **PASS** rc=91，`RESULT.DAT=d2=20813 ms=45045500` | `northstar/out/sim.log`、`northstar/out/RESULT.DAT` |
| **Tier-0 逐字 `datetime.c`（+`.h`）** | **PASS** rc=91，`RESULT.DAT=d2=20813 ms=45045500`（21 B） | `tier0/out/tier0.log`、`tier0/out/tier0.ce`、`tier0/out/RESULT.DAT`；逐字源 `tier0/src/datetime.c`、`datetime.h`（diff 与镜像一致）；驱动 `tier0/src/tier0_main.c`；脚本 `scripts/run_tier0.sh` |
| 其余 7 个逐字 Northstar 源文件编译 | **FAIL**（预处理：include not found，GLib/标准头缺失） | `northstar/verbatim/matrix.log` |
| conformance 全量回归 | **PASS** 406 例，404 PASS / 2 FAIL（405 指定初始化器、406 复合字面量跟踪项）；既有 401 基线不回退 | `tests/cc_conformance/results.md`、`baseline/results.md` |
| 宿主 cc 自解析 | **PASS** rc=0 | `cc_self_probe.sh` 输出 |

## 3. 阻塞点（第一批，详见 gap-report §4）

- **B1 GLib 类型层**（最高层硬阻塞）：`gboolean/gsize/gunichar/…`、`GList/GHashTable/GString`、`g_ascii_*`、`g_unichar_type`、`G_BEGIN_DECLS/TRUE/FALSE`，cc 无垫片。
- **B2 未映射标准头**：`string.h`(87)、`stdlib.h`(13)、`stdio.h`(12)、`math.h`(33)、`errno.h`、`time.h`、`unistd.h`、`fcntl.h`、`wchar.h`、`signal.h` 等。
- **B3 POSIX/平台头**：`sys/mman|socket|stat|prctl|random`、`pthread.h`、`seccomp.h`、Windows/macOS 专有权。
- **B4 链接期第三方库**：GTK4/GLib/GIO/Cairo/HarfBuzz/FriBidi/fontconfig/FreeType/crypto/curl/psl/SQLite/zlib/seccomp/SDL3/GStreamer；子项目 lexbor c7d7c4a、QuickJS 6daaa0f、Wuffs 0.4.0-alpha.13、WAMR 2.4.6、pl_mpeg、web-text-lib。
- **未修语言缺口**：G-DI-1 指定初始化器、G-CL-1 复合字面量（FAIL 跟踪用例 405/406）；G-FP-1 变量下标 `fa[i](...)` 仍未通（常量下标已通）；`static inline/restrict/VLA/跨 TU/字面量拼接` 待核。
- **已修（v2.97）**：G-PP-1 跳过分支宏污染、G-VA-1 变参 `%s` 后 int 槽错位；新增 `string.h/stdlib.h/stdio.h` 最小映射 + glib-lite v1 头。

## 4. 本轮 cc 改动（`kernel_v25/extapp/cc.c`）

- G-CAST-1：cast 类型识别补入 `long/long long/short/signed` 及尾随宽度词。注意：`long long` 64 位 cast 截宽本轮未做运行验证。
- G-CONST-1：函数指针形参登记按 `ptr ? 0 : pconst` 丢弃对象 const，对齐局部/全局口径。
- **v2.97**：G-PP-1 `pp_process()` define/undef 门控 `pp_cond_skip()`；G-VA-1 va_arg 指针槽步进取 `aptr ? 4 : asz`。
- **v2.97 新增头/垫片**：`include/cc_std/string.h`、`stdlib.h`、`stdio.h`、`glib.h`（glib-lite v1）。

## 5. 复现命令

```sh
cd /home/user/wt/cc-chrome
sh artifacts/review/v296-cc-northstar/scripts/run_probe.sh
# 期望末尾：VERDICT PASS: P1 rc=89, northstar lifted module rc=91

# Tier-0 逐字 datetime.c（v2.97 新增）
sh artifacts/review/v296-cc-northstar/scripts/run_tier0.sh
# 期望末尾：TIER0 PASS: rc=91，RESULT.DAT=d2=20813 ms=45045500

# 全量 conformance（可选）
python3 tests/cc_conformance/run.py
# 期望：cases=406 PASS=404 FAIL=2（405/406 为跟踪项）

# 宿主 cc 自解析（可选）
bash tests/cc_self_probe.sh
```

## 6. 下一步（优先级）

1. 修 G-DI-1（指定初始化器 `.a = v` / `[k]=v`）、G-CL-1（复合字面量），补 conformance 后把 405/406 转 PASS；先补 `sizeof` 表达式与 `struct T *` 声明符类型，glib-lite 才能加 GString/GPtrArray 容器。
2. 打通 G-FP-1 变量下标 `fa[i](...)`：gen_lvalue 索引链结束后尾随 `(` 调度 `FF D0 call eax`（复用现有 push_args）。
3. 下一个逐字/lifted 对拍候选：`media_types.c` 类型表 或 `download_name.c` 文件名清洗；按其实际 GLib/标准头使用面扩展 glib-lite 与标准头。
4. 单独评估 lexbor / QuickJS 子项目可达性，出子报告（不进本分支编译证据）。

## 7. 提交边界

- 纳入本 commit：`kernel_v25/extapp/cc.c`、`tests/cc_conformance/results.md`、`history.md`、`experience.md`、`CatOS-内核问题清单.md`、`artifacts/review/v296-cc-northstar/`（文档/源码/脚本/日志/`.dat` 产物 + 两个探针的 `.ce` 证据镜像，仓库惯例）。
- **不纳入**：`artifacts/review/_northstar_src/`（19 MiB 只读克隆，含嵌套 `.git`）、`artifacts/review/v296-cc-chrome/`（上一版 Chrome 口径交付物，属另一轮）、宿主 `cc_host` 二进制（可由 `run_probe.sh` 重生）。
