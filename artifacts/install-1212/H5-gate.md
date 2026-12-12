# H5 门禁收口（一）：pixel 逐组 + ce —— 状态：RED（未写 PASS）

时间：2026-12-12 22:26–22:55（本地，未 push / 未合 main）
工作树：`/home/user/work/wt-shell-1212b`，分支 `feat/shell-1212b`
基线构建：正常构建（非 REPRO），strict link 检查 RC=0，`_bss_end=0x01a2dca8`，arena `[0x02000000,0x02800000)`。

## 一、事实（门禁日志为证，未凑绿）

### ce（门 `ce`，产物 `artifacts/gate/H5-20261212-2226/`）
- 单源检查 `ce_single_source_gate.py`：`RESULT=PASS`（结构计数正常）。
- J8 攻击段 `crash_attack.py --only A11,A16`：**A11 pipe-abuse → `SETUP-FAIL no shell prompt within 120 s`**；A16、N5（全卷 fsck）未到达。
- 证据：`ce.log`、`ce-j8/A11-pipe-abuse.txt`（末行 `SETUP FAILED: no prompt`）。
- ce 门判据：**RED / 未通过**，不写 PASS。

### pixel（门 `pixel`，产物 `artifacts/gate/H5-pixel-2231/`）
11 组逐组结果（`pixel.log`）：

| 组 | 结果 | 备注 |
|---|---|---|
| dark | FAIL | 6 点全取背景色 `(30,30,38)`，sample 场景未落屏 |
| dots | FAIL | 三圆命中像素 0（实心圆应 ≥60），dia 哨兵 `0xC0000000` |
| dots-hc | FAIL | 描边像素 0，形状环未落 |
| dots-term | FAIL | 三圆命中像素 0 |
| tbar-keys | FAIL | 标题条圆点未落 |
| dlg | PASS | |
| corner | PASS | |
| st-grow | PASS | |
| im-grow | PASS | |
| br-grow | PASS | |

- pixel 门判据：**RED（5 组 FAIL）**，不写 PASS。

## 二、根因排查（待复核，不在本轮下最终定论）

对照 `tests/e3_regress.py` / `tests/vprobe_regress.py`：这两门在 wizard-first 会话里都先经
`qemu_driver.reach_text_shell()`：等 `IB:ui-open` 后 **Esc + Enter** 退回文本 shell，再盲打命令。
`gate_all.sh:154-155` 注释也记录了这一既有约定。

- 本轮 `.23` 之后的 H2（`d72aa49`）把向导触发判据从「根盘未成型 `!fs_fs_ready()`」改为
  「未安装 `instwiz_not_installed() && ata>0`」。结果：成型但无 `/etc/install.ok` 的夹具/scratch 盘
  也会进入 wizard-first、弹安装向导。
- ce 的 `crash_attack.py` 与 pixel 的 `gui_pixel_regress.py` **原本只等 `wait_for_prompt`，没有向导退出序列**，
  向导占住 GUI 后拿不到文本 shell / 场景窗落不到屏 → 上述 SETUP-FAIL / 全背景色。
- 反证：e3/vprobe 因自带退出序列，预期不受此回归影响（H6 分片复核）。
- 注意：19:23 那次 BUGFIX 门禁 pixel dark 是在 H2 之前跑的；H2 之后 pixel 未复跑，故「H2 向导判据改动暴露了
  这两门缺退出序列」为当前首要假设，仍需下一轮在退出序列补齐后复跑确认。

## 三、本轮对测试桩的改动（不碰产品断言、不改判据）

1. `tests/crash_attack.py`
   - 导入 `reach_text_shell`；`run_one` 给 `boot(serial=…)` 挂串口，`wait_for_prompt(120)` 改为
     `reach_text_shell(serial_path=…, timeout=120)`，与 e3/vprobe 同序列。
   - **未复跑验证**：ce 门 600s 墙钟，本轮窗口未到；下一轮须先复跑 ce 确认 A11/A16/N5 到达。
2. `tests/gui_pixel_regress.py`
   - 显式把本地 `tests/qemu_driver.py`（含 `reach_text_shell`）置于 `tests/` 老 fork 之前，导入并在
     `wait_for_prompt` 前调用 `reach_text_shell(serial_path=serial, timeout=90)`。
   - **未复跑转绿**：本轮 dark 单独复跑仍 `FAIL: shell prompt never appeared`；串口片段未见 `IB:ui-open`，
     退出触发条件未命中。属未完成项，不计入通过。

## 四、NOT DONE / 下轮接续

- [ ] ce A11/A16/N5 在退出序列补齐后复跑，确认不再 SETUP-FAIL。
- [ ] pixel 11 组复跑，定位 dark/dots/dots-hc/dots-term/tbar-keys 全背景色是「向导未退」还是
      H3/H4 surface/clip 回归（对照 dlg/corner 等通过组）。
- [ ] 若补齐退出序列后仍红，再回到产品侧查 surface 分配 / 降级 clip 路径，不改断言迁就红灯。
- 本轮未出交付 ISO；`install-boot` 第 16 门仍 NOT_RUN（H6 手工驱动复核）。
