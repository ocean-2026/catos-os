# 阶段 1 交付 —— 可交互宿主原型（零 QEMU，2026-12-06）

> 目标：把原型从"能出帧"推到"能交互"。四件事全部落地，**16 张帧 + 可重跑脚本 + 断言数字**。
> 全程未起 QEMU、未跑门禁、未改 `kernel_v25/src`（本轮只写 `artifacts/` 与 `docs/`）。

## 0. 怎么跑

```bash
cd artifacts/browser-20261206/05
python3 browser_proto.py --selftest            # 全场景出帧 + 断言（约 16s）
python3 browser_proto.py --scenario tabs       # 只跑一组：events|tabs|scroll|placement
python3 browser_proto.py --frame --scroll 896  # 单帧
cat proto-report.json                           # 机器可读的断言结果
```

- 块树：`tools/blkhtml/html2blk.py`（冻结工具链，布局口径与内核 CE 通道同源）
- 绘制：`tools/blkhtml/preview.py`（圆角掩码/shadows 复刻 `paint.c`）
- 本脚本只补：事件循环、命中测试、多标签模型、视口平移、合成层（滚动条/光标）

## 1. 四组证据

### G1 事件循环 + 命中测试（`--scenario events`）

| 帧 | 内容 |
|---|---|
| `01a_events_idle.png` | 初始：1 标签，地址栏未聚焦 |
| `01b_events_addr_focus.png` | 点地址栏 → 聚焦清空 → 注入 `catos.local/docs`，光标（2×16 accent）落在 x=318 |
| `01c_events_navigated.png` | 回车提交 → 页面/标题/状态行全部换掉，历史 +1 |
| `01d_events_back.png` | 点 Back → 回到上一页（历史指针回退，不压栈） |

- 命中探针 **9/9 通过**：标题三钮（min/full/close）、标签、`+`、Back、Fwd、地址栏、内容区、状态行。
- 事件注入用**归一化坐标**（0..1000 覆盖 736×528 整帧），`N()/unN()` 两个方向都可逆。

### G2 多标签数据模型（`--scenario tabs`，`BR_TAB_MAX=3`）

| 帧 | 内容 |
|---|---|
| `02a_tabs_1.png` | 1 标签 |
| `02b_tabs_1_docs.png` | 标签 1 导航到 docs（历史=2） |
| `02c_tabs_1_scrolled.png` | 标签 1 自己滚了 4 格（4×3×16=192px） |
| `02d_tabs_2.png` | `+` 新建标签 2（自有 URL/历史/滚动位=0） |
| `02e_tabs_3_max.png` | `+` 再建标签 3，到上限 |
| `02f_tabs_activate_1.png` | 点标签 1 → 回到 docs，**滚动位仍是 192** |
| `02g_tabs_after_close.png` | 点标签 2 右端 `x` → 关闭，标签数回到 2 |

断言（全部 OK）：
- `max3`：已 3 个时再点 `+` 不新建
- `hist-independent`：标签 1 历史长度 2 且文档是 docs
- `scroll-per-tab`：切走再切回，`scroll` 仍是 192（>0）
- `other-tabs-untouched`：历史长度 `[2,1,1]`，互不污染
- `close`：关闭后剩 2 个

### G3 视口平移（`--scenario scroll`）

| 帧 | 内容 |
|---|---|
| `03a_scroll_top.png` | 78 行长页，顶部（内容 extent=1312px = 3.15 屏） |
| `03b_scroll_1screen.png` | 滚轮 9 格 → scroll=432（一屏） |
| `03c_scroll_bottom.png` | 继续滚到底 → scroll=896（= extent-416） |

断言（全部 OK）：
- `chrome_diff top=0 bottom=0`：视口以上（标题/标签/工具条）与以下（状态行）**逐像素 0 变化**
- `viewport_diff=360` 行：内容确实动了
- `sb_diff=264` 行：滚动条拇指跟着移动（thumb 132px，落到 364..495）
- `wheel_on_toolbar_ignored=True`：滚轮落在工具条上不滚——因为按 `input.c:274-277` 的**父链查找**，工具条下面没有 `OVF_SCROLL` 祖先

### G4 口径回灌（`--scenario placement`）

| 帧 | 内容 |
|---|---|
| `04a_desktop_1024x768.png` | 736×528 窗口落在 (24,40)，1024×768 桌面 |
| `04b_desktop_800x600.png` | 同一窗口落在 800×600 桌面：右侧余 40px、底部余 32px |

参数表 diff 已写回 `docs/developer/93-设计规格/gui/browser-v2.md §2.4`（视口 420→416、窗 536→528、四条带统一 24、按钮 48→56、标签 gap→0、内容宽 704→688、卡片满宽→640 内缩）。

