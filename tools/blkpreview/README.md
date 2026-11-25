# blkpreview — CatOS 块树离线预览工具

为块化 GUI 设计迭代提速的**单一真源**离线工具：同一份块树规格（JSON / 极简 YAML）
既被本工具渲染成可双击打开的静态 HTML，又通过字段映射直接对应内核 `blk_spec` 与
CE 声明式通道（槽 72–76）。**不维护第二套 UI 定义**：禁止再手写静态 mockup，也
禁止在 CE 侧另起一套平行描述。

本线只做离线文本工具：不改 `kernel_v25/` 任何源码，不引入浏览器 / 网络依赖到
CatOS 运行时，不占新 CE 槽，不碰 ISO 与版本串。

## 目录

```
tools/blkpreview/
├── blkpreview.py      # 规格 -> 单文件静态 HTML（CSS/SVG 全内联，无外链）
├── check_spec.py      # 机器校验：网格 / 贴边角 / 描边投影 / 越界 / 文本放下
├── core.py            # 加载、归一化、贴边判定、文本度量、超椭圆路径（共享层）
├── schema.json        # 规格字段 ↔ blk_spec ↔ CE 槽 72–76 对应关系表
├── specs/             # 样例块树（取自现有 UI 真实结构）
│   ├── settings.json
│   ├── startmenu.json
│   └── notepad.json
├── tests/             # 故意写坏的负例（校验器必须能 FAIL）
│   ├── bad-radius.json    # 贴边角圆角
│   ├── bad-bounds.json    # 子块越界
│   ├── bad-grid.json       # 8pt 网格未对齐
│   └── bad-text.json       # 文本放不下
├── out/               # HTML 产物目录（.gitignore，不进仓库根）
└── make.sh            # 一条命令：校验 + 生成全部样例 HTML
```

## 快速开始

```sh
# 校验全部样例规格（RC=0 才算通过）
python3 tools/blkpreview/check_spec.py tools/blkpreview/specs/*.json

# 出单个预览 HTML
python3 tools/blkpreview/blkpreview.py tools/blkpreview/specs/settings.json \
        -o tools/blkpreview/out/settings.html

# 一条命令跑完校验 + 生成全部样例 HTML
sh tools/blkpreview/make.sh
```

产物为独立静态 HTML：CSS 与 SVG 全部内联，无外链、无脚本运行时依赖，双击即可在
浏览器打开。SVG 内的 `http://www.w3.org/2000/svg` 只是 XML 命名空间标识符，
`url(#shadow-*)` 是内部滤镜引用，均不发起网络请求。

## 怎么新增一份规格

1. 复制 `specs/notepad.json`（结构最简），在 `specs/` 下新建 `<name>.json`。
2. 按 `schema.json` 填字段：`id / kind / rect / padding / layout / fill /
   stroke / radius / shadow / text / font / children`。
3. 跑 `check_spec.py <新规格>`，直到 RC=0。
4. 跑 `make.sh` 重新生成全部 HTML，在 `out/` 里肉眼复核。
5. 内核侧实现时，按 `schema.json` 的映射表把同一份字段落成 `blk_spec` 并经
   槽 72 `blk_commit` 提交；**不要**在 C 代码里再写一套几何 / 颜色常量。

YAML 仅支持极简子集：块式 mapping / 列表 / 标量（整数、浮点、bool、null、
引号或纯字符串）；不支持 flow 集合（`{a: 1}` 内联写法）。需要复杂结构请用 JSON。

## 单一真源约束（红线）

- **新增 / 修改 UI 只改规格文件**。预览器读规格，校验器判规格，内核 build()
  按同一份 `blk_spec` 提交描述；三处同源。
- 禁止手写静态 HTML mockup 与规格并存；禁止在 CE 应用 / 内核模块里硬编码
  第二份块树几何或配色。
- 颜色一律走令牌角色（`fg/bg/panel/bar/border/line/accent`），不在规格里
  散落硬编码 RGB；显式 hex 仅用于预览器主题对照。
- 字段扩展必须先回填 `schema.json`，再在预览器 / 校验器 / 内核三处同步。

## 与内核侧同步流程

1. 规格先行：在 `specs/` 定稿块树与几何，`check_spec.py` 全绿。
2. 对齐评审：按 `schema.json` 的「CE 对应」列核对 `ce_blk_rec_t` 字段
   （`id/parent/kind/layer/req_w/req_h/text_off/pix_off/pix_w/pix_h/res`）。
