# 自举/编译器并行线 第一刀 — 工作日志（2026-12-05）

- 分支：`feat/cc-bootstrap`
- 工作树：`/home/user/work/catos-cc-boot`（独立 worktree，未碰主工作树
  `/home/user/work/catos-os`，未切 main，未 push）
- 隔离声明：本轮**全程宿主层**——未起 QEMU、未跑 14 门、未 `sh build.sh`、
  未重打 ISO；QEMU 编排只在 `verify_bootstrap.sh --dry-run` 下打印命令。
- 主线情境：主线 organizer 正在跑 14 门（QEMU 单实例独占，pid 21018），
  本轮未占用虚拟机。

## 1. 时间记录

| 项 | 值 |
|----|----|
| 起点 | 2026-12-05 07:54:27 CST（UTC+8） |
| 终点 | 2026-12-05 08:07:39 CST（UTC+8） |
| 墙钟用时 | 约 13 分 12 秒（90 分钟时间盒内，未到点） |
| 提交 | 分支 `feat/cc-bootstrap`（commit hash 见 `git log -1`，未 push；本 LOG 不写死 hash 避免 amend 漂移） |
| 分项估时（阶段级，非秒表） | 见下 |

| 阶段 | 估时（分钟） | 产出 |
|------|---------------|------|
| 环境隔离 + 读参考（cc.c / host_shim.c / build_ce.sh / §18） | 3.0 | 工作树、事实锚点 |
| B2 固定点脚本 `tools/verify_bootstrap.sh` | 2.0 | 脚本 + dry-run/比对/退出码自测 |
| `include/cc_std/` 9 头 + c89 自检 | 2.5 | 9 头 + `tools/check_cc_std.sh` |
| `tests/cc_conformance/` 套件骨架 + 65 例 + 实跑 | 3.0 | run.py / gen_cases.py / cases/ / README / results.md |
| 三份设计/差距文档 | 3.0 | 实现定义行为 / L3 方案 / 语言面差距矩阵 |
| 证据归档 + 提交 | 1.0 | 本 LOG + commit |

## 2. 交付物清单（绝对路径）

1. `/home/user/work/catos-cc-boot/tools/verify_bootstrap.sh`
2. `/home/user/work/catos-cc-boot/tests/cc_conformance/run.py`
3. `/home/user/work/catos-cc-boot/tests/cc_conformance/gen_cases.py`
4. `/home/user/work/catos-cc-boot/tests/cc_conformance/cases/`（65 个 `.c`）
5. `/home/user/work/catos-cc-boot/tests/cc_conformance/README.md`
6. `/home/user/work/catos-cc-boot/tests/cc_conformance/results.md`（实跑结果表）
7. `/home/user/work/catos-cc-boot/include/cc_std/`（9 个头）
8. `/home/user/work/catos-cc-boot/tools/check_cc_std.sh`
9. `/home/user/work/catos-cc-boot/docs/developer/93-设计规格/kernel/cc-实现定义行为.md`
10. `/home/user/work/catos-cc-boot/docs/developer/93-设计规格/kernel/cc-系统自举-L3-方案.md`
11. `/home/user/work/catos-cc-boot/docs/developer/93-设计规格/kernel/cc-语言面差距-2026-12-05.md`
12. 本目录：`LOG.md` + 9 份 `*.h.err`（头自检 stderr 留档）

## 3. 关键命令与输出摘要

### 3.1 固定点脚本 dry-run（验收项 1）

```
$ sh tools/verify_bootstrap.sh --dry-run --src kernel_v25/extapp/cc.c \
    --out /tmp/ccboot/out --iso /tmp/x.iso --port 5555
== verify_bootstrap dry-run（不执行任何编译/QEMU/写产物操作）==
host gcc : gcc (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0
[stage 1] /bin/cc.ce /SRC/CC.C .../cc2.ce
[stage 2] .../cc2.ce /SRC/CC.C .../cc3.ce
[qemu] 门禁放行环境下才允许启动（本轮隔离，绝不真调）
== dry-run 结束，退出 0 ==
```

退出码自测：dry-run=0；参数错误（缺 src / src 不存在 / 端口非数字）=2；
产物缺失=1；两侧大小或 md5 不一致=1；一致=0（用两份相同/不同 `.ce` 实测
PASS 与 FAIL 两条路径均符合预期）。

### 3.2 一致性套件实跑（验收项 2）

```
$ python3 tests/cc_conformance/run.py
wrote 65 cases -> .../tests/cc_conformance/cases
cases=65 PASS=29 FAIL=36 -> .../results.md
```

- 用例数与结果表行数自洽：65 例 = results.md 65 行数据。
- 基线标签与实测交叉核对：所有 baseline=PASS 用例实测均 PASS；
  1 例 baseline=SEMI（056 const-mutation、065 noreturn）编译接受、语义未强制。
- 大面积 FAIL 是当前语言面缺口的真实基线，未美化、未编数字。

### 3.3 头文件 c89 自检（验收项 3）

```
$ sh tools/check_cc_std.sh
OK    float.h
OK    iso646.h
OK    limits.h
OK    stdalign.h
OK    stdarg.h
OK    stdbool.h
OK    stddef.h
OK    stdint.h
OK    stdnoreturn.h
PASS: all 9 cc_std headers compile clean (no error) under gcc -std=c89 -pedantic
```

- 9/9 无 error；仅 3 条 `-Wpedantic` “empty translation unit” 警告
  （iso646/stdalign/stdnoreturn 三个空占位头），不阻断。
