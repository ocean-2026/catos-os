# H21 报告（2026-12-13 05:05–05:20）

基线 `a6bc120`。本轮两件：① dlg/corner 用 live 探针定性 A/B；② ce 夹具两坑修代码 +
记口径；另补 wizard-first→桌面 idle runbook。**未 push、未拷 delivery、未合 main；
05:45 后不再起 guest。**

## 1. dlg/corner 定性：**是 A（断言基线陈旧，非产品回归）**

### live 探针证据（`gui np-dlg`，1280×1024，串口 `GUI:dlgprobe`）
```
GUI:dlgprobe dlg id=10 parent=1000 layer=4000 z=0 alpha=0 role_bg=4 bg=003a3a48
           | np  id=1  parent=1000 layer=200  role_bg=3 bg=002a2a34
```
- 弹窗 `dlg`：parent=1000（桌面根），layer=4000（OVERLAY），**role_bg=4（ROLE_BAR），
  解析底色 `0x3A3A48`=58,58,72**（bar）。
- 记事本 `np`：parent=1000，layer=200（WORK），role_bg=3（ROLE_PANEL），
  底色 `0x2A2A34`=42,42,52。

### 关键一问：环带 42 是否一字节不差等于 notepad 本体色
- 新帧实测：面板 8px 环带九点 = `(42,42,52)`；notepad 体内 `(160,200)/(300,200)/(150,150)`
  = `(42,42,52)`；远处桌面 `(100,100)/(700,300)` = `(30,30,38)`。
- **环带与本体同为 `0x2A2A34`，一字节不差**；而弹窗自己声明/解析的底色是 bar `0x3A3A48`。
  环带不是面板自己铺的 PANEL 色，而是**透明 pad 角区透出下层 notepad 本体**。
- 判定：弹窗 OVERLAY 压在 np_root 上、尺寸小于 root、四角按设计透明 → **角上透出父窗本体
  是正确行为**。旧断言"角上应是桌面 `(30,30,38)` / 面板整框实心"是 **surface 合成路径
  生效前的陈旧基线**；H9 那次 PASS 很可能是 surface 还不落像素时 legacy 直画把弹窗画在
  桌面上的**假绿**。→ **判 A**。

### 断言口径更新（stack-menu 方式；容差 6、cut=8/穿模=4 计数未动）

**① 改前判据（H18 基线）**
- 面板底色取整框众数，被三颗按钮连片的 PANEL `0x2A2A34` 主导；
- 角点/边线以该众数 + 左缘描边取样为"面板墨"；
- 边线沿面板框边、只内缩 `inset=2` / `r+1`；`single-panel` 扫左内列整高。

**② 改后判据（H21/A，`tests/gui_pixel_assert.py`）**
- 面板本体色按角色取（探针 role_bg=BAR → bar `0x3A3A48`），取样**排除三颗按钮矩形**
  （`_mode_color_excl`）；
- 面板角区只按本体 BAR 色判墨；面板描边参考置空——左缘 pad 环透出下层本体，不能把
  下层色当成面板描边墨；按钮仍保留描边判据；
- 边线落在本体 pad 内缩带，跳过占据的按钮矩形；`single-panel` 改扫标题带右侧无文字列；
- 颜色容差仍 6；`cut 角=8` / `穿模=4` 计数与 `min_ratio=0.98` 未改。

**③ 为什么旧判据在新路径下必假**
surface 合成路径上屏后，弹窗下方合成层从"桌面底 `0x1E1E26`"变成"父窗 notepad 本体
`0x2A2A34`"；面板 8px 透明 pad 透出该下层。旧基线假设角区是桌面底、面板整框实心、按钮
色即面板色，在 surface 路径下必然把透底的本体色误判成面板墨。

### 复验结果（同帧离线，tol=6）
- dlg：`btn-corners-4` PASS；`single-panel` PASS（x=489 段数=1）；`no-corner-clip` PASS
  （外切点落面板内=0）；`pad-min` PASS。**dlg 4/4 GREEN**。
- corner：`cut 角未切=0`、`穿模=0`、角点非墨 PASS；**残留**：边线占比 lft 0.867（标题
  左对齐字形在左缘线占 2px）、bot 0.974（1px AA），未达 0.98。这是"实心圆角矩形边线扫描"
  对"标题+按钮复合面板"的旧模型残差，**不是产品缺陷**；未降阈值硬过。下一轮可把面板边线
  扫描的文字字形（fg 白）剔出缺口统计。