3. 内核第 N 轮实现：`build()` 产出同名 `blk_desc`，diff 提交走槽 72；
   事件轮询槽 73，图像资源槽 74/75，文本度量槽 76。
4. 回归：内核重建后的块树几何必须与规格 `rect` 一致（投影幂等，规格 §9.1）。

## 校验规则（check_spec.py）

| 代码 | 规则 | 口径 |
|------|------|------|
| G1 | 网格对齐 | `rect x/y/w/h` 落在 4pt 网格（8pt 主网格半档，G2 §4.1）；`padding/gap` ∈ {0,2,4,8,12,16,24}；`font scale` ∈ {1,2} |
| R1 | 贴边角半径为 0 | 量化后坐标与父内容区边界**精确相等**（容差 0），相邻两侧所夹圆角必须为 0（§14.1） |
| S1 | 贴边侧不描边 | 共享边只画 1px 分隔线，各自贴边侧描边省略（§14.3） |
| S2 | 贴边侧不投影 | 阴影只出现在自由边外侧（§14.3） |
| B1 | 子块不越界 | 子块矩形落在父内容矩形内（扣除 padding，容差 0） |
| T1 | 文本放得下 | 按 8×16 位图度量（ASCII 8px、CJK 16px、行高 16×scale），宽高均不超内容矩形 |

## 负例证据（校验器必须能 FAIL）

`python3 check_spec.py tests/bad-*.json` 实际输出（RC=1）：

```
[FAIL] tests/bad-bounds.json: 1 项违规 / 3 块
  - #2 (rect) [B1] x=100 越出父内容左边 168
[FAIL] tests/bad-grid.json: 2 项违规 / 3 块
  - #1 (column) [G1] x=13 不在 4pt 网格线上（8pt 主网格的半档）
  - #2 (rect) [G1] x=21 不在 4pt 网格线上（8pt 主网格的半档）
[FAIL] tests/bad-radius.json: 2 项违规 / 3 块
  - #2 (row) [R1] 贴边角 tl 半径=8 必须为 0（贴边侧: L,T）
  - #2 (row) [R1] 贴边角 bl 半径=8 必须为 0（贴边侧: L,B）
[FAIL] tests/bad-text.json: 1 项违规 / 3 块
  - #2 (text) [T1] 文本宽 112px > 内容宽 40px（'Too long label'）

汇总: 通过检查项 209, 违规 6
RC=1
```

三类必查违规各有覆盖：贴边圆角（R1）、越界（B1）、网格未对齐（G1）；
另附文本放不下（T1）。

## 样例统计与产物路径

| 规格 | 来源内核文件 | 块数 | 通过检查项 | HTML 产物 |
|------|--------------|------|-----------|-----------|
| settings.json | `kernel_v25/src/gui/settings.c` | 18 | 411 | `out/settings.html` |
| startmenu.json | `kernel_v25/src/gui/chrome.c`（`gui_menu_open`） | 10 | 226 | `out/startmenu.html` |
| notepad.json | `kernel_v25/src/gui/notepad.c` | 7 | 151 | `out/notepad.html` |

合计 35 块，788 项检查全部通过。

> **settings 8 分区说明**：当前内核 Settings 仅 Appearance 一组选项；规格中
> Appearance / Display / Input / Sound / Network / Storage / About /
> Accessibility 八个分类为**目标结构，规格先行，待内核第 4 轮对齐**（见
> `meta.source` 标注）。

## 渲染口径（与 G2 / §14 对齐）

- 连续曲率：超椭圆 path，指数 n≈5（G2 §3.1）；逐角半径 `radius.tl/tr/br/bl`，
  贴边角渲染侧兜底强制为 0（违规由 R1 报出）。**不使用普通 border-radius 糊角**。
- 共享边：兄弟块紧贴处只画 1px 分隔线（取 border 色），不画双线。
- 双层柔和阴影：接触阴影 (0,1,2) + 投影 (0,3,6)；贴边侧取消；仅 OVERLAY /
  TOAST 用 dual，WORK 卡片用 contact。
- full-bleed 例外：`bleed: true` 的块贴父外框，不吃父 padding（§14.2）。
- 几何基线：800×600、24bpp；预览 HTML 按同坐标 viewBox 出图。
