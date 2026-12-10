# UI 设计体系（v1，2026-12-09 UI-G2）

> 适用：`kernel_v25/src/gui/*` 全部内核组件（chrome / filemgr / notepad / images / settings / browser / canvas / term）。
> 目标：把 macOS 侧的「材质层次、圆角、留白、层级、克制动效」与 Windows 侧的「明确边界、1px 分隔、紧凑行高、键盘可达」收敛到**同一套语义 token**；组件里只允许出现 token 名，不允许出现 RGB 字面量或尺寸魔法数。

## 1. 三层结构

1. **原始层**：`kernel_v25/src/gui/tokens.c` 的 `struct style` —— 唯一颜色/圆角/阴影/动效来源，每个主题（dark / light / hc）都必须给全部字段赋值。
2. **语义层**：`fg / muted / panel / bar / toolbar_bg / sidebar_bg / status_bg / preview_bg / hover_bg / sel_bg / sel_fg / line / accent / icon_*`。组件只按语义取色。
3. **组件层**：文件管理器、标题栏、按钮、输入框、滚动条、菜单等。尺寸走 8px 栅格，圆角逐组件独立声明（**取消合并**，见 §3）。

## 2. Token 表（2026-12-09 起）

| Token | dark | light | HC | 用途 |
|---|---|---|---|---|
| `bg` | `0x1E1E26` | `0xF4F4F8` | `0x000000` | 桌面/窗口底 |
| `fg` | `0xE8E8EC` | `0x181820` | `0xFFFFFF` | 主文字 |
| `muted` | `0x9A9AA8` | `0x5C6070` | `0xD0D0D0` | 次级文字、说明、占位 |
| `panel` | `0x2A2A34` | `0xDDDDE6` | `0x000000` | 窗口内容底 |
| `bar` | `0x3A3A48` | `0xC8C8D6` | `0x202020` | 标题条 / 菜单浮层底 |
| `toolbar_bg` | `0x30303B` | `0xD8D8E2` | `0x181818` | 工具栏底 |
| `sidebar_bg` | `0x23232C` | `0xE7E7EE` | `0x080808` | 侧边栏底 |
| `status_bg` | `0x26262F` | `0xE2E2EA` | `0x101010` | 状态栏底 / 表头 |
| `preview_bg` | `0x23232C` | `0xE7E7EE` | `0x080808` | 预览栏底 |
| `hover_bg` | `0x32323E` | `0xE6E6EE` | `0x303030` | hover 行 / 网格单元 |
| `sel_bg` | `0x4C8DFF` | `0x2563D8` | `0xFFFF00` | 选中底 |
| `sel_fg` | `0xF5F8FF` | `0xFFFFFF` | `0x000000` | 选中文字/图标 |
| `accent` | `0x4C8DFF` | `0x2563D8` | `0xFFFF00` | 焦点、链接、滚动 thumb、进度 |
| `line` | `0x555A66` | `0x8A8F9E` | `0xFFFFFF` | 1px 分隔 / 描边 |
| `border` | `0x555A66` | `0x8A8F9E` | `0xFFFFFF` | 块描边 |
| `icon_dir` | `0x5B9DFF` | `0x2563D8` | `0xFFFF00` | 目录图标 |
| `icon_file` | `0xBFBFCC` | `0x4E5260` | `0xFFFFFF` | 普通文件图标 |
| `icon_image` | `0x39C6B0` | `0x0E8A7A` | `0x00FFFF` | 图片/媒体图标 |
| `dot_close` | `0xE5484D` | 同 dark | 同 dark | 标题条关闭点（品牌色，取值不变） |
| `dot_min` | `0xF5B400` | 同 dark | 同 dark | 最小化点 |
| `dot_full` | `0x30B34C` | 同 dark | 同 dark | 全屏点 |

> 变更约束：**只新增字段、不改既有字段名/取值语义**。若必须改语义，提交信息 + `artifacts/nightshift/20261209-跨夜UI.md` 的「token 变更通告」必须写清旧值→新值、影响文件、调用方跟进方式。

## 3. 栅格、圆角、间距

- **8px 栅格**：布局尺寸、内边距、外边距、间距、图标网格单元均为 8 的倍数；例外仅 1px 分隔线/描边、16px 文字行高、16/32/64 图标。
- **圆角各保各（取消合并）**：`corner_tl/tr/br/bl` 逐块声明；父子不共享圆角。窗口 12、卡片/浮层 8、按钮/行 6、小标签 4。
- **防穿模**：任何子元素到父块边框的距离（父 pad + 子 margin）≥ 父圆角半径。窗口 r12 → pad 12；卡片 r8 → 内 pad 8。
- **行高**：列表行 32（用户区间 28–32 内取 8 倍数），表头 32，工具栏 48，标题栏 32，状态栏 24。
- **留白**：窗口外 pad 12、段间距 8；侧栏项左右 8、高 32；网格单元 96×96、gap 8。

## 4. 组件状态矩阵

