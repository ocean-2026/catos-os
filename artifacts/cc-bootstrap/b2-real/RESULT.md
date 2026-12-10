# B2 真实模式实跑（2026-12-08 19:19–19:22，窗口内）

命令：`sh tools/verify_bootstrap.sh --src kernel_v25/extapp/cc.c --out artifacts/cc-bootstrap/b2-real`
前置：同一轮先 `( cd kernel_v25 && sh build.sh )` 出干净 ISO，再 `check_link_layout.py --strict`。
窗口：`qemu_window.sh run bootstrap 12` — ACQUIRED 19:19 / RELEASED 19:22（rc=0，实际 3 min）。

## 结果：**RC=1（FAIL，产物缺失）**
```
[link] _bss_end = 0x019e9858  arena window = [0x02000000, 0x02800000)   strict rc=0
stage1: /bin/cc.ce /SRC/CC.C /BIN/CC2.CE
        134121 bytes, 27998 tokens / code 119171 B data 88154 B / image 207349 bytes
        OK -> /BIN/CC2.CE          [task 1 'cc' exit(0)]
stage2: /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE
        134121 bytes, 0 tokens
        [task 1 'CC2' killed: page fault at eip=0x02018eaf cr2=0x00000000]
readback: CC2.CE size=207349 md5=25b5164d54ca8798a0a21ae91a53f93e
readback: CC3.CE missing
FAIL: 产物缺失，固定点无法成立（双段编译未成功完成）
```
## 归因
- **G3（stage1 确定性）**：本轮的 CC2 与 G1/008 两次独立 stage1 的 `md5 25b5164d…`、size 207,349 **完全一致** → 确定性仍是正向证据。
- **G5（cc2 出 cc3）**：红。`0 tokens` + `eip=0x02018eaf`（历史变体 0x02018f7f / 0x0201900b），`cr3` 缺 → 空指针。
- **G6（cc2==cc3）**：NOT RUN（无 cc3，不记 FAIL 但也不许写成通过）。
- 缺的产物名：**`artifacts/cc-bootstrap/b2-real/cc3.ce`**（CC2 侧从未写出）；CC2.CE 落盘正常。
