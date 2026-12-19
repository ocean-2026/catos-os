# CatOS v2.91 子代理交付交接说明（2026-12-19）

> 本说明由实现子代理填写，供父代理收口与独立功能/审美验收使用。结论以本仓库已落代码与 `artifacts/gate/v291-smoke/serial.log` 为准；**21 门 + install-boot 全量复跑与 QEMU 实拍截图尚未在本轮完成**，未跑过的门不宣称 GREEN。

## 版本 / 载荷

- `CATOS_VERSION 2.91`（`kernel_v25/include/catos_version.h`）。
- 交付 ISO：`artifacts/delivery/catos-v2.91.iso`，12,814,336 B，sha256 `5a464a10a1dad68e96a627915e36e5aacc33cd4ba7b5ca36f6f84c86a09701a2`。
- payload `kernel.bin`：2,047,096 B，sha256 `8a0ca82767074d601a5b84d72b9972a26d8eddb705634452f083eb095e77f8eb`；`tools/verify_iso_payload.py` = **MATCH**（offset 10,725,376 / size 2,047,096）。
- 本地 `sh build.sh iso` 干净编译链接通过（fixedpoint convergence OK、symtab 2841 全解析、layout OK）。

## 逐条需求落地与验证证据

### 需求1 鼠标降级为纯色块（消除频闪源）
- `src/be_vbe24.c`：删除 `MC_ARROW/MC_ARROW_W` 两套精灵位图，指针改为 10×10 单一纯色块 `MC_COLOR=0xFFFFFF`。
- 坐标、命中、点击目标语义不变；底层存底还原保留（防移动留痕）；静止帧沿用 v2.90 still-skip。箭头描边/轮廓与影子回拷合成等频闪源随精灵移除。
- 证据：本地构建通过；尚需 QEMU 实拍确认桌面静止指针无闪。

### 需求2 开机动画卡顿热点定位与优化（部分完成）
- 热点定位（`src/gui/bootui.c`）：① 扫描光束逐像素 `bu_blend_px` 读回 `gfx24_getpx`；② 柔光背光 8 环 `fill_round_rect`；③ 猫头 15×16 单元格逐帧重涂。
- 既有设计：4 个 `BLK_FREE` 自绘块（猫眼/猫头/字标/页脚）各自脏矩形，84 帧 × 50ms 契约与单调性未放宽。
- 未做：离线静态像素缓存重写；帧耗时实测（待可渲染环境打点）。属遗留项，本轮未盲改像素基线。

### 需求3 多 CatOS 扫描选择菜单
- 新增 `src/bootscan.c`、`include/bootscan.h`：`part_scan` 枚举各 ATA 盘 FAT32 分区 → 临时槽位 probe 卷 → 探测 `/etc/install.ok`（兜底 `/etc/passwd`）。
- 0 安装回落默认卷；1 台自动选；多台 VGA 键盘菜单（↑/↓/Enter，Esc 回默认）。选择结果经 `bootscan_choice()` 发布，`src/fat.c fat_probe()` 优先挂载所选卷为根，真实影响后续挂载/启动系统。
- `src/shell.c` 启动链调用 `bootscan_discovery()` + `bootscan_menu()`。
- 证据：裸 ISO 冒烟 `BOOTSCAN: installs=0`（无安装盘走默认卷）；多磁盘真实安装场景的选择/挂载效果待 QEMU 验证。

### 需求4 选择后直入桌面
- `src/gui/bootui.c gui_boot_login_flow()`：首启 pending 态跳过登录卡片，直接 `gui_session_login("system")` 免密进桌面；完成态才走登录界面。
- 桌面会话切换路径（既有注销/切换入口）未删除。

