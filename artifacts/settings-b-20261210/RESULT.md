# B 个性化真生效 — 本轮交付（2026-12-10 14:30）

## 起止与用时
- 起：接续合并验收后；止：14:30。本轮聚焦 B 个性化，约 35 min（3 次编译 + 门禁）。
- 特殊说明：未 push；22:00–06:00 时间锁不涉及（14:30）。

## 已落地并联动（改完即重绘 + 写持久化）
| 项 | 控件 | 后端联动 | 持久化 |
|---|---|---|---|
| 主题 | 深色 / 浅色 / 高对比（3 单选） | `gui_theme_set(TOK_DARK/LIGHT/HIGH_CONTRAST)` 整树重绘 | `/etc/cde.conf` `theme=dark\|light\|hc` |
| 强调色 | 4 预设色板（沿用既有） | `pal_set_rgb` + `gui_token_set_accent` | `/etc/cde.conf` `accent=#RRGGBB` |
| 圆角 | 直角 / 圆润 / 智能吸附（沿用既有） | `gui_desk_set_shape` | `/etc/desk.cfg` `shape=` |
| 动画 | 开启 / 关闭（2 单选） | `anim_reduced(0/1)`，关闭即一帧直达 | `/etc/cde.conf` `anim=on\|off` |

## 已持久化、运行期暂未联动（值可重启保留，UI 未消费）
| 项 | 档位 | 持久化键 | 状态说明 |
|---|---|---|---|
| 字号 | 小 / 默认 / 大 | `/etc/cde.conf` `fontsize=small\|default\|large` | 内核桌面暂无运行期字号状态；值写入并重启保留，渲染未缩放。 |
| 壁纸 | 无 / 点阵 / 网格 | `/etc/cde.conf` `wallpaper=none\|dots\|grid` | 桌面壁纸图层未接；值写入并重启保留。 |
| 任务栏位置 | 底部 / 左侧 / 右侧 | `/etc/cde.conf` `taskbar=bottom\|left\|right` | 任务栏当前固定贴底；值写入并重启保留。 |

## 探针 / 串口判据（待真机帧复核）
- `setpanel-ui`：无头打开设置，回贴当前持久化值，不改动。
  串口行格式：`UI:theme=<dark|light|hc> accent=#RRGGBB font=<small|default|large> round=<0|1|2> anim=<on|off>`
- `setpanel-b <grp> <i>`：应用第 grp 组第 i 项后回贴同一行。
  分组号：0 主题 / 1 字号 / 2 壁纸 / 3 任务栏 / 4 动画。
- 验收口径：改一项 → 截图 → 重启 → 再截图，两帧对照 + 串口读回值一致；上述"暂未联动"项在界面上不渲染伪效果。

## 构建 / 门禁
- 内核 `sh build.sh kernel` RC=0；`check_link_layout.py --strict` RC=0；symtab 2453 项解析通过。
- 面板尺寸 340×520，容纳全部分组。

## 代码改动函数（settings.c）
- 状态/持久化：`st_b_load`、`st_b_state`、`st_b_txtbuf`、`st_b_n`、`st_b_row_arr`、
  `st_b_label`、`st_b_click`、`st_b_render`、`st_b_build_group`、`st_b_theme_name`、
  `st_b_readback`、`st_b_apply_theme`、`st_b_save_simple`、`st_key_eq`。
- 探针：`gui_probe_settings_ui`、`gui_probe_settings_b`（chrome.c 分发 `setpanel-ui` / `setpanel-b`）。
- 既有保留：`gui_style_set`、`st_shape_click`、`st_acc_click`、鼠标速度/样式组不变。

## 还差（未闭环，不计通过）
- A 九大类面板与每类 ≥3 真实项；C 网络真实读回；D 五组真实项；E 其余英文残留补 `trs`；
  F 八张 v2 真机帧（待 QEMU 窗口放行；序列纳入「关闭→重开」，顺带复核 D4 残字 / D3 行距 / `POS:fm` 恒 0,0 / 1280 disp_w 回写）。
- 本轮 B 尚无真机帧：`UI:` 读回值与重启后保留待实机截图复核。
