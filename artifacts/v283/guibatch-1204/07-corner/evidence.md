# T-2026-12-04-07 标题栏随父窗圆角收口（Calm 主题）

## 现象
Calm 主题下父窗圆角，标题栏（贴父窗上/左/右三边）被 `flush_edges()` 判成贴边方角，
矩形标题栏在父窗圆角处露出尖锐直角。App 主题整窗走直角路径为既有设计，不在本项改动范围。

## 根因
`paint.c` `corner_ris()`：顶部贴边（`ft`）的子块，上两角直接用 `corner_ri(base, 贴边)`
判成方角（`corner_ri=-1`），未继承父窗角半径档。

## 修法（`kernel_v25/src/gui/paint.c` `corner_ris()`）
顶部贴边子块的上两角，改取父块 `gui_corner_resolve(parent, 0/1)` 的半径档；
父角方角（-1）时回落本块贴边方角。半径档走既有 `gui_corner_resolve()` / round snap
同口径，不硬编码半径，不改 ABI、不改版本号。

## 取证（探针 `gui batch-corner`，端口 4732，calm 主题，记事本窗口）
令牌：bg=1E1E26 panel=2A2A34 bar=3A3A48 accent=4C8DFF。

### 1024×768 修复前（before-1024-serial.log）
- `root 140,64,520,328 bar 144,68,512,24 root_ri tl=3 tr=3 bar_ri tl=-1 tr=-1`
  （-1 由内核以无符号回显为 4294967295）。
- TL/TR 角区 r4/r5 第 4–5 列出现标题蓝 `4C8DFF` 直角侵入圆角区。

### 1024×768 修复后（after-1024-serial.log）
- `root_ri tl=3 tr=3 bar_ri tl=3 tr=3`（标题栏上两角继承父窗 ri=3）。
- TL/TR 顶行 r0 为背景 `1E1E26`；r4/r5 角区为 panel `2A2A34` 与边框/梯度混合，
  无 `4C8DFF` 蓝色尖角。

### 800×600 修复后（after-800-serial.log，`GFX_MODE=800x600` 构建）
- `root_ri tl=3 tr=3 bar_ri tl=3 tr=3`；角区 r4/r5 同为 `2A2A34`，无蓝色侵入。
- 窗口几何与 ri 档在两分辨率一致，继承逻辑不随分辨率变化。

## 回归
- `gui batch-menu`：`desktop=1 taskbar=1 window=1 inside_kept=1 result=1`（T-11 仍绿）。
- `gui tbar`：`bg=FFFFFE noborder=1 nofill=1`（T-10 W3 断言仍绿）。
- `sh build.sh kernel` / `sh build.sh iso` RC=0，链接 strict RC=0。

## 未闭环 / 边界
- 800×600 修复前对照未单独构建取证；800 修复后与 1024 修复后数据一致，继承口径与分辨率无关。
- App（custom）主题整窗/控件走直角路径，软底与圆角在该主题呈直角，为既有设计；
  若验收要求 App 主题也显式圆角，需另行确认口径。
- 部分 screendump PPM 偶发未落盘，像素级结论以串口 hex 矩阵为准，PNG 为辅助。