证据帧：`artifacts/render-1212/corner-regression/H21-dlg-A.png`；探针串口
`H21-dlgprobe-serial.log`；对照 `H9-dlg-pass.png` / `H19-corner-now.png`。

## 2. ce 夹具两坑（代码已改；本轮 NOT RUN(夹具)，未跑 600s 门）

复核 `shell.c` 后，内核自启有两处，原夹具只剥了目录：
1. **`/etc/autoexec/` 目录**（8.3 AUTOEXEC，`AUTOSTART_DIR`，shell.c:9158）：一行一条命令
   的脚本，逐个文件标记删除——原 `strip_autostart` 已做。
2. **`/etc/autostart` 单文件**（`autostart --install gui` 写入，shell.c:9348）：一行 `gui`。
   原夹具只认 AUTOEXEC 目录前缀，**漏删这个文件目录项**。

### 改动（`tests/crash_attack.py`）
- `strip_autostart()`：遍历 ETC 目录项，区分 AUTOEXEC 子目录（attr 0x10，链内删脚本）与
  autostart 文件（attr≠0x10，名前缀 AUTOSTAR，直接删 ETC 内目录项）；两者都缺时不再提前
  return（向导首跑由内核 built-in wizard-first 分支进 GUI，不落盘，缺目录项不算失败）。
- `run_one()`：退向导/auto-gui 后起手先 `cd /`，强制一次根目录查找，再发 `run /bin/...`，
  规避 cwd/目录项缓存陈旧导致的 resolve -2。

### 下次怎么一次过（未验证，如实记）
- 当前种子盘 ETC 簇只有 `.`/`..`，gui 入口是 wizard-first 内核分支，不是盘内自启；夹具删
  目录项是防御性兜底。
- 600s 门本轮 05:45 前来不及跑，记 **NOT RUN(夹具)**，既不挂 FAIL 也不当绿。下次：
  ① 用已安装盘或先走完向导装盘，避免 wizard-first 反复弹向导；② 起手 `cd /` 后先 `ls /bin`
  确认目录项新鲜，再 `run /bin/atk_pipe.ce`；③ 若仍 -2，查内核 FS 目录项缓存是否需要
  显式 rescan/重挂卷（当前未见该 shell 命令，待补）。

## 3. dark 口径
NOT RUN(夹具)，不计 FAIL：wizard-first 空盘会话到不了桌面 idle（见
`install-boot-run.md` 第七节）。产品不动。

## 4. 门禁口径
- **15 门 = 13/15**（沿用 H18/H20 已取证的 13 GREEN）。
  - GREEN 13：e3 vprobe locktest drag dedup kinds stack-stack/region/flip/ztwo/window/menu link。
  - dlg 组本轮改口径后 4/4 PASS；corner 组 cut/穿模/角点 PASS，边线占比残差未过（旧模型，非回归）。
  - dark NOT RUN(夹具)；ce NOT RUN(夹具)。
- install-boot：**GREEN**（新 payload 三路径，见下）。

## 5. 产品探针 + 构建 / ISO / install-boot
- 产品改动仅 `notepad.c`：新增 `GUI:dlgprobe` 归属探针（parent/layer/z/alpha/role_bg/解析底色），
  与既有 `dlggeom` 同属诊断打点。`bss_end=0x01a2dc68` 未变，strict RC=0。
- 本轮**重建** scratch ISO（产品探针进了 kernel.bin）：
  - `artifacts/iso-scratch/catos-v2.83.24.iso` 12,691,456 B；
  - 整镜像 sha256 `c04024653110c0f46a20919cdecb506345fe1dfb6f1bb78cc1e6a496d0cbd4dc`；
  - payload（kernel.bin）sha256 `ef52ca8daa40200b454baa410649a8159fbe2f31f7ac643507a98564f3265687`，
    1,924,440 B。
- install-boot fresh 三路径 GREEN，证据 `artifacts/gate/H21-install-boot/`：
  stepA `iso-grub` `install-ok`；stepB `disk-stage1` `installed-shell`；stepC `disk-stage1`
  accent `#f85149` 持久化。`RESULT = GREEN`。
- ISO 未进 `delivery/`，未 push；QEMU 已清，临时盘已删。

## 6. 约束复核
- 只 commit 不 push、不拷 delivery、不合并 main；未改断言阈值/角切计数；未验证项标 NOT RUN。