| 组件 | default | hover | selected / active | disabled | focus |
|---|---|---|---|---|---|
| 工具栏按钮 | `panel` 底 + `line` 下边 | （保持，图标提到 `fg`） | `accent` 底/字 | `bar` 底 + `muted` 字 | 同 selected |
| 视图切换（分段） | `panel` | `hover_bg` | `sel_bg` + `sel_fg` | — | `accent` 1px |
| 搜索框 | `status_bg` 底 | `panel`（聚焦） | 光标 1px `fg` | — | `panel` |
| 侧栏项 | 透明 | `hover_bg` | `sel_bg` + `sel_fg`（当前目录） | — | 同 selected |
| 列表行 | `panel` | `hover_bg` 圆角 4，四周留 4 | `sel_bg` 圆角 4，文字 `sel_fg` | `muted` 文字 | 同 selected |
| 图标单元 | `panel` | `hover_bg` 圆角 8 | `sel_bg` 圆角 8，文字/类型 `sel_fg` | — | 同 selected |
| 表头 | `status_bg` | （点列切换排序，不另铺底） | 排序键用 `fg` | — | — |
| 滚动条 | 轨道 `bar` | — | thumb `accent` | 内容不足一屏则不画 | — |
| 菜单浮层 | `bar` 底 + `line` 描边 + elevation 3 | 行 `hover_bg` 圆角 6 | — | — | — |
| 状态栏 | `status_bg` + 顶部 1px `line` | — | 选中计数用 `fg` | — | — |

## 5. 资源管理器布局规格（720×480）

```
root(FM, r12, pad12, gap8)
├ titlebar 32    Files N + ● ● ●（gui_tbar_build）
├ toolbar  48    [<][>] 面包屑（可点） … [i|≡] [搜索 160]
├ main grow=1 ROW
│  ├ sidebar 176 / 折叠 40   位置：/ /bin /etc /samples /home [/Wtest]
│  ├ content grow            图标 96 网格（3~5 列）或列表（名称42% 大小18% 类型18% 时间22%）
│  └ preview 176             图标 64 + 名称/类型/大小/修改时间/路径
└ statusbar 24    N 项 | 已选 N | 可用 X MB | 排序 名称^ | 图标视图
```

- 列表列宽按内容区宽度百分比计算，名称列强制省略号；1280×1024 下窗口不拉伸，列宽/换行/省略按实际像素算。
- 图标视图 96px 单元：32px 图标居中 + 两行文字（名称、类型），超出省略。
- 空目录：居中 48px 目录图标 + 「此文件夹为空」+「右键可新建文件夹」。
- 右键菜单：176 宽，5 项 × 32 高，浮层 elevation 3，点击外部/Esc 关闭。

### 5.1 窗口基准尺寸：720×480（偏离设计稿 640×440）

> 立此存照：当前 FM 窗口基准为 **720×480**，早期设计稿为 640×440，二者不一致，**不静默改基准**。

- **为什么不用 640×440**：横向 640 宽扣除两侧 pad 12×2 与侧栏 176、预览 176、段间距后，内容区只剩约 264px；列表四列（名称 42% / 大小 18% / 类型 18% / 时间 22%）在该宽度下名称列不足 110px，长名/目录名会被挤压成省略号，类型与时间列也无余量。720 宽下内容区约 344px，名称列 ≥144px，四列可完整落地。
- **纵向 480 而非 440**：固定段为标题 32 + 工具栏 48 + 状态栏 24 = 104；440 高时 main 仅剩 336，按 32px 行高不足 10 行；480 高时 main 余 376，可容 11 行。
- **栅格依据**：720 = 8×90、480 = 8×60，均为 8 的整数倍，符合 §3 的 8px 栅格；640 = 8×80、440 = 8×55 同为 8 倍数，但内容容量不足。
- **变更约束**：后续若回调到 640×440，必须先收窄侧栏/预览宽度、重分配列表列宽，并在本节与 `artifacts/nightshift/20261209-跨夜UI.md` 留旧值→新值的变更记录；不得只改 `FM_W/FM_H` 常量而不更新布局规格。

## 6. 键盘可达（资源管理器）

| 键 | 行为 |
|---|---|
| ↑ / ↓ | 移动主选中（自动滚动） |
| Space | 切换当前项多选 |
| Ctrl+A | 全选 |
| Enter | 打开（目录进入 / txt 记事本 / lnk 分派） |
| Backspace | 上一级 |
| `/` | 聚焦搜索并输入过滤词，Enter 结束、Esc 清空 |
| Esc | 关菜单/对话框 → 再按关窗口 |

## 7. 检查清单（提交前）

1. `grep -n "0x" filemgr.c` 必须 0 命中（颜色只能来自 token）。
2. 新组件尺寸是 8 的倍数；`pad+margin ≥ radius`。
3. dark / light / hc 三个主题都实际看过（截图或串口断言）。
4. 1280×1024 与 1024×768 各一组全屏截图。
