# K2 L1 同二进制直通验证（hello / add）

## 结论

| 程序 | 官方内核 | 本仓内核（修复前） | 本仓内核（修复后） | 判定 |
|---|---|---|---|---|
| `hello.ce` | `Hello from CE!` / `alloc test` / exit 0 | 正文相同，时间 `00:32`（应为 `12:32`） | 正文相同，时间 `12:33:49`，exit 0 | **PASS** |
| `add.ce 2 3` | `[exit code: 5]` | `[task 'ofadd' exit(0)]` | `[task 'ofadd' exit(5)]` | **PASS** |

两份 `.ce` 是同一份官方二进制，未重编译：

- `hello.ce` 308 B，SHA256 `decd71c5560d62eeadbbff2b88e49028daa5bfdf527f2ffff607853c97fd4c35`
- `add.ce` 108 B，SHA256 `48398c05a2962840ec9375c4761152e236b33694341e83bbe77a515e91b941ac`

`hello` 的时间文本依赖 RTC，秒级差异属预期；`add` 的返回码是 ABI 语义，必须逐字节相等。

## 官方侧

- 上游 `Nothing-Left2024/CatOS-Next` @ `fe617f2`。
- 因上游缺少 `build/catos_work.iso` 模板，未生成官方 ISO；直接以 Multiboot 方式启动官方 `build/kernel.bin`（5d1cecb8…），对 L1 的 CE 装载/调用路径等价。
- 官方内核从内建 34 个 app 启动，shell 执行 `hello` / `add 2 3`。
- 官方侧构建时跳过了仅 Windows 可编的 in-guest toolchain（`tool.ce` 非探针路径），不影响 hello/add。

## 本仓侧

- `kernel_v25/catos.iso`，SHA256 `615e5b4f746a0dac7578b61dfdf9ae89165b5a7724f62aeda8bae367c60e8f73`。
- 用 `kernel_v25/build/mkdisk.py` 生成 64 MiB FAT32 盘，把同一份 `hello.ce` / `add.ce` 放到 `/bin/OFHELLO.CE`、`/bin/OFADD.CE`，`-hda` 挂载后执行。
- 这样避开 vvfat（FAT16）死路，也不把测试样本编进内核。

## K2 暴露并修复的两个真实缺陷

1. **CE 返回码被清零**：`build_vsyscall_page()` 的返回蹦床先 `xor ebx,ebx` 再发 `SYS_EXIT`，`ce_main()` 的 `eax` 返回值被丢弃，所有 CE 程序都 `exit(0)`。改为 `mov ebx,eax` 后再发 `SYS_EXIT`；`add 2 3` 由 0 变为 5。
2. **24 小时 RTC 被当成 12 小时**：`rtc_read()` 无条件执行 `hh == 12 -> 0`，24 小时 RTC 的 `12:xx` 变成 `00:xx`。改为仅在寄存器 B 的 12 小时模式位置位时做 PM/12 点换算；`hello` 时间由 `00:32` 恢复为 `12:33`。

## 证据

- `official-hello.png`：官方内核 `hello` 输出。
- `official-add.png`：官方内核 `add 2 3` 输出 `[exit code: 5]`。
- `ours-hello-before.png`：修复前本仓 `hello`，时间 `00:30`。
- `ours-add-before.png`：修复前本仓 `add 2 3`，错误地 `exit(0)`。
- `ours-after-fix.png`：修复后同一 ISO 同时跑 `ofhello` / `ofadd 2 3`，时间与返回码均正确。
- `SHA256SUMS.txt`：样本、官方 kernel、本仓 ISO 摘要。

## 未完成

- 上游没有 `ls.c`，`ls` 是 shell 内建；K2 的“ls 类”需另选官方程序（如 `sysinfo`）或改验收口径。
- 未跑 14 门；本次已改内核（`task.c`、`rtc.c`），提交前必须按流程补 `bash build.sh iso` 后的 14 门与 ISO 载荷核验。

## 14 门（2026-12-02 20:34–20:48）

- 证据目录：`artifacts/gate/20261202-203444/`
- `SUMMARY.txt`：`logs verified = 14/14`，`RESULT = GREEN`
- 启动载荷 SHA256：`6d6901995e057773d423069cf1716e6b43189593abf31c22fefb0dae5449e1df`
- ISO SHA256：`615e5b4f746a0dac7578b61dfdf9ae89165b5a7724f62aeda8bae367c60e8f73`
- ISO 内载荷偏移/长度：`10725376 / 1684724`，`RESULT=MATCH`
