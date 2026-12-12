# B2 固定点脚本自测记录（20261212-1735）

- 工作树 `/home/user/work/cc-p58`，分支 `p58/1212`；纯宿主，未起 QEMU，未 push。
- 被测脚本：`tools/verify_bootstrap.sh`（见 commit `d588180`）。
- 基线固定点值（p58 修复后）：image **219,349 B**，md5 `d2fa6f42961484b1df1d80e23f742da7`，sha256 `50740de93a48225a3e6cd8698675674870a834ed9e4ae3eaad5e77205af2b533`，code **130,009** / data **89,316**，tokens 30,008。

## 三条命令自测

### 1) 单跑（默认产物目录，不指定 --src/--out）

```
sh tools/verify_bootstrap.sh --host
```

产物目录：`artifacts/cc-bootstrap/20261212-fp/`。关键输出（`run1-single-default.log`）：

```
stage1 (NEW2): .../20261212-fp/CC2.CE  size=219349  md5=d2fa6f42961484b1df1d80e23f742da7  sha256=50740de9...af2b533
stage2 (NEW3): .../20261212-fp/CC3.CE  size=219349  md5=d2fa6f42961484b1df1d80e23f742da7  sha256=50740de9...af2b533
source: code 130009 / data 89316 B
PASS: CC2 == CC3（大小 / md5 / sha256 / 字节级全一致，宿主固定点成立）
source: 149825 B / 30008 tokens; code 130009 / data 89316 B
```

退出码 **0**。目录内持久保留：`CC2.CE`、`CC3.CE`、`host-stage0-build.log`、`host-stage1.log`、`host-stage2.log`、`host-fixedpoint.txt`、`host/` 绑定副本。

### 2) 显式指定源码 / 产物目录

```
sh tools/verify_bootstrap.sh --host --src kernel_v25/extapp/cc.c \
    --out artifacts/cc-bootstrap/20261212-fp-cmd2
```

结果：PASS，`size=219349 md5=d2fa6f42…`，退出码 **0**（产物目录 `20261212-fp-cmd2/`，二进制镜像不入库）。

### 3) 只判定不重编（judge-only 复判）

```
sh tools/verify_bootstrap.sh --host --judge --out artifacts/cc-bootstrap/20261212-fp
```

跳过 gcc 构建与双段编译，直接复判已持久化的 `CC2.CE/CC3.CE`。关键输出（`run3-judge-only.log`）：

```
stage1 (NEW2): .../CC2.CE  size=219349  md5=d2fa6f42961484b1df1d80e23f742da7  sha256=50740de9...af2b533
stage2 (NEW3): .../CC3.CE  size=219349  md5=d2fa6f42961484b1df1d80e23f742da7  sha256=50740de9...af2b533
PASS: CC2 == CC3（大小 / md5 / sha256 / 字节级全一致，宿主固定点成立）
```

退出码 **0**。

## 退出码边界实测

- 非法参数 `--nope` → **exit 2**（参数错误）。
- `--judge` 指向无镜像的空目录 → **exit 1**（产物缺失）。
- 固定点成立 → **exit 0**。

## 兼容性：repro.sh P1–P9（未改 P3 自举路径）

```
CC2=$PWD/artifacts/cc-bootstrap/20261212-fp/CC2.CE sh tests/cc_bootstrap_repro/repro.sh
```

结果（`repro-compat.log`）：**P1/P2/P3/P4/P5/P6/P7/P8/P9 全 PASS**，`RESULT = GREEN`，rc=0；P3 `CC2 reproduces itself byte-for-byte (d2fa6f42961484b1df1d80e23f742da7)`。

## 未覆盖 / NOT RUN

- guest 内自举（真实 QEMU 双段）本轮 NOT RUN；`--determinism`、`--dry-run` 路径未在本轮重跑。
- 二进制镜像（`.CE`）与 `host/` 工作副本留在磁盘、不入库；入库仅文本日志与判定记录。
