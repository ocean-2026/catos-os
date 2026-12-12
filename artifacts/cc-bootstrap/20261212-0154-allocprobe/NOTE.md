# 刀5 留档：allocprobe.c 堆窗口注释债同步 0x200000（2 MiB）

- 时间：2026-12-12 01:54 (+08:00)；分支 `feat/cc-bootstrap2`；**未 push**。
- 性质：CE 探针常量/注释同步，**不进 cc 自举镜像**，不占 code/data/token 池。

## 改动

`kernel_v25/extapp/allocprobe.c:29-34`：

- `PROBE_HEAP_MAX`：`0x00080000u`（旧 P0-3 512 KiB）→ **`0x00200000u`（2 MiB）**，镜像 `paging.h:104 USER_HEAP_MAX 0x200000u`（B1 2026-12-11）。
- 注释由“P0-3 常量 512 KiB”改为镜像当前 2 MiB 堆窗口；注释内显式标注：**2026-12-12 同步，本窗未在 guest 内复测堆窗口地址区间，探针运行时值待门禁/QEMU 窗口回测**。
- `PROBE_HEAP_BASE 0x02100000u` 不变（与 `USER_HEAP_BASE 0x2100000u` 一致）。

## 校验

- 宿主语法检查：`gcc -fsyntax-only -DCC_HOST -I kernel_v25/extapp -I kernel_v25/include allocprobe.c`，**rc=0**；仅有既有 64-bit 宿主指针→整型宽度告警（`-Wpointer-to-int-cast`），与本次改动无关。
- cc.c 未改：自举固定点维持刀2 产物 `ced306dacd87a8d586d3e56dbbc505ed` / 220,202 B（未重编，未产生新镜像）。
- allocprobe 不在 `tests/cc_conformance` 套件内，conformance 计数不受影响（仍 75/5）。

## NOT RUN（不许记成已通过）

- **guest 内堆窗口地址区间复测未做**：未起 QEMU；`alloc(64)` / `alloc(8 KiB)` 返回地址是否落在 `[0x02100000, 0x02300000)` 待门禁窗口跑探针观测。
- 内核重链、`--strict`、14 门 NOT RUN（22:00–06:00 禁推 + QEMU 归主线）。
