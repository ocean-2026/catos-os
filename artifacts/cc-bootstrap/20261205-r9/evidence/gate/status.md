# R9 门禁状态（`gate_all.sh --no-build`，复用本次唯一一次 `build.sh iso`）

- 最终 kernel.pe payload sha256：`4803fd447c7329d026139bab3c7f570020ff0ff5134767c8f54db45ce438217b`
- 日志核对：**14/14**，`RESULT = GREEN`，gate_all 退出码 0。

| # | 门禁 | 结果 |
|--:|---|---|
| 1 | ce | GREEN |
| 2 | e3 | GREEN |
| 3 | vprobe | GREEN |
| 4 | pixel | GREEN |
| 5 | drag | GREEN |
| 6 | dedup | GREEN |
| 7 | kinds | GREEN |
| 8 | stack-stack | GREEN |
| 9 | stack-region | GREEN |
| 10 | stack-flip | GREEN |
| 11 | stack-ztwo | GREEN |
| 12 | stack-window | GREEN |
| 13 | stack-menu | GREEN |
| 14 | link | GREEN |

- `check_link_layout.py --strict`：**RC=0**（`../strict.txt`）；仅有既有 arena-window static 告警（非失败项）。
- 本轮只构建一次 ISO；门禁 `--no-build` 复用，未二次构建。