### 需求5 / 新1 / 新2 system 用户、初始化、隐藏可见性、口令加固
- **新1 种子只留 system**：`src/user.c user_seed_default()` 仅 `user_add("system", UID_SYSTEM(2), 0, "/sys", "/bin/shell.ce", CAP_ALL)`；历史 root / 普通预设账号不再创建。
- **事务化首启状态**：新增 `src/initstate.c`、`include/initstate.h`。状态文件 `/etc/init.state`（`phase=pending|done`）；写盘先 staging `/etc/init.state.tmp` 再交换终态标记；断电/中断仍留 pending，下次开机重演。`initstate_init()` 在用户库加载后调用并播种 pending。
- **完成条件**：存在非 system 账号且某账号已设口令；`initstate_maybe_complete()` 在 `useradd`/`passwd` 后判定，满足则 `initstate_commit_done()` 落 done 并把 system 置隐藏（`user_set_hidden`）。
- **隐藏可见性**：`user_rec_t.hidden` 持久化（passwd 第 8 列，缺省 0，向后兼容老文件）；`user_is_hidden/user_set_hidden/user_visible_for/user_resolve_visible`；隐藏账号仅 root / CAP_ALL 可见，低权限枚举、解析、登录全拦。`lsuser`、登录列表、`su/login` 同源过闸。
- **新2 口令哈希 + 空密码绕过修复**：口令落库走 `$C$` SHA-256 / `$S$` legacy 128/32 位哈希，不存明文；`user_check_pw()` 空口令账号**只接受空输入**（非空拒），修掉“任意输入都能进”的短路；GUI `bu_login_submit()` 同口径（开放账号仅 `s_login_pw[0]==0` 通过，已设口令走哈希）。
- **电源闸门收口**：`src/power.c sys_shutdown()` 入口首启 pending 拒绝，串口 `SHUTDOWN: result=refused reason=init-pending`；SAK GUI 面板（`gui/sak.c`）与文本 SAK（`shell.c`）原裸 `outb(0x64,0xFE)` 8042 旁路复位已改走 `sys_shutdown()`，菜单/Shell/系统调用同源拦截。

### 新3 全局 caret 闪烁覆盖登录/口令/所有输入
- 登录口令框光标改走全局 caret 相位（`gui_caret_visible()`，`compose.c` `CARET_HALF_TICKS=50`，100Hz 下 0.5s 亮/0.5s 灭），弃用逐帧本地计数器。
- 登录框纳入全局 `gui_caret_targets_mark()` 标脏集合（`chrome.c` 调用 `bu_login_caret_mark()`）；可打印字符 / 退格按键 `gui_caret_poke()` 重置为可见相位。
- 其余既有输入（inputbox / 记事本 / 终端 / 文件管理 / 菜单搜索）维持 v2.90 全局相位覆盖。
- 证据：代码级接线核对通过；登录框光标闪烁的视觉表现待 QEMU 实拍确认。

### 新4 标题栏随窗口宽度拉伸（含全屏/最大化）—— **未完成，遗留**
- 已定位：窗口根与标题条沿用固定像素宽（`NP_BODY_W` 等），标题条 `align_cross` 由 `gui_tbar_build` 置 STRETCH；全屏/最大化时未观测到跟随变宽。
- 根因疑似窗口根固定宽未随 geom 重排。**需在可渲染环境（QEMU 实拍）复核后再改**，本轮未盲动以保 pixel 基线。列为验收重点遗留项。

### 新5 sndtest 假通过修复（0 帧必须 FAIL）
- `src/shell.c cmd_sndtest`：PASS 判据改为三条件齐备——非零提交帧数（`LASTFRAMES>0`）+ 块已停播（`!PLAYING`）+ IRQ 后端计数增量非零（IRQ 后端：`after > before`）。
- 0 帧 / 未发声判 FAIL；证据行 `frames=/irqs=/busy=`（含 `back=/native=/progress=/stopmode=` 等）落串口。
- PCSPK / OPL2 蜂鸣器仍按 tone-only 口径判 PASS。
- 说明：`needs_irq=(backend==1)` 是 v2.90 基线既有判定（SB16 为 IRQ 后端；ES1371/AC97 等按自身 poll 状态机判定），本轮未改动该映射；真正的假通过缺口（frames=0 仍 PASS）由新增 `frames>0` 闸门收口。
- 证据：本轮未在 VMware/QEMU 实跑音频；回归测试（`tests/play_wav_gate.py` 等）随全量门禁复跑。

## 门禁 / 证据现状

- 冒烟证据：`artifacts/gate/v291-smoke/serial.log`（1237 行）。本地 QEMU 6.2.0 直挂 ISO、无磁盘、无网卡，串口到达 `S9 shell prompt ready`；日志无 PANIC / triple fault / BAD-BE / BAD-cur / GUARD-CLOBBER。
- 注意：`render.c` 的 `PF:MC2` 是 v2.90 基线既有的每轮鼠标轮询观测打印（非 #PF 异常），本轮未改；该轮次 be/cur/guard 均正常、无 BAD 标记。
- **未完成**：21 门 + install-boot 全量复跑与内容级校验；启动选择菜单 / 直入桌面 / 首启拦截提示 / 初始化后隐藏 system 的 QEMU 实拍截图。
- 门脚本适配：`tests/boot_login_gate.py` e2e 断言已从旧 `user=root / pwset=0` 模型改为新 system 自动登录模型（pending 免密、不出现登录卡片、必须到达桌面），判据未放宽；`python3 -m py_compile` 通过。其余探针用例（login-run / login-reduced）保持原口径。

