# extapp/ 清单（MANIFEST）

> 生成方式：静态扫描（`tests/`、`tools/` 里对 `<name>.ce` 的引用）+ 运行时证据（`artifacts/` 里 143 个门禁目录的日志中 `<name>.ce` 出现次数）+ 构建入口（`build/apps.list`、`build/pkg.list`、`build.sh` 的 `build_so.sh` 调用）。
> 统计时点：2026-12-26，内核 v2.97.0。行数为 `wc -l`。
> **结论先说**：78 个 `.c` 里**没有一个是纯死代码**。上一轮"30 个无人引用"的静态判断被实测推翻——其中 15 个根本不是可执行程序（共享对象 / 运行时桩 / 宿主编译桩 / 被 `#include` 的子编译单元 / 模板），8 个出货、3 个 P4 包，其余 **52 个是客态探针**（24 个有静态测试宿主，28 个仅有门禁日志证据）。

## 一、五个角色

| 角色 | 数量 | 判据 |
|---|---|---|
| 出货（门禁必需） | 8 | 在 `build/apps.list`，打进 ISO `/bin` |
| P4 包（pkg install） | 3 | 在 `build/pkg.list`，打包成 `.catpkg`，装后才进 `/bin` |
| 工具链 | 3 | cc / clang 前端 / go / ocntools |
| cc 自举源码（非独立出货） | 1 | `cc.ce` 的目标自举版本 |
| Northstar Tier-0 驱动壳 | 1 | 包住上游 `doc/datetime.c` 逐字编译结果 |
| 被 ocntools.c #include 的子编译单元 | 2 | 源码级 include，不是独立程序 |
| CSO2 共享对象 | 2 | `build.sh` 里 `build_so.sh` 按固定 VA 链接 |
| 运行时桩（链接期） | 3 | 被其他单元链接进来，自身不成 `.ce` |
| 模板/样例 | 2 | 最小 CE 骨架与管道样例 |
| 宿主编译桩（host stub） | 1 | `go.c` 的 gcc 原生编译桩，用于宿主侧对照构建 |
| 客态探针（有静态宿主） | 24 | `tests/` / `tools/` 脚本里按名字引用 `.ce` |
| 客态探针（仅门禁日志证据） | 28 | 仅 `artifacts/` 日志中出现，测试脚本未硬编码名字 |

## 二、逐项清单

`证据` 列：`rt` = 门禁日志出现次数，`refs` = 静态引用它的测试脚本数，`build` = 构建入口。

