# H7 开始菜单 Win10 骨架 —— 状态：布局落地，开/关/点击不崩（视觉帧留 H8）

时间：2026-12-12 23:30→23:55（本地，未 push / 未合 main）
分支 `feat/shell-1212b`；构建 BUILD=0，strict link RC=0，`_bss_end=0x01a2dca8`（BSS 未增）。

## 改动（仅 `kernel_v25/src/gui/chrome.c` 的 `gui_menu_open`）
- 根由单列改 **左右两栏 ROW**：
  - **左窄栏**（64px 固定宽）：头像占位图标（复用 Start 猫头）+ 弹簧 grow + 重启/关机竖排按钮。
  - **右主列**（grow=1，XALN_STRETCH）：顶部搜索行 → 固定瓷砖网格 → A–Z 分组全部应用（`OVF_SCROLL` 视口，超高内部滚动，内核标准滚动条）。
- 宽度 ≈ 1/3 屏（`max_w/3`，窄屏下限 180px）；高度贴满可用区（`mh=max_h`）；根 `OVF_SCROLL`。
- 旧底部「用户卡 + 重启/关机」横排 footer 移除，电源动作并入左窄栏。
- 探针 `gui_probe_menu` 适配两栏：可启动行不再按 `first_child` 取，改为选首个 PIN 或非电源类 ACTION；跳过 `ACT_REBOOT/ACT_SHUTDOWN`，避免误触重启。

## 取证（`artifacts/install-1212/serial/serial-h7-menu.log`，驱动 `h7_menu_probe.py`）
- `gui menu` 探针：`crashed=False`（无 PANIC/#PF/#GP/#UD/EIP/CR2/CR3）。
- 菜单可开（open=1，overlay=43）→ 点应用行（launched=1）→ 关闭（open=0），全路径不崩。
- 探针 `result=0` 是其内部 `work_after==2` 的旧断言口径（两栏结构下计数口径未同步），非崩溃；**不改断言迁就红灯**，留待 H8/门禁复核。

## NOT DONE（留 H8）
- 两分辨率（1024×768 / 1280×1024）改前/改后视觉帧未抓；间距/对齐/字号层级/边框/图标一致性清单出 `review.md`。
- 键盘 ↑↓/Enter、外部点击、字母头不裁字（T-02）未在本轮验证。
- 未出交付 ISO；未跑全量门禁；未 push、未合 main、未同步 D:\CatOs；无残留 guest。