## 代码改动清单（未 commit / 未 push）

- 新文件：`include/initstate.h`、`src/initstate.c`、`include/bootscan.h`、`src/bootscan.c`
- 改动：`include/user.h`、`src/user.c`、`src/power.c`、`src/fat.c`、`src/shell.c`、`src/gui/bootui.c`、`src/gui/chrome.c`、`src/gui/sak.c`、`src/gui/gui_int.h`、`src/be_vbe24.c`、`build.sh`、`include/catos_version.h`、`tests/boot_login_gate.py`
- 文档：`docs/developer/90-待办/全局待办总表.md`、`92-经验与判例/history.md`、`experience.md`、`CatOS-内核问题清单.md`（#238）、`artifacts/delivery/INDEX.md`

## 遗留 / 风险（交父代理收口）

1. 全量 21 门 + install-boot 复跑，证据落 `artifacts/gate/<TS>/`。
2. 启动菜单 / 直入桌面 / 隐藏 system 实拍截图（`artifacts/boot-login/`）。
3. 新4 标题栏全屏拉伸：复核根因后修复并回归 pixel 基线。
4. 需求2 动画帧耗时实测与静态缓存优化。
5. cc 语言缺口、L3 M4-3/M4-4、`be_vbe24` 影子回拷 P2、Windows `D:\CatOs` 同步与 VMware 真机实测。
6. 本轮不触碰 `D:\CatOs`；commit / push 由父代理收口后统一执行。

---

## 第二轮复跑记录（2026-12-19 晚）

### 本轮静态复验通过项
- **构建**：`sh build.sh iso` 干净编译链接通过；fixedpoint convergence OK、symtab 2841 全解析、layout OK。
- **link 门**（非 QEMU，`kernel_v25/tools/check_link_layout.py --strict`）：**PASS**，`_bss_end=0x01a4dfa8`，syscall 路径表均在 arena 窗口之下。
- **ce 单源门**：`ce_single_source_gate.py` **RESULT=PASS**（各类计数 1）。ce-j8 的 A11/A16 崩溃攻击探针随本轮后台门禁被中断，未取得完整结论。
- 可见性/口令/接线静态核对：`user_resolve_visible`/`user_visible_for` 已接入 `lsuser` 枚举、登录列表、`su/login`；空口令仅接受空输入；system 收口后隐藏；caret 全局相位 50 tick + 按键 poke；sndtest `frames>0` 闸门。

### 仍未完成（live QEMU 依赖，需稳定 VM 会话复跑）
- **A 标题栏全屏/最大化拉伸**：静态复核未发现布局 plumbing 缺陷（根 b_column、tbar/body/status 均 STRETCH，`gui_set_geom` 覆盖根 req_w 并标 dirty_layout）；但未在 QEMU 实拍复现/确认宽随窗拉伸。**该项尚未真实修复验证**，需进桌面开窗口 → 最大化 → 量标题条宽（tbar 探针已打 bar x/w/align）。
- **B 动画卡顿实测优化**：热点已定位（扫描光束逐像素 `gfx24_getpx` 混色、柔光 8 环 round-rect、猫头 15×16 逐格重涂）；本轮未做静态缓存/预渲染减重，也未采到前后帧耗时对比。84 帧 ×50ms 契约与单调性门禁未改动。
- **C 全量 21 门 + install-boot**：本轮后台门禁在 ce 单源后被中断，未跑完；`artifacts/gate/v291final/` 仅含 ce 早期日志，**不构成全绿结论**。
- **E 实拍截图**：启动选择菜单 / 直入桌面 / 拦截提示 / 隐藏 system 管理界面 / 标题栏全屏 / 鼠标纯色块，均未采集。
- **D 新门禁/测试**：10 条需求的可复现探针尚未在 tests/ 补齐（现有 bootlogin/playwav/smp/netproof 等覆盖旧面）。

### 交付指纹（本轮复算，未变）
- ISO `artifacts/delivery/catos-v2.91.iso` 12,814,336 B，sha256 `5a464a10a1dad68e96a627915e36e5aacc33cd4ba7b5ca36f6f84c86a09701a2`
- kernel.bin 2,047,096 B，sha256 `8a0ca82767074d601a5b84d72b9972a26d8eddb705634452f083eb095e77f8eb`；`verify_iso_payload` MATCH
- kernel.pe sha256 `12004c7b7ae3b958a06b4aeba0ab3271a920b7a6f232c38c6ccab3893e137133`

## 第三轮复跑记录（2026-12-19 收尾代理）

