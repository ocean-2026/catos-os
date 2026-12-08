# T-2026-12-07-03 `be_text` 绘制回调重入 `con_write()` — 实测结论

判定日期：2026-12-08（SLA 12-09）
基点：`origin/main@d35880c`（`render.c` / `be_text.c` / `render_be.h` 相对 `b2294ec` 零改动）
工作树/分支：`/home/user/work/catos-cjkwrap` · `probe/cjkwrap-1207`
仪表：只加计数与面包屑，不改写控制流（baseline 版即"未修"）

## 1. 判据

`tests/conwrap_cjk_probe.py`：一次 boot → `format` → `clear` → `curl http://10.0.2.2:8123/cjkwrap.txt`（953 B，含 ≥2 倍行宽的长 CJK 行，触发两次自动换行 + 滚动）→ `--dump-screen` 逐行落盘，与 25×80 期望模型**从 footer 反向（suffix）逐字节**比对。

模型包含三段：header、body、**hint**（`text_note_cjk()` 那条 `note:` 行）、footer。hint 若不进模型，整段输出会整体错行位移 → `MODEL_MATCH=0`（20:05 那轮就是这个原因，不是屏幕坏了）。

四个判据字段：`MODEL_MATCH` / `OCEAN_INTACT`（`ocean` 计数一致且无 `?cea`）/ 伪行首 `?` / `TXT_CJK_D`（`text_note_cjk` 触发时 `con_write_n` 的嵌套深度）。

## 2. baseline（= main + 仪表，未修）

```
$ sh tools/qemu_window.sh run conwrap 5 -- python3 tests/conwrap_cjk_probe.py
--- 12-08 20:10 conwrap ACQUIRED (budget 5min)
JUDGE: MODEL_MATCH=1
JUDGE: OCEAN_INTACT=1 ocean_got=40 ocean_want=40
JUDGE: LEAD_Q spurious=[] model=[]
JUDGE: TXT_CJK_D=1 TXT_CJK_M=1
JUDGE: MODEL wide_cells=107 scrolls=4
RESULT: PASS
--- 12-08 20:12 conwrap RELEASED rc=0
serial: TXT:cjk  d=1 m=1      <- 打点于 hint 自身那次写之前：外层写正在栈上
serial: TXT:cjk2 d=1 m=2      <- 打点于 hint 自身那次写之后：max 深度 = 2  ⇒ 重入实测成立
```

**重入深度实测 = 2**（`con_dbg_write_depth_max` 在 hint 那次 `con_write` 期间到达 2），与代码面结论"重入深度恒 2"一致：`render_flush()` → `pending_wide` → `repaint_wide_only()` → `text_draw_cell()` → `text_note_cjk()` → `con_write(hint)`，全部发生在最外层 `con_write_n` 的**尾拍**（`render.c:862-885` 的 `con_flush_utf8(); render_flush();`），hint 自身含汉字，又一次走解码/宽格路径。

同时屏幕面：`MODEL_MATCH=1`（逐字节一致）、`OCEAN_INTACT=1`（40/40、无 `?cea`）、无伪行首 `?`。

即：**结构复现、现象不显**。`d≥2` 达成 ⇒ 按口径判"复现"。

## 3. 修复（延迟到外层 `con_write_n` 返回后打点）

`artifacts/conwrap-1207/fix-defer-note.patch`（3 文件 +39/−15，其中 `be_text.c` 因先加了 `cjk2` 面包屑而手工取并）：

- `render_be.h`：新增可选钩子 `const char *(*take_note)(void);`（在 `set_palette` 之后、`scroll` 之前，`scroll` 的初始化位置不变）
- `be_text.c`：`text_note_cjk()` 只置 `text_cjk_hint_pending`（**回调内不写 console**）；新增 `text_take_note()`，在 depth==0 时清除 pending、置 shown、打面包屑、返回消息串；`.take_note = text_take_note`
- `render.c`：`con_write_n` wrapper 里 `depth--` 之后 `if (con_dbg_write_depth == 0 && be && be->take_note)` 取消息再 `con_write_n(msg, len, 1)`

## 4. 修复后实测

```
$ sh tools/qemu_window.sh run conwrap 5 -- python3 tests/conwrap_cjk_probe.py
--- 12-08 20:16 conwrap ACQUIRED (budget 5min)
JUDGE: MODEL_MATCH=1
JUDGE: OCEAN_INTACT=1 ocean_got=40 ocean_want=40
JUDGE: LEAD_Q spurious=[] model=[]
JUDGE: TXT_CJK_D=0 TXT_CJK_M=1
JUDGE: MODEL wide_cells=107 scrolls=4
RESULT: PASS
--- 12-08 20:17 conwrap RELEASED rc=0
serial: TXT:cjk d=0 m=1
```

`d=0 m=1`：hint 已由**最外层写者**发射，不再嵌套；屏幕与 baseline **逐字节相同**（`artifacts/conwrap-1207/baseline/screen.txt` 与 `fixed/screen.txt` 均 `MODEL_MATCH=1`，两文件内容一致）⇒ 修复无视觉回归。

## 5. 结论

1. `T-2026-12-07-03` **复现**（结构性）：`con_write_n` 嵌套深度实测 **2**；触发链为 `text_draw_cell → text_note_cjk → con_write(hint)`，在 `render_flush()` 尾拍、`con_flush_utf8()` 之后，hint 自带汉字/宽格。
2. 该路径**未产生可观测字符损坏**（`?cea`、伪行首 `?` 均无出现）；隐患是"解码态/`pending_wide`/光标状态在写者栈上再次被改写"的时序依赖，不是必然坏字。
3. 修复已落地并实测：`d=0`，屏幕不变。判据脚本同时具备长期门资格（`--replay` 可对历史 `screen.txt` 离线重判）。

## 6. 证据文件

- `artifacts/conwrap-1207/baseline/screen.txt` — 未修屏幕（20:07 捕获，模型含 hint 后 `MODEL_MATCH=1`）
- `artifacts/conwrap-1207/fixed/{screen.txt,serial.log,model.txt}` — 修复后屏幕/串口/模型
- `artifacts/conwrap-1207/offline-selfcheck.txt` — 离线模型 9 锚点自检
- `artifacts/conwrap-1207/fix-defer-note.patch` — 修复补丁
- 串口注：baseline `serial.log` 已被 20:16 那轮覆盖，`TXT:cjk d=1 m=1` / `TXT:cjk2 d=1 m=2` 两行取自 20:10 那轮的运行输出原文（同轮屏幕已单独留档于 `baseline/screen.txt`）。
