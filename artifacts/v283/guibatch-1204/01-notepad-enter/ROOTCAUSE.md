# T-05 记事本按回车后整屏内容消失 — 取证与根因

## 探针口径（端口 4731，`gui np05`）
种子 `alpha line\nbeta gamma\ndelta line`（32B / 3 行），依次：
行首（Home→Enter）、行中（Right×2→Enter）、行尾（End→Enter），每步转储
`len/lines/row/col/pos/dirty/full/digest/text`；最后 Ctrl+S → 关闭 → 重开比对摘要。

## 串口对照（基线 vs 修复）

| 阶段 | 基线 len/lines/digest | 修复 len/lines/digest |
|---|---|---|
| base | 32 / 3 / 431144978 | 32 / 3 / 431144978 |
| enter-home | 33 / 4 / 3727925882 | 33 / 4 / 3727925882 |
| enter-mid | 34 / 5 / 995240440 | 34 / 5 / 995240440 |
| enter-end | 35 / 6 / 63266800 | 35 / 6 / 63266800 |
| saved | — | 35 / 6 / 63266800 |
| reopen | — | 35 / 6 / 63266800（与 saved 一致） |

每按一次 Enter：`len +1`、`lines +1`，摘要按插入位置正确变化；保存→关闭→重开
摘要不变（63266800），内容一致。截图 `np05-fixed.png`：正文各行仍在，状态行
`L1/6 C1 saved`。

## 根因排查（按疑点逐项）
- **np_buf 是否被当 C 字符串**：渲染/行定位/摘要全部以真长度 `np_len` 为准，
  未按 `\0` 扫缓冲；但**编辑后缓冲末尾未补 NUL**——`np_insert`/`np_backspace`
  移位后旧 NUL 槽被覆盖，后续任何按 C 串读 `np_buf` 的路径（探针文本比对、后续
  接入方）会越过 `np_len` 读堆上脏字节。已修：两次变动后都写 `np_buf[np_len]=0`。
- **np_len 真长度**：确认 line_count/start/len、渲染切片、摘要都走 `np_len`，
  不依赖 NUL 定长。
- **末尾换行 / 无 NUL**：行模型按 `\n` 计数，尾换行多出一个空行，`np_line_start`
  回退 `np_len`，索引不越界；已核对行首/行中/行尾三种位置索引一致。
- **np_line_start/count/render 索引**：三函数均按 `np_len` 边界收口，未发现越界
  或负索引；修复后 len/lines 随 Enter 单调正确增长。

## 修复（`notepad.c`）
1. `np_insert`/`np_backspace` 变动后恢复末尾 NUL，保持“长度模型 + NUL 兜底”双保险。
2. 补 `gui_notepad_row/pos` 只读访问器，供探针核对光标行列/绝对下标。
3. 上限/保存失败显式提示见 T-06 同文件改动。

## 未闭环（如实标注）
- **头less 注入 Enter 未复现“整屏内容消失”**：基线与修复版模型长度/摘要都保留正文，
  截图正文未空白。用户现场的整屏消失未能在本批环境复现。
- **遗留嫌疑（未改动，待现场序列确认）**：`input.c` 在记事本钩子之前先判
  `k==10 && gui_desk_key_enter()`；若先前选中过桌面条目且 `desk_sel` 未随开窗清
  除，回车可能被桌面“打开选中条目”消费并叠开新窗，视觉上像正文被盖住。该路径在
  `input.c`（本批允许清单外），未在无复现证据下改动，登记待跟。
- 本树只编译 800×600 VBE24 一档；1024×768 无对应模式可启动验证。记事本列/行
  数均读活动块几何（`np_cols/np_rows_visible`），未写死分辨率。