| 文件 | 行数 | 角色 | 证据 | 末次改动 | 建议去向 |
|---|---|---|---|---|---|
| `cc.c` | 5121 | 出货（门禁必需） | apps.list rt=301 refs=1 | 2026-12-26 | `apps/bin/` |
| `vprobe.c` | 183 | 出货（门禁必需） | apps.list rt=231 refs=2 | 2026-12-06 | `apps/bin/` |
| `e3probe.c` | 165 | 出货（门禁必需） | apps.list rt=181 | 2026-11-23 | `apps/bin/` |
| `allocprobe.c` | 140 | 出货（门禁必需） | apps.list rt=151 refs=6 | 2026-12-12 | `apps/bin/` |
| `heaptest.c` | 104 | 出货（门禁必需） | apps.list rt=150 refs=3 | 2026-11-14 | `apps/bin/` |
| `hw.c` | 65 | 出货（门禁必需） | apps.list rt=155 | 2026-11-14 | `apps/bin/` |
| `hello.c` | 34 | 出货（门禁必需） | apps.list rt=166 refs=14 | 2026-11-18 | `apps/bin/` |
| `captest.c` | 26 | 出货（门禁必需） | apps.list rt=149 refs=1 | 2026-11-14 | `apps/bin/` |
| `bc.c` | 86 | P4 包（pkg install） | pkg.list:bc rt=28 refs=1 | 2026-11-15 | `apps/pkg/` |
| `stats.c` | 56 | P4 包（pkg install） | pkg.list:stats rt=28 | 2026-11-15 | `apps/pkg/` |
| `rps.c` | 49 | P4 包（pkg install） | pkg.list:rps rt=28 | 2026-11-15 | `apps/pkg/` |
| `ocntools.c` | 3719 | 工具链 | rt=98 refs=1 | 2026-11-14 | `toolchain/` |
| `cc_self.c` | 2322 | cc 自举源码（非独立出货） | — | 2026-11-14 | `toolchain/` |
| `go.c` | 1319 | 工具链 | rt=87 refs=4 | 2026-11-14 | `toolchain/` |
| `ns_dt_driver.c` | 103 | Northstar Tier-0 驱动壳 | — | 2026-12-26 | `toolchain/` |
| `clangc.c` | 41 | 工具链 | rt=4 refs=1 | 2026-12-26 | `toolchain/` |
| `fmgr_port.c` | 747 | 被 ocntools.c #include 的子编译单元 | — | 2026-11-14 | `lib/` |
| `hexedit_port.c` | 745 | 被 ocntools.c #include 的子编译单元 | — | 2026-11-14 | `lib/` |
| `libmath.c` | 64 | CSO2 共享对象 | — | 2026-11-25 | `lib/` |
| `rel8.c` | 24 | CSO2 共享对象 | — | 2026-11-25 | `lib/` |
| `ce_app.c` | 21 | 运行时桩（链接期） | — | 2026-11-18 | `lib/` |
| `ce_stub.c` | 20 | 运行时桩（链接期） | — | 2026-11-14 | `lib/` |
| `so_stub.c` | 14 | 运行时桩（链接期） | — | 2026-11-20 | `lib/` |
| `gen_ce.c` | 22 | 模板/样例 | — | 2026-11-14 | `templates/` |
| `minimal_ce.c` | 9 | 模板/样例 | — | 2026-11-14 | `templates/` |
| `cfm.c` | 504 | 客态探针（有静态宿主） | refs=1 | 2026-11-20 | `tests/ce/` |
| `d10big.c` | 482 | 客态探针（有静态宿主） | rt=2 refs=1 | 2026-11-22 | `tests/ce/` |
| `ctop.c` | 336 | 客态探针（有静态宿主） | refs=1 | 2026-11-20 | `tests/ce/` |
| `cgreet.c` | 264 | 客态探针（有静态宿主） | refs=1 | 2026-11-20 | `tests/ce/` |
| `gfxdesk.c` | 243 | 客态探针（有静态宿主） | refs=2 | 2026-12-01 | `tests/ce/` |
| `charness.c` | 235 | 客态探针（有静态宿主） | refs=1 | 2026-11-20 | `tests/ce/` |
| `desktop.c` | 156 | 客态探针（有静态宿主） | rt=2 refs=1 | 2026-11-23 | `tests/ce/` |
| `cmenu.c` | 124 | 客态探针（有静态宿主） | refs=1 | 2026-11-20 | `tests/ce/` |
| `gfx24.c` | 104 | 客态探针（有静态宿主） | rt=4 refs=2 | 2026-11-24 | `tests/ce/` |
| `gfxtext.c` | 99 | 客态探针（有静态宿主） | refs=1 | 2026-11-24 | `tests/ce/` |
| `test_ab.c` | 97 | 客态探针（有静态宿主） | refs=1 | 2026-12-06 | `tests/ce/` |
| `posixtest.c` | 95 | 客态探针（有静态宿主） | rt=54 refs=1 | 2026-12-06 | `tests/ce/` |
| `ctheme.c` | 93 | 客态探针（有静态宿主） | refs=1 | 2026-11-20 | `tests/ce/` |
| `sndtest.c` | 91 | 客态探针（有静态宿主） | rt=96 refs=2 | 2026-11-14 | `tests/ce/` |
| `calc.c` | 88 | 客态探针（有静态宿主） | rt=88 refs=1 | 2026-11-14 | `tests/ce/` |
| `netinfo.c` | 71 | 客态探针（有静态宿主） | rt=95 refs=1 | 2026-11-14 | `tests/ce/` |
| `zhdemo.c` | 70 | 客态探针（有静态宿主） | rt=96 refs=2 | 2026-11-14 | `tests/ce/` |
| `perms.c` | 48 | 客态探针（有静态宿主） | rt=96 refs=1 | 2026-11-14 | `tests/ce/` |
| `keyprobe.c` | 42 | 客态探针（有静态宿主） | refs=1 | 2026-11-22 | `tests/ce/` |
| `crash.c` | 37 | 客态探针（有静态宿主） | rt=87 refs=2 | 2026-11-14 | `tests/ce/` |
| `spinner.c` | 36 | 客态探针（有静态宿主） | rt=96 refs=1 | 2026-11-18 | `tests/ce/` |
| `mouseprobe.c` | 27 | 客态探针（有静态宿主） | refs=1 | 2026-11-21 | `tests/ce/` |
| `gotoprobe.c` | 23 | 客态探针（有静态宿主） | refs=1 | 2026-11-21 | `tests/ce/` |
| `sink_ce.c` | 23 | 客态探针（有静态宿主） | rt=89 refs=1 | 2026-11-14 | `tests/ce/` |
| `adofai.c` | 625 | 客态探针（仅门禁日志证据） | rt=86 | 2026-11-14 | `tests/ce/` |
| `cap2test.c` | 216 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-26 | `tests/ce/` |
| `mmap.c` | 140 | 客态探针（仅门禁日志证据） | rt=80 | 2026-12-01 | `tests/ce/` |
| `locale.c` | 103 | 客态探针（仅门禁日志证据） | rt=79 | 2026-12-02 | `tests/ce/` |
| `dltest.c` | 102 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-25 | `tests/ce/` |
| `benchrt.c` | 95 | 客态探针（仅门禁日志证据） | rt=80 | 2026-11-23 | `tests/ce/` |
| `share_parent.c` | 94 | 客态探针（仅门禁日志证据） | rt=80 | 2026-11-25 | `tests/ce/` |
| `threads.c` | 86 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-26 | `tests/ce/` |
| `heap.c` | 85 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-26 | `tests/ce/` |
| `preempt.c` | 78 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-26 | `tests/ce/` |
| `dektest.c` | 75 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-24 | `tests/ce/` |
| `sysinfo.c` | 71 | 客态探针（仅门禁日志证据） | rt=96 | 2026-11-18 | `tests/ce/` |
| `share_b.c` | 69 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-25 | `tests/ce/` |
| `blkgen.c` | 63 | 客态探针（仅门禁日志证据） | rt=80 | 2026-11-25 | `tests/ce/` |
| `fpu.c` | 62 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-25 | `tests/ce/` |
| `gfxdemo.c` | 61 | 客态探针（仅门禁日志证据） | rt=87 | 2026-11-14 | `tests/ce/` |
| `demo.c` | 60 | 客态探针（仅门禁日志证据） | rt=89 | 2026-11-18 | `tests/ce/` |
| `share_a.c` | 58 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-25 | `tests/ce/` |
| `mmaptest.c` | 53 | 客态探针（仅门禁日志证据） | rt=88 | 2026-11-14 | `tests/ce/` |
| `curl.c` | 50 | 客态探针（仅门禁日志证据） | rt=89 | 2026-12-25 | `tests/ce/` |
| `rel8test.c` | 47 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-25 | `tests/ce/` |
| `memlog.c` | 45 | 客态探针（仅门禁日志证据） | rt=86 | 2026-11-18 | `tests/ce/` |
| `fwprobe.c` | 42 | 客态探针（仅门禁日志证据） | rt=54 | 2026-12-06 | `tests/ce/` |
| `t1.c` | 39 | 客态探针（仅门禁日志证据） | rt=79 | 2026-11-25 | `tests/ce/` |
| `stackovf.c` | 32 | 客态探针（仅门禁日志证据） | rt=82 | 2026-12-01 | `tests/ce/` |
| `punctest.c` | 30 | 客态探针（仅门禁日志证据） | rt=95 | 2026-11-14 | `tests/ce/` |
| `pecho0.c` | 11 | 客态探针（仅门禁日志证据） | rt=51 | 2026-12-06 | `tests/ce/` |
| `pecho7.c` | 11 | 客态探针（仅门禁日志证据） | rt=51 | 2026-12-06 | `tests/ce/` |
| `host_stub_go.c` | 308 | 宿主编译桩（host stub） | 无 `.ce`，gcc 原生构建用 | 2026-11-14 | `toolchain/` |