- stderr 留档：本目录 `*.h.err`。

## 4. 踩的坑与修正

1. **宿主链接 `__ce_api` 重复定义**：cc.c 在 `CC_HOST` 分支强定义
   `__ce_api`（cc.c:33），host_shim.c 也强定义一份；现代 gcc 默认
   `-fno-common` 链接报 multiple definition。runner 用
   `-Wl,--allow-multiple-definition` 放行，且链接顺序 shim 在前，
   保留 shim 的 `g_api`（真实文件 I/O）。
2. **dry-run 不应校验 iso 存在性**：初版把 `--iso` 文件存在检查放在
   dry-run 之前，导致只打印命令也报错；已移到真实模式分支。
3. **`noreturn` 被静默丢弃后编译通过**：用例 065 初标 baseline=FAIL，
   实测 cc 把未知说明符吃掉、按 `void` 类型继续编出镜像。改标 SEMI
   （编译接受、语义未强制），与 056 `const` 赋值同类；results.md 以
   实测为准，不凑基线。
4. **初始化列表现状比旧印象细**：旧基线记“无初始化列表”，实读 cc.c
   确认一维数组/字符串花括号初始化已有（局部 1430–1450、全局
   1993–2009）；标量花括号被拒（1450/2013），嵌套二维花括号无。
   差距文档按“半”登记。
5. **`unsigned char` 加载符号扩展缺陷**：普通左值一律 movsx（664/671），
   只有显式 `(unsigned char)` 强转在表达式层 movzx（904）；已写入
   实现定义行为文档 §1。
6. **头文件不能写 gcc 风格宏堆**：cc 无宏展开，9 个头用 `const`/`enum`/
   `typedef` 写，函数式宏（offsetof/va_arg 等）刻意留空并在头注释注明
   依赖与限制，避免给出不可用的假原型。

## 5. 已完成 / 未完成清单

### 已完成（本轮）

- [x] B2 固定点验证脚本骨架：参数化 `--src/--out/--port/--iso/--no-build/
      --dry-run`；宿主侧校验、大小+md5 比对、PASS/FAIL 与退出码；
      QEMU 只 dry-run 打印命令。
- [x] B5 一致性套件骨架：宿主 runner（gcc 编 shim+cc.c，不起 QEMU）、
      65 例覆盖算术/64 位/union/位域/函数指针/变参/初始化列表/多维数组/
      数组退化/const/9 头；README 判分口径；results.md 实跑表。
- [x] 9 个必需头最小实现 + 宿主 `gcc -std=c89 -pedantic` 无 error 自检入口。
- [x] 实现定义行为草稿（char 符号性、宽度/对齐、位域、字节序、右移、
      除法截断、结构体填充、main 返回值，现状/目标两列）。
- [x] L3 系统自举设计稿（汇编器→目标格式→链接器→打包器 MVP、可复用
      mkce/ce 格式点、风险、明确不做项），只设计不实现。
- [x] 语言面差距矩阵（有/无/半，按 B3 三批归类，带 cc.c 行号锚点）。

### 未完成（留后续轮次，未写成通过）

- [ ] B1 堆提 1 MiB 与 cc→cc2→cc3 实跑（依赖门禁/QEMU 环境，本轮隔离）。
- [ ] 固定点脚本的真实双段编译编排（当前比对路径可跑，stage 1/2 产物
      须在门禁环境生成后回填比对）。
- [ ] 一致性用例扩到 ≥300 例、补运行时值/布局断言（M1b）。
- [ ] 9 头被 cc 真正 `#include` 摄入（依赖 B3 第二批预处理）。
- [ ] 64 位整型、浮点、union、位域、函数指针、变参、多维数组等语言面
      缺口（B3 三批，周级工作量）。
- [ ] 未改动 `kernel_v25/src/**`、`paging.h`、`build.sh`、门禁/探针脚本。

## 6. 验收自查

| 验收项 | 结果 |
|--------|------|
| `bash tools/verify_bootstrap.sh --dry-run` 有确定输出与退出码 | ✅ 退出 0，命令清单确定 |
| `python3 tests/cc_conformance/run.py` 跑完并生成 results.md，用例数与 PASS/FAIL 自洽 | ✅ 65 例 / 29 PASS / 36 FAIL |
| 9 个头在宿主 `gcc -std=c89 -pedantic` 下无 error | ✅ 9/9 OK，3 条空 TU 警告 |
| 5 份文档存在且对得上 cc.c 真实情况（抽查行号/特性） | ✅ 锚点见各文档“复核锚点”节 |
| 隔离边界：无 QEMU、无 build.sh、无 ISO 重打、未改主工作树 | ✅ |
| 凭证脱敏：新增文件无 PAT | ✅ 已扫描 `ghp_` 无命中 |

## 7. 下一刀建议

1. **B1（P0，需门禁窗口）**：`paging.h` 堆 `0x80000→0x100000`，
   跑 cc→cc2→cc3，回填 `verify_bootstrap.sh` 真实比对；过
   `check_link_layout.py --strict` + 14 门。
2. **B3 第一批（类型与声明，宿主层可继续并行）**：先补 `long/short/
   signed` 与 64 位整型、函数指针、多维数组；每批扩 conformance 用例
   断言（不只加语法）。
3. **B3 第二批（预处理）**：对象/函数宏、`#include`、`#if` 表达式；
   落地后 9 头才能被 cc 摄入，headers 类用例 FAIL 可拆分两层判定。
4. 一致性套件从 65 例向 ≥300 例扩，优先补算术转换/提升边界与
   结构体布局用例。