## 2. 三条硬发现（都是本轮"跑到墙上"才发现的，已回改设计）

1. **8pt 量化不可绕过**：`html2blk` 把 20/22/18 全抬成 24、420 抬成 424、位置全对 8 取整。→ 设计值统一 24/24/24/416/24，窗高 528。否则原型和内核必然对不上。
2. **`flush_rule` 会把贴边侧圆角归零**：满宽 688 卡片实测 `flush_sides=['L','R'] → radius={0,0,0,0}`、`stroke.sides=['R','B']`（连描边都只剩两条）。→ 页面卡片必须左右内缩（原型取 640，各缩 24）才拿得到四角圆角 + 四边描边。这条已写进规格 §4.4，是阶段 2 排版页面的硬约束。
3. **预览器不裁剪**：`preview.py` 只在根帧边界裁剪，没有逐块 clip，滚动时内容会糊到标题/状态行上；且负坐标会被绘制层夹到 0（滚出顶部的 50 行全叠在第 0 行）。→ 原型改成**双通道合成**：chrome 一条、内容一条（平移 + 先剪掉完全出界的子树），只在视口矩形内拷像素——这正是内核 `paint_trans_push` + 裁剪框的等价实现，所以"chrome 不动"是通道性质而不是断言凑的。

## 3. 与内核口径的对应关系（阶段 2 照这个搬）

| 原型实现 | 内核对应 | 证据 |
|---|---|---|
| `hit()` 矩形命中 + `hit_node()` 树级命中（深者优先） | `input.c` 块树命中 | `input.c:274-277` |
| `scrollable_ancestor()` 沿父链找 `overflow=="scroll"` 且滚动条可见 | 同一段父链逻辑 | `input.c:274-277`；`sb.c:44,99-120` |
| 滚轮一格 = 3 行行高（48px） | `sb.c` 滚轮步长 | `sb.c:99-120` |
| 内容整体平移、chrome 不动 | `paint_trans_push(scroll_x,scroll_y)` | `paint.c:1366-1378` |
| 视口矩形内合成 = 裁剪 | `OVF_SCROLL` 视口裁剪 | `block.h:46-49` |
| 卡片 `radius={8,8,8,8}` + 四边 stroke | `blk_spec.corner_tl/tr/br/bl` + `border_sides` | `block.h:162` |
| 标签 = 窗口内一条 ROW，非 registry 实例 | 窗口仍只 `inst_register` 一次 | `browser.c:1321` |

## 4. 已知限制（不是 bug，写清楚免得阶段 2 踩）

- **每帧 2 次全量绘制**（chrome + 内容），736×528 约 1.0s/帧——原型性能不代表内核；内核是 C + 增量脏区。
- **完全滚出的块不画**：靠 `prune_outside` 剪枝。若滚到"卡片半截在视口上沿"，卡片会被整块剪掉（因为负 y 会被绘制层夹到 0）。对齐到 16px 的滚动（48px/格）不会出现半行，所以只影响卡片这种非 16 倍高的块。
- **滚动条宽度是假设值**（6px + 预留 16px），真机要按 `sb.c` 核；若是浮层，内容宽可回到 704。
- **字体度量用的是冻结字形表的 8px 网格**，与内核同源，所以"字符数 → 像素宽"可以直接算，不需要实测字宽。
- 原型不做 CSS 级联、不做 inline 混排、不做图片解码——这些都属阶段 2 的 `browser.c`，不是原型职责。

## 5. 进阶段 2 还缺什么（按阻塞程度排）

1. **QEMU 窗口**（唯一硬阻塞）：14 门 + 真机像素断言只能在窗口里做。当前窗口被 GUI/自举/清账三条线占着，本线排在它们之后；**在此之前阶段 2 的代码可以写、可以构建，但不能声称通过**。
2. **`sb.c` 三个数**：track 宽、是否 overlay、滚轮步长是否真是 3 行。拿到后改 `SB_THICK`/`SB_RESERVE`/`LINE_W` 并重跑 G3（帧必须仍然 chrome_diff=0）。
3. **`browser.c` 重构脚手架**（已在 `feat/browser-v2` 分支备好，见该分支提交）：`br_win_t/br_tab_t`、新常量、8 个待实现函数的签名与注释；阶段 2 在窗口可用时直接往里填。
4. **宿主动画/事件循环不是内核代码**：阶段 2 里"切标签重建树"的耗时要用真机串口 `BROWSER:parse ms=` 复核（原型里是 Python，没有参考价值）。
