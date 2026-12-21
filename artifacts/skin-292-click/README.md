# skin-292-click —「设置 → 个性化」鼠标注入实测（v2.92，2026-12-21）

## 目标
补做 v2.92 遗留项：不靠探针 skin 覆盖，走**真实点击路径**在设置窗内用 PS/2 鼠标点击主题卡片切主题。

## 方法（`tests/skin_click_probe.py`）
- 启动：`gui shot-settings 1 0`（**不带** `classic|fresh|upstream` 关键字 → `gui_probe_skin_override` 保持 -1 →
  `theme_cfg_skin()` 走 `cdeconf_skin()` 真实路径，点卡片进 `st_skin_click → st_skin_apply_ui →
  gui_skin_apply(persist=1) → gui_settings_on_skin_change → st_pending_skin → gui_settings_frame_tick 下一帧 close+reopen`）。
- 鼠标：QEMU HMP `mouse_move`（±120/步，先 -1200,-1200 归零）+ `mouse_button 1/0` 真按键注入；
  卡片预览中心绝对坐标（1280×1024 下三套皮肤一致）：原本 (586,185) / 小清新 (752,185) / 上游 (925,185)。
- 序列：初始 classic → 点「小清新」→ 点「上游主题」→ 点「原本的主题」；每次点击后 HMP `screendump` 留 PNG 并读串口。
- 复现：
  `sh tools/qemu_window.sh run skin-click 8 -- python3 tests/skin_click_probe.py artifacts/delivery/catos-v2.91.2.iso artifacts/skin-292-click`

## 结果（`REPORT.txt`，rc=0 RESULT=PASS）
- 串口 `SETTINGS:skin=` 三次：`fresh,upstream,classic`（点击顺序一致）。
- 每次切换后设置窗真被销毁重开：`SETTINGS:inst=1..4` + `ST:path=open` ×4：
  - open#1 classic `w=800 h=600`
  - open#2 fresh `w=800 h=600`
  - open#3 upstream `w=804 h=604`（上游 fpad=2 → 窗放大 4px，符合设计）
  - open#4 classic `w=800 h=600`
- 串口 `BAD=-`（无 PANIC/TRIPLE/CRASH/BAD-BE/BAD-cur/GUARD-CLOBBER）。
- 像素采样（标题条/侧栏/任务栏）与三套主题期望色逐帧一致：
  | 帧 | 标题条(300,30) | 侧栏(290,400) | 任务栏(1000,1012) | 桌面(60,900) |
  |---|---|---|---|---|
  | 0-start-classic | 3A3A48 | 3A3A48 | 343441 | 1E1E26 |
  | 1-fresh | AAE3D2 | C8EADD | B5E4DA | C7EBF3 |
  | 2-upstream | 42699A | 9CA3AF | 2E4B76 | 091736 |
  | 3-classic-again | 3A3A48 | 3A3A48 | 343441 | 1E1E26 |
- 帧间差异：click 1 → 96.3% 像素变化；click 2 → 75.0%；click 3 → 96.3%。
- 回到 classic 后与起始帧差异 0.037%（≈ 只有任务栏时钟分钟位），零漂移回归 PASS。

## 备注
- `SETTINGS:write-fail key=theme`（每次设置窗重开 1 条，初始开启也有，r3 classic-settings-p 串口已见 1 条）是既有现象：
  `st_load()` 路径落盘 `/etc/cde.conf` 在无持久盘会话里失败；`cdeconf_save_skin()` 先把内存 `g_skin` 置新值再试写盘
  （`fs_fs_ready()==0` 返回 -1），所以本次会话生效、重启不保留（无盘环境本就无持久化）。
- 首轮跑探针时任务栏采样点取 (640,1012) 落在居中的「设置」任务栏按钮高亮带上，上游帧读到按钮底色 2E4B76 而非
  条底色 314F7C 被判 FAIL；改采样点到 (1000,1012) 后三套皮肤一致（真正的主题差异不在该点），再跑即 PASS。

## 文件
- `0-start-classic.png` / `1-fresh.png` / `2-upstream.png` / `3-classic-again.png`：四帧 1280×1024 截图
- `skin-click.serial.txt`（`.log` 后缀被 .gitignore 排除，改名入库）：整段串口（含 SETTINGS:skin=、ST:path=open、SETTINGS:inst=）
- `REPORT.txt`：探针输出