# R34 136 KiB 抬池 —— B 段 ENV-NOTRUN，整刀回退（2026-12-13，`p58/1212`）

> 结论：**抬池未落地**。B 段为环境/驱动读回未就绪（ENV-NOTRUN），**未判池子死**；按纪律整刀回退 131,072，工作树 tracked 干净，无半提交、无复试。
> 档位仍为批复的 136 KiB（OB_MAX 131,072→139,264）；144 KiB 不批。

## 一、环境前置（宿主，不占 QEMU）

- `cd kernel_v25 && sh build.sh disk` 补齐 `catos_disk.img`（64 MiB，35 文件，561 clusters）；`sh build.sh iso` 重建 `kernel.pe/kernel.bin/catos.iso/cc.ce`（RC=0）。
- `qemu_window.sh status`：FREE。

## 二、A 段（宿主静态）—— 绿

| 门 | 结果 |
|---|---|
| 链接布局 strict | `check_link_layout.py kernel.pe --strict` rc=0；`_bss_end 0x01a2cbe8 < arena [0x02000000,0x02800000)`；layout OK |
| 宿主固定点 | CC2==CC3，image 219,993 B，md5 `359ca04dadc73b7e226925ad35005535`；code 130,646 / data 89,323（常数改动 Δcode ≈ 0） |
| 套件 / 差分 / repro | 沿用 R32/R33 绿证：300/283/17；差分 67 yes 红 d22/d44/d49/d50/d51 不变；repro P1–P9 GREEN。本轮池改动为常数，不改行为 |

## 三、B 段（QEMU）—— ENV-NOTRUN，非池子判死

- 命令：`qemu_window.sh run 自举线 15 -- python3 tests/cc_bootstrap_driver.py --iso kernel_v25/catos.iso --src kernel_v25/extapp/cc.c --out <guest> --port 4611 --stage-wait 20`。
- 结果：驱动 `raise RuntimeError: guest shell prompt never appeared (wizard escape failed)`；`readback: CC2.CE missing` / `CC3.CE missing`；driver rc=1；QEMU 已 RELEASED（FREE，无残留进程）。
- **串口证据（guest/serial.txt）**：`[btime] 380ms S8 autostart done`、`[btime] 380ms S9 shell prompt ready`；**无 `IB:ui-open` 向导行**。内核本身引导到 shell、内置种子完成；问题在 monitor/VGA 文本读回，不是内核或编译器启动失败。
- 判读：autostart 起 GUI 占住 VGA，monitor 回读的屏幕文本一直为空；`reach_text_shell`/`wait_for_prompt` 经屏幕读不到提示符，stage1/2 未执行。属**环境/驱动读回链路**，记 ENV-NOTRUN；allocprobe 未跑到，客态双段固定点无产物。
- 未做：未诊断到具体按键/几何根因，未复试；不把该红记到编译器/池改动上。

### harness 对齐（未验证，已回退，留待下窗）
- `tests/heap_regress.py` 缺 `reach_text_shell` 前置（与 `cc_bootstrap_driver.py` 9bed1b79 同序）：已在本地补 `import reach_text_shell`、boot 加 `-serial file:`、主流程先 `reach_text_shell(serial_path=…)` 再 `force_text`；py_compile 通过，但**未在 guest 验证**，本轮已 `git checkout --` 回退，不混进任何提交。
- 下窗若沿用：先在 guest 验 heap_regress 退壳序，再随 integrate/main 交付（runbook §5.9 第 9 条同口径）。

## 四、回退证据

- `git checkout -- kernel_v25/extapp/cc.c tests/heap_regress.py`：`OB_MAX = 131072`；cc.c md5 `f01e20091070e161fbe6fb541d364c8a`（= enum commit `bdee147c`）；`git status` tracked 干净。
- 重建产物 `cc.ce/kernel.bin/catos.iso` 为忽略件，下次构建随基线再生。

## 五、下窗前置（B 段可跑通的条件）

1. 先在 guest 验证读回链路：确认 autostart GUI 之后能经 monitor 回到可读文本 shell（Esc/Enter 退壳或 `force_text` 时序），`screen_text` 非空。
2. 再跑 allocprobe（heap_regress，退壳序对齐）→ 客态双段固定点（driver，judge rc=0，CC2==CC3）。
3. 全绿才单独一刀一提交；回填实测：新 code 上限、余量、**单刀上限 = 余 − 400（实数）**、heap/镜像 slack。
4. C 段（全量 guest 14 门 + payload）另排窗口，本次 NOT RUN。

## 六、排队项（本轮未补测）

- typedef 149：仍未 scratch 实测 Δ；静态判读见 R33 留档（alias_t 无维度字段，估 250–450 B，估算非实测）。
- fptr 链尾四段：解析登记 0 B；调用/重赋值/`->`/`(*pp)[i]` 未补测实测字节。

## 七、纪律边界

B5 未 PASS 不写 PASS；17 缺口继续分表；guest/strict/14 门/payload NOT RUN；未碰 float 057、main、catos-merge；未 push；22:00 后停手。
