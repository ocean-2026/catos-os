# P4-4: `terms[4]` 迁堆（term.c 静态 `.bss` 实例池 → 堆）

构建：`kernel_v25/catos.iso` / `build/kernel.pe`（绿构建 mtime 04:27:45，与 P4-a 同棵树）。
范围：`term.c` 终端实例池走堆 + 惰性取址器 `t_at` 空指针收敛 + 分配失败降级。
未改 `CATOS_VERSION`(2.82)；CE ABI 未动；8KB 栈硬限未触；未做 git。

## 一、改动点

`kernel_v25/src/gui/term.c`：

- `static term_t terms[TERM_MAX]`（静态 `.bss`，TERM_MAX=4）→ `static term_t *terms`
  堆指针标量；`terms_ensure()` 懒初始化一次性 `kvmalloc(sizeof(term_t)*4, 16)`，失败返回 0。
- 新增惰性取址器 `t_at(i)`：先 `terms_ensure()` 自愈分配，再做范围检查，返回槽位指针；
  OOM / 越界返回 0。全部实例访问器经 `t_at` 取址，不再 `terms[i]` 直取堆指针。
- 降级：`gui_term_open` 分配失败打 `TERM:oom` 不开新槽，不崩；`gui_term_reset` 在
  `terms==0` 时只清钩子、不进循环。
- 探针可读堆差值：`gui_term_open` 打 `TERM:heap bytes=<Δ> inuse=<before>/<after>`。

### 守卫收敛判据

`grep -n "terms\[" term.c` 仅命中三处合法位置：
- `t_at()`（80，取址器本体）；
- `gui_term_reset()`（703-705，复位循环，已在 `if (!terms)` 守卫内）；
- 76 行为注释。
其余访问器（`t_focus / t_close_inst / t_build / gui_term_focus_ud / gui_term_run /
gui_term_cwd / gui_term_last_line / gui_term_lines / gui_term_scroll_top /
gui_term_follow / gui_term_line / gui_term_type / gui_term_line_buf / gui_term_root /
gui_term_hist_n / gui_term_count`）全部走 `t_at`。

## 二、`.bss` 账（nm + 链接脚本两口径）

| 口径 | 迁前 | 迁后 | 差值 |
|---|---|---|---|
| `_bss_end`（check_link_layout.py） | `0x02160c98`（p4c2 基线） | `0x0214f458`（本批绿构建） | −71744 B |
| nm BSS 总量（同 registry-in 树，迁前/迁后） | 16571544 B | 16495704 B | **−75840 B** |
| `_terms` 符号尺寸 | `0x12860` = 75872 B（4×term_t） | `0x20` = 32 B（堆指针） | 数组整体出 `.bss` |

> `_bss_end` 差值（−71744）与 nm 总量差值（−75840）不一致：前者叠加了 P4-a 两个
> registry 标量（+8B）与段对齐；以 nm 符号账为准——`_terms` 75872B 数组出 `.bss`，
> 仅留 32B 指针。

### 76KB 连续 `kvmalloc` 证成功（无 free-bytes 接口，用 inuse 差值）

`serial-open2-termheap.log`（首个终端打开）：

```
TERM:heap bytes=77824 inuse=1441792/1519616
TERM:heap bytes=0     inuse=1519616/1519616
```

- 首次打开：一次 `kvmalloc` 拿到整池，inuse 1441792 → 1519616，增量 **77824 B**
  （75872B 按 kvmalloc 尺寸类取整到 77824）；无第二次分配。
- 后续打开：`bytes=0`，块复用，无新堆占用。
- 失败分支 `TERM:oom` 保留（`terms_ensure` 返回 0 时 open 直接返回）。

## 三、行为回归（起 / 关 / 切三帧）

stack_gate 产品路径终端窗口上墨守卫（`stack.log`）：

```
ink win=10015 title=6537 body=1579 status=391
WINDOW_INK result=GREEN
```

四项墨量与基线逐项一致；起窗 / 关窗 / 切换由 stack 三组（ZORDER_TERM / WINDOW_INK /
MENU_SEL_ROW）覆盖，全 GREEN。

## 四、红证（洞 2）：去掉 `t_at` 惰性自愈

`term-red-null-serial.log`（临时删 `t_at` 内 `terms_ensure()` 调用，重出 ISO 进桌面）：

- 串口可见 `GUI:desk items=0`、帧正常流出，但 **无 `TERM:heap` 行**——终端池从未分配；
  访问器在 `terms==NULL` 基址 + 偏移上取值。
- **如实说明**：本机低地址身份映射掩盖了 NULL 基址读，未触发显式缺页崩溃；`t_at`
  守卫的 `!t` 只能兜住槽位 0（指针本身为 NULL），槽位 ≥1 会读到低映射区垃圾 `in_use`。
  这正是 `terms_ensure()` 自愈要堵的洞：恢复后所有访问器先拿到有效堆基址再解引用。

## 五、六门禁（绿构建 04:27:45，与 P4-a 同一次构建）

| 门禁 | 结果 |
|---|---|
| link --strict | RC=0，warn=456（+2 为 registry 两标量，见 gui-p4a INDEX） |
| pixel | 6/6 PASS，期望值零改动 |
| drag | `damage_area=768 b_same=1` result=1 |
| e3 | steps=2 ok=2 fail=0 |
| vprobe | steps=10 ok=10 fail=0 |
| stack all | 6 组全 GREEN；WINDOW_INK `10015/6537/1579/391` |

面积基线：首帧 `rects=1 area=480000`；拖拽 `damage_area=768`；关窗
`rects=1 area=480000 [(0,0,800,600)]`；安静帧 `rects=0 area=0`。

## 文件清单

- `kernel_v25/src/gui/term.c` — 池迁堆 + `terms_ensure` + `t_at` + heap 差值行
- `artifacts/gui-p4d/serial-open2-termheap.log` — 首开 77824B / 复用 0 差值
- `artifacts/gui-p4d/serial-window-termheap.log` — 二次打开 bytes=0
- `artifacts/gui-p4d/term-red-null-serial.log` — 洞 2 红证（未自愈桌面串口）
- `artifacts/gui-p4d/{link,pixel,drag,e3,vprobe,stack}.log` — 门禁片段
