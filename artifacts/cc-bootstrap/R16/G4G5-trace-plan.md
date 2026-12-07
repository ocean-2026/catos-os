# G4/G5 读码时序：stage1 产 CC2 → stage2 由 CC2 产 CC3（零 QEMU）

目的：窗口到手时**一次**把 `[E]/[X]` 打在要害，不靠试错烧 QEMU。
本文件只读码，未改任何代码；行号按 `feat/cc-bootstrap` @ `d3705be`。

## 1. 八步时序（谁写哪个文件 / 哪段 / 谁 flush）

| # | 谁 | 动作 | 写哪个文件 / 位置 | 代码位置 |
|---|---|---|---|---|
| 1 | shell | 起 stage1：`run /bin/cc.ce /SRC/CC.C /BIN/CC2.CE` | — | 用户/脚本命令 |
| 2 | cc（客态 cc.ce） | 读源 → 词法/语法/emit 到 `g_ob`（code）/`g_data`，`fixup_code()`，`build_image()` 算出 `g_imglen` | 只在内存 | `cc.c` `ce_main` 尾部 → `save_image` 调用 `cc.c:3113` |
| 3 | cc | `save_image` 写 **20 B 头**（`mode=0` 截断建文件） | `/BIN/CC2.CE` offset 0..19 | `cc.c:2877` |
| 4 | cc | 写 **code 段**，每块 ≤16 KiB（`mode=1` 追加） | offset 20 起 | `cc.c:2887`（循环 `2881-2892`） |
| 5 | cc | 写 **data 段**，每块 ≤16 KiB（`mode=1`） | 紧随 code | `cc.c:2899` |
| 6 | cc | 写 **4 B `__ce_api` 槽占位**（`mode=1`，内核加载时填） | 末尾 | `cc.c:2910` |
| 7 | 内核 | 每次 `file_write` 走：`u2k_str` 路径 → `copy_from_user` 按 `e3_fw_buf[0]`=4096 分块快照 → `fs_write_raw_mode` → `fat_write_file`(m=0)/`fat_append_file`(m=1) → **`fat_flush()`** → `fat_update_entry` 更新目录项 size → 返回 rc（**不回报已写字节数**） | 盘上 FAT + 目录项 | `task.c:2115` 入口、`:2134` 块长、`:2139` 快照循环；`fs.c:1225`、`:1263` 更新目录项；`fat.c:1211`/`:1632`、flush `fat.c:227`（调用点 `974`/`1024`/`1134`）、`fat.c:1163` |
| 8 | cc | 收尾：`total != g_imglen` → `cc: short write`，否则 `OK -> <out>`；stage1 退出后 shell 起 stage2 `run /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE`，**同一链路再走一遍**（CC2 就是同一份 cc 的镜像，只是多了内核填的 api 槽） | `/BIN/CC3.CE` | `cc.c:2922`（short write）、`cc.c:3118`（OK 行）；stage2 由 `verify_bootstrap.sh` 发起 |

**谁负责 flush**：只有 `fat_flush()`。它在每个 `fat_write_file`/`fat_append_file` 返回前被调用，所以"cc 的 16 KiB 块返回 rc=0"意味着该块的 FAT 链已落盘；**但目录项 size 由 `fat_update_entry` 单独写**（`fs.c:1263`）——若目录项写失败，`fs_write_raw_mode` 返回负值，而 cc 只看 `<0`，这就是 R14 记录的"短写对 cc 不可见"的一半。

## 2. 打点位置（补丁 002 已有 + 建议补一处）

| 点 | 位置 | 打什么 | 判读 |
|---|---|---|---|
| **E（入口）** | `task.c:2118`（002 补丁插入，`SYS_FILE_WRITE` case 开头） | `a2`（用户指针）、`sz`、`m`（mode） | 第 7 块**有没有 E** → 没有 = 客人在第 7 次调用前就停了（guest 侧/寄存器），有 = 请求确实到了内核 |
| **X（出口）** | `task.c:2150`（002 补丁，`ret = r==0?0:r` 之后） | `rc`、`landed`（= `off`，真正交给 fs 的字节数）、`t`（`uptime_ms()`） | 无 X = 卡在 fs 内部（FAT/flush/ATA）；`rc<0` = 内核拒绝；`rc=0 && landed<sz` = **短写**（当前 ABI 下 cc 看不见） |
| **F（目录项）** | `fs.c:1263`（`fat_update_entry` 返回后） | `ur`、`new_size`、`e.cluster` | `ur<0` 但 cc 已按请求长度记账 → 文件"看起来写成、实际 size 未更新" |
| **W（可选，cc 侧）** | `cc.c:2889`/`2901`（每块 file_write 后） | `off`、`n`、`r` | 只在 E/X 已定位到"内核返回成功但盘上短"时开；否则刷屏 |

## 3. 窗口内一次跑完的顺序（不试错）

1. `git apply patches/002-sys-file-write-trace.patch` → `sh kernel_v25/build.sh`（一次构建）
2. 跑 stage1-only（`verify_bootstrap.sh --stage1-only`，或手动 `run /bin/cc.ce /SRC/CC.C /BIN/CC2.CE`），抓串口到 `OK ->`
3. 判读：**E 计数**（预期 code 段 `ceil(code/16384)` + data 段 + 头 + 槽；R16 源预期 ≥7 块）→ **X 行 landed 之和 == g_imglen** → 有 F 且 `ur<0` 则直接定位
4. 落盘核对（宿主侧，`staged_disk`）：`CC2.CE` 的 size 是否 == 串口 `image N bytes`；不等即短写，把 `X landed` 与真实 size 的差额记进证据
5. 不管结果如何，**先 revert 002、保留 P0**（`git apply patches/001-p0-only.patch` 或 `git checkout -- task.c && git apply 001`），再 `--strict` + 全量 14 门
6. 门禁绿后才跑 stage2 → CC3 → `ce_diff.py`（G5），否则 G5 的结论不可信

## 4. 已知结论（读码即可确认，无需窗口）

- **G4 失败不可能由 cc 的 codegen 引起**：R14 宿主三轮同输入 md5 全等（`e446be17…`，207,004 B），说明字节流是确定的；stage2 没产出只可能是"CC2 没落盘/落盘不全/CC2 未被 spawn"三者之一。
- **CC2 大小两次不一致（69,764 vs 49,656）只能来自写盘被截断**：两者都 < `SRC_MAX`，且 code/data 段大小由同一份源决定，codegen 确定性已被宿主证伪。
- 所以 **G4 的判据是"landed 之和 == image_size 且盘上 size 相符"**，不是"cc 打印 OK"。cc 打印 OK 只说明每次调用 rc≥0。

## 5. 与一致性套件的关系

`conformance-triage.md` 的 18 条 A 类缺口**不影响 G4/G5**：cc 自举用的是 cc 自己写的子集（无 union/bitfield/`...`）。两件事不要混在一轮里做——B1 先通链，语义层后补。
