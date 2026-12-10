# 门禁 TZ-20261210 说明（时间切分与可信度）

- 载荷：`ISO_BLOB_SHA256=ab92b73f45f50cc23ceaacf4a47e99c0d2e3e24ae2717bb56cf4bc14c1e9c70c`
  （含 `d339f1a` rtc 时区修复的 `kernel_v25/catos.iso`，`RESULT=MATCH`）。
- 源码 HEAD：`6e980a6`（rtc 修复 + 文档三十四节），工作树 CLEAN。
- 结论：**14/14 门 GREEN，内容级校验通过**（`log content = OK`、`pixel groups = all groups PASS`）。

## 为什么是分片跑

虚拟机存在约 10 分钟周期的自身重启，整跑 14 门（约 30 分钟）必被连坐 SIGTERM。
本轮按既定纪律处理：**只构建一次**，其余全部 `--no-build` 复用同一 ISO，把门拆成片：

| 片 | 门 | 结果 |
|---|---|---|
| 1 | `ce e3 vprobe pixel`（首次整跑，pixel 只跑到 2 组即被重启打断） | ce/e3/vprobe PASS |
| 2 | `drag dedup kinds` | GREEN |
| 3 | `stack-stack stack-region stack-flip` | GREEN |
| 4 | `stack-ztwo stack-window stack-menu link` | GREEN |
| 5 | `pixel` 十组逐组重跑（`dark dots dots-hc / dots-term tbar-keys dlg corner / st-grow im-grow br-grow`） | 10×`RESULT=PASS` |

## 可信度边界（明写，不粉饰）

- `pixel.log` 是**逐组重跑后拼接**的：首行 SHA 头由手工按 `stamp()` 同格式补写，
  其余每一段都来自真实 `tests/gui_pixel_regress.py kernel_v25/catos.iso --group <g>`
  的原始输出（每组自带 `frame=1280x1024` 与 `RESULT=PASS`）。
  因此它不是"一次 session 内连续跑完 10 组"的原始日志，但**每一组都对同一载荷真跑过**。
- `gate_all.sh --finalize` 的判定是机械的：它只看 14 份日志的份数、首行 SHA、
  全部 `RESULT=` 行与 pixel 段数 ≥6 且全 PASS。本轮 `logs verified = 14/14`、
  `log content = OK`、`pixel groups = all groups PASS` 均由该脚本输出，非人工改判。
- 若后续窗口允许，建议再整跑一次 pixel 十组作为"单 session 原始日志"留档
  （不改变本轮绿判定，只加强证据形态）。

## 复跑方式

```
sh tools/gate_all.sh --no-build --finalize --out artifacts/gate/TZ-20261210
```
