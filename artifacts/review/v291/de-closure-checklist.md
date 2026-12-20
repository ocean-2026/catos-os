# v2.91.1 D/E 收尾核对清单（2026-12-20，静态轮）

- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`，HEAD `b377fe4b`（b32）
- 口径：本轮**只做静态/文档工作**；后台 6 轮 `pf_repro` 占用 QEMU 租约（`/tmp/catos-qemu.lock`），未起第二个 QEMU、未杀后台任务。凡标「待实拍」的项，须在租约释放后用对应脚本补证据。
- 载荷口径：b32 本地构建 kernel.bin `d6e096d75f8165a10fa760807fc1692e4c7553856cb56a443c7394c70d41dbb6` / ISO `f13286262906ab4146435bf94f3d028c877008ae1d7d5ae7a183030b52d57bae`（= b29 二进制，#243 守卫已关闭）。

---

## D 收尾（逐项）

### D-a `filemgr.c:659` 硬编码英文（限制已写明，不改码）

- 现状：`kernel_v25/src/gui/filemgr.c:659`
  ```c
  xcopy(f->notice, sizeof(f->notice), "Cannot open this file type");
  xcopy(f->status, sizeof(f->status), trs("Unsupported type", "不支持的类型"));
  ```
  notice 条为纯英文；status 条已走 `trs()` 双语。
- 限制：文件管理器状态栏/提示条走 **8px 纯 ASCII 字模栅格**，中文字形在该栅格下落成 `'?'`（同文件 645 行注释已注明「中文在 8px 字模下会回落成 '?'」）。
- 结论：**保留英文（ASCII 安全）**；本轮不改码。若后续要汉化 notice 条，必须先把该槽位接到可渲染 CJK 的字体/栅格体系，不能直接塞中文串。同类硬编码需逐处复查（见验收报告 R-5）。

### D-b `bootscan.c:83` 启动选择菜单（VGA 纯 ASCII 限制已写明）

- 现状：`kernel_v25/src/bootscan.c:83` 菜单标题 `vga_write("CatOS boot -- select installed system\n\n")`，`89` 操作提示 `Up/Down: select   Enter: boot   Esc: default`，均为纯英文 VGA 文本模式串。
- 限制：该菜单运行在 **VGA 文本模式**，字模由 VGA 字符集提供，未接内核 CJK 字形；中文无法在该层渲染。
- 结论：**保留英文 ASCII**，不改码。这是启动早期（GUI 起来之前）的纯文本界面，汉化属栅格/字模体系限制，不是漏译。

### D-c 圆角 / 方角 / 黑底复核（静态已核，视觉待实拍）

代码侧事实（`kernel_v25/src/gui/settings.c`）：

| 位置 | 实现 |
|---|---|
| 面板圆角 | `st_card` / 视口块 `corner_radius = 8`（438、885、1053、1060 一带） |
| 开关药丸 | `gui_fill_round_rect` 轨道/滑块（374、378、412、418），圆角药丸形 |
| 文本叶子 | `st_txt` 清掉 `bg/role_bg=ROLE_NONE`（339-343），文字透明叠加、**不自铺黑底**；黑底由面板 `ROLE_PANEL` 承担 |
| 顶栏/侧栏 | `ROLE_BAR`（332、733、794、1058） |

- 静态结论：文本块黑底修复已落地（`st_txt` 不再铺底），面板/开关走 8px 圆角；顶层窗口圆角未在 settings 内显式声明（沿用 v2.90 形状档/绘制期判定）。
- 现有实拍：`artifacts/review/v291/shots/settings-privacy.png`（2026-12-19 21:15，**早于 D 项下线改动**）。该帧里面板为深石板色底、侧栏深一档、顶栏蓝；面板/窗口外角在截图上偏方角（90°），开关为圆角药丸；帧内残留一枚小白色方块（指针/残影待核）。**该帧不能代表 b32 当前界面**（隐私页文案/开关已改），需在租约释放后用当前载荷重拍。
- 待实拍：① Settings 主面板圆角与黑底观感；② 开关药丸圆角；③ 窗口/浮层外角方/圆；④ 标题栏三圆按钮不被裁剪（对照验收 D9）。

### D-d 关于页文案重编（真实中英文隐私/服务条款文本，已确认）

- 代码：`st_build_about`（settings.c 675-690）版本行 `CatOS v` + `CATOS_VERSION`，双语副文案 `32-bit IA32 kernel / 32 位 IA32 内核`；法律信息两行：`Privacy policy / 隐私政策`、`Terms of service / 服务条款`，副文案 `Built-in viewer / 内置查看器`。
- 内置查看器（`st_policy_click`，settings.c 887-919）确含**真实双语条款文本**，非空占位：
  - 隐私：「CatOS runs entirely on this machine. It collects no personal data, sends no telemetry and uploads nothing.」／「CatOS 完全在本机运行：不收集个人数据、不上报遥测、不上传任何内容。」；次行「Settings, documents and accounts are stored only on the local disk.」／「设置、文档与账户仅保存在本机磁盘。」
  - 条款：「CatOS is provided as-is, without warranty of any kind. You are free to install, use and modify it on your own machine.」／「CatOS 按"现状"提供，不附带任何明示或默示担保；你可自由在本机安装、使用与修改。」；次行「Full text is bundled with the system image under /etc.」／「完整文本随系统镜像提供于 /etc。」
- 结论：**关于页真实中英文隐私/服务条款文本已具备**。查看器为内置静态文本、无外链；条款全文是否在 `/etc` 落盘待产品盘复核（验收 R-7 同类）。

---

## E 实拍与新门禁：代码具备性核对清单

图例：✅ 代码已落地且有现有证据；🟡 代码已落地、缺独立门禁/实拍；❌ 未落地。

| # | 验收项 | 状态 | 代码位置 | 现有证据 | 缺口 / 待补脚本 |
|---|---|---|---|---|---|
| E1 | 图标大小运行时生效 | ✅ | `settings.c:552` 变化调 `gui_desktop_icons_rebuild()`；消费者 `chrome.c:1316` 读 `gui_pref_iconsize()` | g10 门禁 GREEN；静态已核 | 缺「切档位后桌面图标即时缩放」实拍帧 |
| E2 | 字号运行时生效 | 🟡 | `settings.c:553` fontsize → `gui_repaint_all()`；消费者 `textlayout.c:47` 读 `gui_pref_fontsize()` | 静态已核 | 仅覆盖 textlayout 槽位体系，非全字号通道；待实拍 + 边界复核 |
| E3 | 启动选择菜单（多盘） | ✅ | `bootscan.c:48` discovery、`92-113` 菜单（↑/↓/Enter、Esc 回默认）、`119` `bootscan_choice()`；消费点 `fat.c:1532` 按所选卷挂根。**根因修复**：discovery 早于 `fs_init()`，`fs_ready=0`，`fs_read_text`/`fs_resolve_file` 早返回 -1，卷上 `install.ok`/`passwd` 读取全失败 → `installs=0`；`bootscan.c` 新增 `read_local_text()` 绕过 fs_ready 闸门直读活动卷（`fat_lookup_name`/`fat_read_file`） | b33 重建载荷双 64MiB seeded 盘实测 `BOOTSCAN: installs=2`、菜单 `BOOTSCAN: choose hd1p1`，所选卷挂载 `IB:installed=yes`（`shots/bootscan-b33.serial.log`） | 菜单 VGA 文本帧无图形截图；E3 双盘门禁夹具可后续立项 |
| E4 | 产品盘直入桌面 | ✅ | `bootui.c:1118-1128` pending 态 `gui_session_login("system")` 直入；install-boot stepB | `artifacts/gate/g10/install-boot/stepB-disk.log`：`BOOT:autostart desktop` → `GUI:login auto system (init pending)` → `GUI:desktop ready` | 首启直入桌面帧可再补一张成片 |
| E5 | 首启 pending 拦截关机/重启 | 🟡 | `power.c:266-268` `initstate_pending()` 拒绝，串口 `SHUTDOWN: result=refused reason=init-pending` | 代码落地 | g10 无对应实测日志/独立门禁；待补 pending 态关机回归探针 |
| E6 | 断电重演（事务化首启状态） | 🟡 | `initstate.c:31-55` staging 先写再交换终态；断电留 pending，下次重演 | 代码落地 | 缺断电注入实测；待补中途掉电/复位探针 |
| E7 | 完成后 system 隐藏 | ✅ | `initstate.c:78-88` 满足条件后 `commit_done()` + `user_set_hidden(sys,1)`；可见性闸 `user.c:288-298` | b33 实测：`ACCT:created uid=101` → `INIT: committed done; system account hidden`；切普通会话 `lsuser` 仅见 alice，system 对非特权观察者不可见（`shots/setup-hide-b33.serial.log`、`setup-hide-b33.lsuser.txt`） | 登录 GUI 列表的隐藏行为由同一可见性闸覆盖；可再补桌面登录卡实拍 |
| E8 | 干净安装界面（大字号） | ✅ | `instwiz.c:388-389` 窗 680×510；`415` 文案 `ts.scale=2`；按钮 `scale=2`（286） | install-boot stepA 全程 PASS；现有 `shots/installwiz.png` | 大字号排版越界/长句截断待复核 |
| E9 | 开机动画流畅 | ✅ | bootui.c 84 帧 ×50ms 契约 | g10 `animcontent.log` 11/11 PASS；stepB `bootanim perf frames=84 avg=36ms min=30 max=150` | 长时压测待补 |
| E10 | 全局 caret 覆盖登录/口令/输入框 | 🟡 | 登录框接全局相位 `bootui.c:688-713`；`compose.c:542-561` 50 tick 半周期 | 代码接线 | 缺闪烁相位/登录框光标可见性门禁与实拍 |
| E11 | 口令哈希 + 空密码只接受空输入 | ✅ | `user.c:246-345` `$C$` SHA-256(salt‖pw) + `$S$` legacy；空口令账号 `s_login_pw[0]==0` 才通过（`bootui.c:1005-1011`） | 代码落地 | 可补哈希回归用例 |
| E12 | curl HTTP/HTTPS 证据 | ✅ | `tls.c` SPKI EC OID + ECDSA DER 回退（#244） | `review/v291/curl/http.serial.log` `[curl] OK status=200 bytes=577`；`https.serial.log` 同 200/577 + `TLS:wild status=200 bytes=577` | 证据载荷口径存疑（R-8），未在 g10 载荷复跑 |
| E13 | sndtest / 声卡捕获证据 | ✅ | `es1371.c/ac97.c/hda.c/…`；`tests/audio_matrix.py`；补跑器 `tests/v291_audio_rerun.py`（失败/空捕获自动重试、可经 `CATOS_BOOT_WAIT` 调大开机等待） | b33 重建载荷：`b33-es1370` **8/8 PASS**、`b33-ac97` **8/8 PASS**（主频/振幅/声道分离全在公差，`matrix.json` + 8 WAV/设备）；旧载荷 `audio-v291/es1370`、`ac97` 亦 8/8；g10 `playwav` 门 `PLAY-GATE: PASS` | ES1371 无 QEMU 模型、VMware 真机未验（R-9） |

### 待补证据与对应脚本（租约释放后执行）

| 缺口 | 产生脚本 / 夹具 | 证据落点 |
|---|---|---|
| 多盘启动选择菜单实拍 + 挂载核验 | 双盘夹具（`tests/fat_seed_installed.py` 类）+ bootscan 菜单探针；参照 `tests/boot_login_gate.py` 模式 | `artifacts/review/v291/shots/bootscan-*.png` + serial.log |
| pending 态拒绝关机/重启回归 | 首启 pending 探针（调 `sys_shutdown` 路径，断言 `SHUTDOWN: result=refused reason=init-pending`） | g10 同级新门日志 |
| setup 提交后 system 隐藏实测 | 完成条件收口探针（建普通账号+设口令 → 断言登录列表/用户卡无 system） | serial.log + 实拍 |
| 断电重演注入 | 中途掉电/复位夹具（staging 写后切断，重启断言仍 pending 并重演） | serial.log |
| caret 相位门禁 | 全局 caret 探针（读相位/可见性，对照 50 tick 半周期） | 门日志 + 实拍 |
| 图标/字号档位即时生效实拍 | Settings 探针（切 Small/Medium/Large、字号档）截帧 | `shots/settings-iconsize-*.png`、`settings-fontsize-*.png` |
| Settings 圆角/黑底/三圆按钮复核实拍 | 同一 Settings 探针截主面板/开关/标题栏 | `shots/settings-round-*.png` |
| curl/sndtest 在 g10 载荷复跑 | `tests/curl_https_probe.py`、`tests/audio_matrix.py --device <es1370|ac97>` | 新 serial.log / matrix.json（对齐 R-8 口径） |

> 本轮未启动任何 QEMU；以上「待实拍/待门禁」项不得在当前证据下记为已达成。

---

## b33 实测轮（2026-12-20 14:44–14:52，HEAD `1eb64307`）

载荷：kernel `d591b4fa07efc1cb8fda299af8d8a01ac22ecebedce514a39d161bb059eadaf6` / ISO `95e47953f8f3753102a04c9efbfbfce60dbfb709df62cecf9962bade5c72687e`。后台 6 轮 `pf_repro` 已出 `PF repro summary`（6/6 CRASH，见问题清单 #243 b33 段），本轮租约空闲后逐条起停 QEMU 取证。

### 已实测（证据落盘）

| 项 | 结果 | 证据（绝对路径相对仓库根） |
|---|---|---|
| D-c 圆角/黑底（Settings 通用页） | **部分**：文本标签透明叠加、无独立黑底方角（`st_txt` 不铺底生效）；面板底色深石板灰非纯黑；外层设置窗**外观为方角**（像素复核 TL 角 dx=1 即填面板色，无 8px 圆角切角）；圆角只见于开关药丸等内嵌控件。标题栏三圆按钮可见，未被裁剪 | `artifacts/review/v291/shots/settings-general-b33.png` / `.ppm` / `.serial.log` |
| D-c 关于页（双语条款卡） | **已核**：`CatOS v2.91.1`，副标题 `32 位 IA32 内核`；隐私政策/服务条款 + `内置查看器` 副文案，双语在位 | `artifacts/review/v291/shots/settings-about-b33.png` / `.ppm` / `.serial.log` |
| E5 首启 pending 拦截关机/重启 | **PASS**：`INIT: phase=pending (fresh first-boot)`；`shutdown` 被闸门拒绝 `SHUTDOWN: result=refused reason=init-pending`（前序 `SHUTDOWN: stage=init acpi=none ports=no ahci=none result=refused`） | `artifacts/review/v291/shots/e5-pending-shutdown.serial.log` |
| E8 安装向导 2× 大字号 | **部分**：语言选择步 `选择语言` / `中文（简体）` / `English` 2× 渲染，可见串无截断/越界；底部按钮文案偏小偏淡，未逐串复核长句 | `artifacts/review/v291/shots/installwiz-b33.png` / `.ppm` / `.serial.log`（`IB:ui-open`、`IB:ui-step=lang`） |
| E12 curl HTTP/HTTPS（b33 同载荷复跑） | **PASS**：`[curl] OK status=200 bytes=577`（http）；`[curl] OK status=200 bytes=577` + `TLS:wild status=200 bytes=577`（https） | `artifacts/review/v291/curl/http.serial.log`、`https.serial.log` |
| E13 sndtest / 声卡（b33 重建载荷） | **PASS 8/8 + 8/8**：ES1370、AC97 各 8 例（440Hz/1k × 1/2ch、8000/22050/48000 单声道、左右串扰）；主频误差 ≤0.05%、振幅误差 ≤6.2%、串扰侧声道全静音，全部在公差内。首轮 b33 `--quick` 两台各 5/8、未通过项均为 44B 空 WAV（`too few samples (0)`），判为开机/串口时序抖动；补跑器重试 + 加大开机等待后全绿 | `artifacts/audio-v291/b33-es1370/matrix.json`（+8 WAV）、`artifacts/audio-v291/b33-ac97/matrix.json`（+8 WAV） |

### 未完成 / 限制（b33 轮如实记录）

| 项 | 状态 | 原因 / 限制 |
|---|---|---|
| E3 多盘启动选择菜单 | **已闭环（本轮修复 + 实测）** | 根因：discovery 早于 `fs_init()`，`fs_ready=0` 使 `fs_read_text`/`fs_resolve_file` 早返回 -1，卷标记读取全失败（两卷其实已被 `ata_scan`/`part_scan` 枚举并成功挂载，日志两次 `probe_volume enter` 为证）；非第二 IDE 盘漏计。修复：`bootscan.c` `read_local_text()` 直读活动卷绕过 fs_ready 闸门。重建后双盘 `installs=2`、菜单 `choose hd1p1`、所选卷 `IB:installed=yes`。探针：`tests/v291_bootscan_probe.py`；证据 `artifacts/review/v291/shots/bootscan-b33.serial.log` |
| E1 图标/字号运行时切档实拍 | **未实测** | 无直接命令行探针可切下拉档；代码消费者已静态核（`chrome.c:1316` 读 `gui_pref_iconsize()`，`textlayout.c:47` 读 `gui_pref_fontsize()`）。需 GUI 点击注入下拉后截前后帧 |
| E7 setup 提交后 system 隐藏 | **已闭环（本轮实测）** | 同一会话 `useradd alice 101 101 0` → `passwd alice pw12345` → `initstate_maybe_complete()` 提交；串口 `ACCT:created uid=101`、`INIT: committed done; system account hidden`；切普通会话 `lsuser` 仅列 alice，system 对非特权观察者不可见。探针 `tests/v291_setup_hide_probe.py`；证据 `shots/setup-hide-b33.serial.log`、`setup-hide-b33.lsuser.txt` |
| E6 断电重演注入 | **未实测** | 需中途掉电/复位夹具，本轮未做 |
| E10 caret 闪烁相位 | **未实测** | 登录卡 caret 仅在 done 态登录界面可见；本轮首启 pending 自动进 system 桌面，未到登录卡 |
| E13 全量 8/8 矩阵 | **已闭环（本轮复跑）** | 补跑器 `tests/v291_audio_rerun.py` 逐例重试（空捕获/失败最多 3 次，重试调大 `CATOS_BOOT_WAIT`），ES1370、AC97 各 8/8 PASS。ES1370 在 QEMU 无真实模型、VMware 真机未验（R-9） |
| 外层窗口圆角 | **未达成** | 代码 `corner_radius=8` 作用于内嵌卡片/开关；普通桌面窗默认圆角未做（问题清单 #237 同源），b33 实拍外层为方角 |

探针脚本：`tests/v291_acceptance_probe.py`（E5 + Settings 通用/关于 + 向导）、`tests/v291_bootscan_probe.py`（E3 双盘）、`tests/v291_setup_hide_probe.py`（E7 system 隐藏）、`tests/v291_audio_rerun.py`（E13 声卡补跑）。