## 三、几条实证结论

1. **`hexedit_port.c` / `fmgr_port.c` 不是独立应用**：它们被 `ocntools.c` 在 3222/3223 行以 `#include "..."` 吞进同一个编译单元。所以这两个文件永远不会产出 `.ce`，静态扫描把它们判成"孤儿"是误判。
2. **`libmath.c` / `rel8.c` 是共享对象**，由 `build.sh` 的 `build_so.sh` 按固定 VA（`0x2700000` / `0x2710000`）链接成 CSO2，走的是 `dlopen` 线，本来就不该有独立 `.ce`。
3. **`curl.c` 与内核态 `curl` 命令重复**：真正的 `curl` 是内核 shell 命令（`src/posix.c` 命令表，带 `CAP_NET` 能力位），`extapp/curl.c` 是 CE 侧的另一份实现，`rt=89` 说明历史上被跑过，但当前不承担任何门禁职责。这一处是**唯一真正的"同功能两套实现"**，建议合并或明确标注为参考件。
4. **CE 桌面时代遗留仍在**：`cfm` `ctop` `cgreet` `cmenu` `ctheme` `charness` `desktop` `gfxdesk` `gfxtext` `gfx24` 这一批（末次改动集中在 11-20 到 12-01）是 GUI 迁进内核态之前的桌面实现。它们仍有测试静态引用（`refs≥1`），所以**不能直接删**，但应标注为"历史对照实现，不参与出货"。
5. **`ce_app.c` / `ce_stub.c` / `so_stub.c` / `minimal_ce.c` 是"骨架"**，用来保证 CE 与 CSO 的入口约定（`.ce_api` 段、`ce_main`）不被改坏。这类文件价值在**示例性**，应进 `templates/` 而不是留在应用堆里。

## 四、据此建议的目录落位

```
apps/bin/      8 个出货 CE（门禁必需，改动需全量门禁）
apps/pkg/      3 个 P4 包（bc / stats / rps）
toolchain/     cc / cc_self / clangc / go / ocntools / ns_dt_driver / host_stub_go
lib/           libmath / rel8 / ce_app / ce_stub / so_stub / fmgr_port / hexedit_port
templates/     minimal_ce / gen_ce
tests/ce/      52 个客态探针（24 静态宿主 + 28 仅日志证据）
attic/         目前为空——实测没有死文件，不建空目录
```

## 五、尚未覆盖的部分

- 本清单只覆盖 `extapp/*.c`，未覆盖 `extapp/{attacks,cases,samples,docs}/` 四个子目录与 `extapp/bin`（产物，不入库）。
- `rt` 计数依赖 `artifacts/` 里保留的日志；早期门禁目录若已清理，对应计数会偏低。归档 `artifacts/` 前应先冻结本清单。