### 本轮已落地并实测/静态复验
- **构建**：`sh build.sh iso` 干净编译链接通过（两次重建 rc=0）。
- **ce 门 GREEN**：`ce_single_source_gate.py` PASS + crash_attack A11/A16 OK + fsck_volume_regress pass1/pass2；证据 `artifacts/gate/v291final/ce.log`。
- **pixel 门进行中**：截至本轮 9/9 组 PASS（dark/dots/dots-hc/dots-term/tbar-keys/dlg…），未见回归；日志 `artifacts/gate/v291final/pixel.log`。
- **需求9 标题栏拉伸（已 QEMU 实测）**：新增 `gui tbar` 探针量宽。默认 root_w=520 cw=512 bar_w=512 same=1；最大化 w=1280 h=992 cw=1272 bar_w=1272 **stretch=1**；还原 back=1。结论：标题条背景已随窗宽拉伸，plumbing 正常。证据 `artifacts/boot-login/v291-tbar.serial`；探针 `tests/tbar_probe_run.py`。
- **需求2 动画基线（已采 before）**：新增逐帧 `gui_frame()` 墙钟打点（`GUI:bootanim perf` 聚合 avg/min/max/total）。基线 84 帧 avg=59ms min=30 max=130 total=4970ms。**离线静态缓存/预渲染减重尚未做**，after 数据待优化后补；84×50ms 契约与单调性未放宽。证据 `artifacts/boot-login/v291-bootanim-perf.serial`；探针 `tests/bootanim_perf_run.py`。
- **需求7 口令（静态复验）**：空口令账号只接受空输入（非空拒）；哈希账户走 SHA-256(`$C$` v3 / `$S$` v1/v2) 常量时间校验，不存明文、不比明文；legacy djb2 记录校验后就地升级。`user.c` `user_check_pw()`。
- **新增根因修复：已安装盘不自动进桌面（父代理定位 + 本轮落地）**：`shell.c` `boot_autostart()` 的 `#else` 分支此前仅 preview / 未安装 wizard-first 调 `cmd_gui()`，已安装盘（install.ok 存在）停在文本 shell，需盲打 `desktop`。已改为：已安装盘直接 `cmd_gui()` 进桌面；preview→preview-desktop、未安装挂盘→wizard-first 分支保留。链路：bootscan 选卷 → fs_init → autostart GUI → 首启 system 免密自动登录进桌面。**该修复尚未在 QEMU 冷启动/重启复测**，待最终构建后补实拍。

### 本轮仍未完成（live QEMU / 大块工程）
- **B 动画实际优化**：仅打点+基线，静态像素缓存/预渲染减重与 after 帧耗时未做。
- **D 可复现测试**：10 条新行为探针（init 断电重演、关机/重启全路径拦截、system 隐藏前后可见性、启动选择 0/1/多、单色鼠标、动画流畅、空密码非空拒、哈希非明文、caret 50 tick+poke、sndtest 0帧 FAIL/非零 PASS）尚未在 tests/ 补齐并实跑取证。
- **E 实拍截图**：启动选择菜单 / 直入桌面 / 首启初始化拦截 / 隐藏 system 用户管理 / 标题栏全屏 / 鼠标纯色块 / Settings 修复前后 / 安装界面 / curl 输出 / sndtest 非零帧，均未采集。
- **C 全量 21 门 SUMMARY + install-boot**：尚未跑完；`v291final/` 目前仅 ce + pixel 早期日志，**不构成全绿结论**。注意：本轮 shell.c 自动登录改动后，最终门禁必须在新构建上重跑。
- **追加大块（用户后补）**：① VMware 网卡全链路（ARP/DHCP/DNS/TCP，NAT/桥接真实 HTTP/HTTPS curl，非假输出）；② ES1370/1371 声卡真实初始化/AC97/DMA/播放计数，非零帧且真实入队才 PASS，补音频捕获或寄存器/中断/DMA 证据；③ 安装向导字号放大重排（800×600 可读、不重叠不截断），保 install-boot 断言；④ Settings 右上按钮尺寸完整显示、用户卡显示当前用户名、移除/修复 User 上方空输入框；⑤ 文字黑底矩形（文本渲染/desc 背景填充/alpha 混合排查，修到透明叠加无黑底，跨 Settings/安装/桌面/标题栏）。
- **版本/文档**：最终版本号待钉 2.91.1；待办总表/history/experience/内核问题清单/INDEX/handoff 未随本轮更新。

### 待办门禁脚本
- `tools/run_v291_gates.sh`（分片 detach 跑 21 门 + install-boot，`.ok-*` 断点续跑）；`tools/gate_all.sh --finalize --out artifacts/gate/v291final/` 收口。
