# P1-a 证据包（T-2026-12-04-03：`sb` 8 MB → kvheap）

- 分支/提交：`t04-03-p1a` = `6a32e89`（`bb0252b` 代码 + `6a32e89` 串口通告），基线 `main@1f86add`
- 代码来源：`catos-qa@qa-1206` 的 `74c992e` 三个文件原样取出（`render.h` / `kernel.c` / `render.c`），
  未拖入 qa 的 tests/artifacts；**没有**重新打 `P1-a-sb-kvheap.patch`
- 被 boot 载荷：`ISO_BLOB_SHA256=446bc0dfe187cf90e0bcd4866aca267079197701210a10c03632f852e971536b`
- 镜像：`kernel_v25/catos.iso` 12,560,384 B；`build/kernel.bin` 1,792,080 B（基线 1,792,044 B）

## 判据（用户口径 3 条，全部满足）

| # | 判据 | 实测 | 证据文件 |
|---|---|---|---|
| 1 | `_bss_end` < `0x02000000` | **0x019da838**（地板下余量 0x62 57C8 ≈ 6.15 MiB） | `link-strict.log` |
| 2 | 链接期“reaches into the user arena window”告警消失 | `check_link_layout.py --strict` **RC=0**，输出 `layout OK: syscall-path tables are below the arena window`，无 `[link][RISK]`/`WARN` 行 | `link-strict.log` |
| 3 | 串口出现 `SB:heap ok 8000000 B`，且**未**出现 `SB:alloc fail` | `SB:heap ok 8000000 B`（boot 串口 1,521 B 内）；`SB_ALLOC_FAIL=False` | `serial-boot.log` + `tests/p1a_serial_probe.py` |
| 补 | `kernel.bin` 不缩小（`.bss` 不进 flat 镜像） | 1,792,044 → 1,792,080 B（+36 B，仅新代码） | 本文件表头 |

## 14 门（一轮构建 + `--no-build` 复用 + `--finalize`）

```
booted payload sha256 = 446bc0dfe187cf90e0bcd4866aca267079197701210a10c03632f852e971536b
logs verified   = 14/14
source HEAD     = 6a32e897603be115fe63d39bc45e7fcf02470232
work tree       = CLEAN
RESULT = GREEN
```

14 份日志：ce / e3 / vprobe / pixel / drag / dedup / kinds / stack-stack / stack-region /
stack-flip / stack-ztwo / stack-window / stack-menu / link —— 每份首行 sha 均 = `446bc0df…`。
`build.log` 是本次唯一一次干净构建（`rm -f build/*.o build/kernel.*` 后 `sh build.sh` + `sh build.sh iso`，两份 RC=0）。

## 回滚开关（判据 ⑤）

`-DRENDER_SB_STATIC` 单文件编译通过，且能证明静态数组回来了：

```
gcc <build.sh CFLAGS> -DRENDER_SB_STATIC -c src/render.c   -> RC=0
  .bss = 8,823,808 B,  符号 _sb 存在（0007afe0 b _sb）
gcc <build.sh CFLAGS>              -c src/render.c        -> RC=0
  .bss =   823,808 B
```

见 `render-static-compile.log`、`render-objsize.txt`。

## 顺带确认 T-2026-12-06-13（ocntools 文本整片 `?`）

`tests/ot_regress.py`（从 `catos-qa` 拷入，判据未改）在本载荷上 **17/17 ALL PASS**，含
`ot-banner` / `ot-help-suite` / `cat-shows-chart` / `help-scrollback`（真实 `rm FILE`/`cp SRC DST` 文本断言），
未见 `?cea` 类乱码 → 8 MB 静态 `sb` 尾部压进 ring3 arena、被 CE 写自己 arena 时踩花控制台 cells /
UTF-8 解码状态的推断与实测一致。见 `ot-regress-17.log`。

## 备注：第一轮为何作废

第一次跑（payload `f8d5b770…`，02:22–02:40）14 门同样全 GREEN，但串口**没有** `SB:heap ok`：
`render_sb_heap_init()` 在 `kernel_main` 里早于 `vga_init()`→`render_init()`，此时 `con_write` 是空操作。
改为 `ser_write` 先行（`6a32e89`）后重出镜像，14 门按新载荷全量重跑，旧目录已删，避免两个 sha 的日志混放。
