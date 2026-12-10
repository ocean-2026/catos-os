# #56 宿主层构建 + strict（2026-12-10 14:0x，feat/cc-bootstrap2，未占 QEMU）

## 结果
| 项 | 命令 | 结果 |
|---|---|---|
| 构建 | `cd kernel_v25 && sh build.sh iso` | **EXIT=0**，产出 `catos.iso` 12,589,056 B；`extapp/bin/cc.ce` 60,452 B / md5 `7d0b1e5b0c4a90eecd44f3e8f5c3849b` |
| 链接护栏 | `python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict` | **RC=0**，`_bss_end=0x019e9858`，与 main `0075d2f` **完全一致** ⇒ #56（4 行、只改符号复用）不影响内核 .bss/layout |
| 14 门 + 真实模式 B2 | 需 QEMU | **未跑**（等窗口，见下） |

## 注意（口径）
- `check_link_layout.py` 的用法是 `check_link_layout.py <kernel.pe> --strict`；**只给 `--strict` 不给 pe 路径**会被当作 pe 文件名传给 `nm`，抛 `CalledProcessError` 且脚本自身仍 `exit 0`——这是脚本的用法陷阱，别当成"strict 通过"。

## CC3 为什么没结果（新证据，纠正上一轮的"疑似死循环"）
- 90M 步上限那次停在 `pc=0x0200fee`，该地址在 `slen()` 的 `while (s[i]) i++;` 循环里。但打点统计（`trace_slen.py`，钩 `slen` 入口 0x2000fbb）显示：**全程只有 88 次 slen 调用，参数都正常终止**（如 `arg=0x2026b32 head=b'160\x00'`），**没有死循环**。
- 真实原因：`tests/ce_sim.py` 是纯 Python 解释执行，实测 **≈2.6 万步/秒**；134 KB 的 `cc.c` 跑完 tokenize 就需要上亿步 ⇒ 单次 1 小时以上，而且 90M 步时连 `bytes, tokens` 那行都没打印（tokenize 未完成）。
- ⇒ 结论：CC3 不是"编不动"，是**模拟器太慢**。已派子代理做 32 位原生 .ce 运行器（镜像本身就是 i386 机器码，宿主可直接跑），用它做固定点判定；在此之前 CC3 维持**未判定**。
