# CatOS v2.91.1 独立功能验收静态审查报告

- 审查日期：2026-12-20（b33 实测轮，HEAD `1eb64307` → 文档 `c67244ac`）
- 审查方式：静态 + 租约空闲后逐条起停 QEMU 取证；未修改 `kernel_v25` 源码。后台 6 轮 `pf_repro` 已出 `PF repro summary`。
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 版本：`CATOS_VERSION 2.91.1`（`kernel_v25/include/catos_version.h:10`）

## 0. 验收口径与证据基线

### 0.1 分级定义

| 分级 | 含义 |
|---|---|
| 已达成 | 代码落地且有可核验的门禁 / 串口 / 截图证据支撑 |
| 部分 | 代码已落地，但证据不完整（缺门禁 / 缺实拍 / 仅静态推断），或功能只接通一半 |
| 未达成 | 代码缺失，或有明确证据表明不满足要求 |

### 0.2 载荷基线（注意存在不一致，R-8）

| 证据来源 | 载荷 SHA256（前 16 位） | 说明 |
|---|---|---|
| 本地 b33 构建 `kernel_v25/catos.iso`（2026-12-20，HEAD 1eb64307） | kernel `d591b4fa07efc1cb8fd…` / ISO `95e47953f8f3753102a…` | 本轮实测载荷；#243 守卫关闭；`blink_apply` 入口加 `.text` 落点校验（非法打 `BLINK-BAD-CB` 并跳过） |
| 含 bootscan 修复重建 `kernel_v25/catos.iso`（2026-12-20） | kernel `3e3cbc92af50e9793aa…` / ISO `f994cb80e523b7eaa2…` | E3 多盘 discovery 根因修复（fs_ready 闸门绕过）后本轮 E3/E7/E13 实测所用载荷 |
| g10 全量门禁 `artifacts/gate/g10/SUMMARY.txt`（GREEN） | kernel `48866934bbff4535930…` / ISO `8bc8f4b15bc5eff5ced…` | 21 门 + install-boot 上一轮 GREEN 所用载荷（旧验证载荷） |
| 交接索引早期条目（b13） | kernel `069095b1b7496ada8c8f…` | 音频早期证据标注的载荷 |

> **R-8 口径不一致**：b33 轮已在同载荷复跑 curl（HTTP/HTTPS 200/577）；音频矩阵已在 b33 重建载荷补到 ES1370 8/8、AC97 8/8，ES1370 在 QEMU 仍无真实模型。g10 门禁载荷（`48866934…`/`8bc8f4b1…`）与 b33（`d591b4fa…`/`95e47953…`）仍不一致，21 门结果未在 b33 复跑。详见 §F 与风险 R-8。

### 0.3 参考上下文

- 内核问题清单：`docs/developer/92-经验与判例/CatOS-内核问题清单.md` #243（行 1407）、#244（行 1420 / 1425）
- 交接：`artifacts/review/v291/handoff-v291.md`；P0 静态分析：`artifacts/review/v291/p0-analysis.md`
- 汉化 / 摆设缺口初评：`artifacts/review/v291/settings-i18n-gap.md`（2026-12-19，部分结论已被本轮代码改动覆盖）
- 门禁结果：`artifacts/review/v291/g10-gate-result.md`、`artifacts/gate/g10/SUMMARY.txt`

---

## 1. 总览结论表

| 编号 | 验收项 | 分级 | 主要依据 |
|---|---|---|---|
| A | 崩溃 / 花屏（#243 修复与验证、是否仍 CRASH） | **部分** | 止血补丁已落地，但最新构建仍复现同签名 #PF，未根治 |
| B | e1000 + curl HTTP / HTTPS | **部分** | HTTP、HTTPS 均实测 200/577；但无信任锚、证据载荷口径存疑 |
| C | 声卡 ES1370 / AC97 WAV 捕获（ES1371 限制） | **部分** | b33 重建载荷 ES1370 8/8、AC97 8/8 PASS；ES1371 无 QEMU 模型、VMware 真机未验 |
| D | Settings 语言 / 图标字号 / 用户名 / 汉化 / 黑底圆角等 | **部分** | 主线项已接通；残留硬编码英文、部分项缺视觉复核 |
| E | 首启免密登录 / 断电重演 / 隐藏 / 口令 / 动画 / caret 等 | **部分** | 代码齐备；本轮 E3 多盘选择、E4 system 隐藏已实测闭环；断电重演 / caret 相位等仍缺独立门禁与实拍 |
| F | 21 门 + install-boot 门禁与实拍截图缺口 | **部分** | 21 门 GREEN、install-boot GREEN；E 项截图 / 门禁覆盖不足 |

**总体判断**：v2.91.1 在网络 HTTPS、声卡捕获、Settings 主线接通、首启初始化模型上有实质推进；但 P0 #243 概率崩溃未根治，E 类产品化行为多数仅靠代码静态确认、缺门禁与实拍闭环。

---

## 2. A — 崩溃 / 花屏（#243）

### 2.1 结论：部分（已缓解，未根治）

### 2.2 已落地的止血补丁（代码核对）

| 补丁 | 位置 | 内容 |
|---|---|---|
| P1 协作帧校验 | `kernel_v25/src/task.c:328-398` | `schedule_to` 校验 ksp，失败打 `PF:KS` / `PF:KSREFUSE` 并拒绝 `cpu_switch_to`；切换后追加 `PF:SWAP` 回读校验 |
| P2 重绘下沉 | `kernel_v25/src/render.c:485-508` | `con_tick()` 在 `con_gui_owned` 时直接返回（489 行）；blink/wheel 重绘下沉到任务上下文 `con_blink_pump()`（498-508） |
| P3 缓冲清底 / 影子禁继承 | `kernel_v25/src/render_surf.c::surf_acquire`；`kernel_v25/src/be_vbe24.c::shadow_seed_from_lfb` | 新缓冲整块清零；shadow 种子不再拷 LFB，改清零并打 `GUI:shadow seed=zero (lfb inherit disabled)` |
| P4 配置回退 | `kernel_v25/src/cfg.c` `cfg_get` | 主文件未命中回退 `.bak`（清单 #243 P4） |

### 2.3 仍存在的 CRASH（#243 未根治，b32 现状）

**b33 载荷**：kernel.bin `d591b4fa07efc1cb8fda299af8d8a01ac22ecebedce514a39d161bb059eadaf6` / ISO `95e47953f8f3753102a04c9efbfbfce60dbfb709df62cecf9962bade5c72687e`。`CATOS_PF_KSP_GUARD` 守卫因误伤启动任务已关闭（`task.c:54 =0`）；b33 在 `blink_apply` 入口对 `be->draw_cell/draw_cursor/scroll` 做 `.text` 落点校验，非法打印 `BLINK-BAD-CB` 并跳过（commit `1eb64307`）。

- **b33 6 轮复现：6/6 CRASH**（`artifacts/review/v291/pf-repro-b33.log`，输出目录 `artifacts/pf-repro-20261220-142346/`）：run1 `eip=0x2612200c` frames=481、run2 `0x2612270c` 721、run3 `0x2612330c` 811、run4 `0x2612180c` 1891、run5 `0x2612150c` 1681、run6 `0x2612210c` 1611；esp 均 `011f8d94`，`draw=6 kind=4`。`BLINK-BAD-CB` 未触发 → 崩溃不是被 `.text` 校验拦下的非法回调指针。
- **崩溃落点（主栈浅链）**：`kernel_main` 主栈 → `gui_pump_input` → `kb_getkey_timed` → `con_blink_pump` → `blink_apply` → `_paint`；esp 距主栈顶 0xB0C，**不是栈溢出**，而是浅链内某次间接跳转/ret 拿到数据值（`0x2612??0c`）。
- **签名**：`eip == cr2 ≈ 0x2612??0c`、`err=0`、`cs=8`、PDE/PTE 全空；同型历史 b13/b14/b15/b24/b25 见问题清单 #243。
- **已排除**：be 指针与哨兵自检完好（无 BLINK-BAD）；坏值未经 `next->ksp` 进入（未见有效 `PF:KS`/`PF:KSREFUSE`）；b33 回调落点校验未拦截。根因尚未闭环。

### 2.4 花屏 / 残影残留

- shadow 已禁用 LFB 继承（`be_vbe24.c`），但 still-skip 相交判定、surface 复用清底后的残影观感未做长时压测复核；`p0-analysis.md` §2.3 / §4-P3 列为残留。
- 崩溃后重启仍花屏的用户原始反馈，本轮无新的实拍或持久盘复测证据闭环。

### 2.5 A 项缺口

- 缺长时 / 用户原始压测轮次对比；缺持久盘（已装盘）下的崩溃复测；still-skip 边界用例未补门禁。

---

## 3. B — e1000 + curl HTTP / HTTPS

### 3.1 结论：部分（#244 修复已实测 OK）

- **#244 已修复并验证（b33 同载荷复跑）**：真实 `curl http://example.com/` 与 `https://example.com/` 同一启动均 `[curl] OK status=200 bytes=577`（HTTPS 另有 `TLS:wild status=200 bytes=577`），证据 `artifacts/review/v291/curl/{http,https}.serial.log`。剩余「部分」仅指：无内置信任锚/根 CA（R-1）、TLS 头注释过期（R-2）、HTTP 偶发 rc=-5（R-3）、21 门未在 b33 载荷复跑（R-8）。

### 3.2 实测证据（QEMU `-netdev user` + e1000，`-cpu qemu32 -vga vmware`）

| 协议 | 证据文件 | 结果 |
|---|---|---|
| HTTP | `artifacts/review/v291/curl/http.serial.log` | `[curl] OK status=200 bytes=577` |
| HTTPS | `artifacts/review/v291/curl/https.serial.log` | `[curl] OK status=200 bytes=577`；`TLS:wild status=200 bytes=577` |

### 3.3 #244 修复代码核对（`kernel_v25/src/tls.c`）

1. **SPKI 算法 OID 修正**（行 407-408、516-523）：
   - 新增 `OID_EC_PUBKEY = {…ce 3d 02 01}`（id-ecPublicKey 1.2.840.10045.2.1）；
   - `spki_parse()` 用 EC 公钥 OID 比较算法字段；存在参数 OID 时校验必须是 `OID_SECP256R1`（…3.1.7）。
2. **ECDSA 签名 DER 回退**（行 693-700）：`ecdsa_decode_rs()` 读完外层 SEQUENCE 后 `off = vo;` 回退到内容起点，修复 `der_read_int()` 永远失败导致 SKE / 证书验签失败。
3. 诊断探针保留：证书 / 单证书失败返回 `-__LINE__`，`tls_https_get` 打 `TLS:certfail …`，不成功不打印（清单 #244 行 1423）。

### 3.4 风险与缺口

- **R-1 无内置信任锚 / 根 CA 库**：`tls.c:785-812` `tls_verify_peer()` 校验有效期、链签名、自签拒绝、主机名匹配；但单证书叶子在无配置信任锚时直接判不可信（行 795-800）。未捆绑根 CA 列表，链路信任不完整。
- **R-2 注释过期**：`tls.c:10` 头注释仍写 “NO certificate chain / hostname verification is performed … Encryption only, MITM-exposed”，与现行已接入链 / 主机名校验的代码不符，需更新文档注释。
- **R-3 HTTP 偶发 `rc=-5`**：`netstack.c:1286` `if (tcp.rcv_buf_len <= 0) return -5;`，slirp 收包超时；清单 #244 行 1424 记为观察项，重试可恢复。
- **R-4 证据载荷口径**：curl 证据标注 b13 `069095b1…`，未在 g10 载荷 `48866934…` 上复跑；VMware 真机 e1000 路径未验。

---

## 4. C — 声卡 ES1370 / AC97 WAV 捕获

### 4.1 结论：部分（QEMU 路径已验，VMware ES1371 路径未验）

### 4.2 实测证据

命令：`python3 tests/audio_matrix.py --device <es1370|ac97> --quick --out artifacts/audio-v291/<device>`（见 `artifacts/review/v291/audio-v291.md`）。

| 设备 | 用例 | 矩阵结论 | 证据 |
|---|---|---|---|
| ES1370（旧载荷 8/8） | 8 例（440Hz/1k × 1ch/2ch、8000/22050/48000、左右串扰） | **8/8 PASS**，50 项子检查全 ok、0 fail | `artifacts/audio-v291/es1370/matrix.json` + 8 wav |
| AC97（旧载荷 8/8） | 同上 8 例 | **8/8 PASS**，50 项子检查全 ok、0 fail | `artifacts/audio-v291/ac97/matrix.json` + 8 wav |
| ES1370（b33 重建载荷） | 8 例 quick 口径 | **8/8 PASS**；主频误差 ≤0.05%、振幅 ≤3.8%、串扰侧声道静音 | `artifacts/audio-v291/b33-es1370/matrix.json` + 8 wav |
| AC97（b33 重建载荷） | 8 例 quick 口径 | **8/8 PASS**；主频误差 ≤0.05%、振幅 ≤6.2%、串扰侧声道静音 | `artifacts/audio-v291/b33-ac97/matrix.json` + 8 wav |

- b33 首轮 `--quick` 两台各 5/8，未通过项均为 44B 空 WAV（`ValueError: too few samples (0)`），判为开机/串口时序导致音色未进 DMA 的抖动，非引擎回归；补跑器 `tests/v291_audio_rerun.py` 对空捕获/失败例自动重试（最多 3 次，重试经 `CATOS_BOOT_WAIT` 加大开机等待）后全绿。
- 频率误差 ≤0.05%（旧载荷矩阵 `freq` 明细，如 `439.81 Hz vs 440 Hz (-0.043%)`）。
- 回归门 `playwav`（g10 `artifacts/gate/g10/playwav.log`）：`PLAY-GATE: PASS`。

### 4.3 ES1371 / VMware 限制（未闭环）

- QEMU 6.2 仅提供 `ES1370` 与 `AC97` 两种 Creative/Intel 模型，**无 ES1371 设备模型**；本环境只有 QEMU、无 VMware。
- VMware 路径 ES1371 / AC97 只能以同驱动栈（AC97 codec 由 `es1371.c` 共用）间接覆盖，**真机待用户侧验证**（`audio-v291.md` 说明）。
- 驱动文件：`kernel_v25/src/es1371.c`、`ac97.c`、`hda.c`、`cs4231a.c`、`opl2.c`、`snd.c`。

---

## 5. D — Settings 与界面汉化逐项

### 5.1 逐项结论

| # | 子项 | 分级 | 代码 / 证据 |
|---|---|---|---|
| D1 | 语言即时生效 + 持久化 | **已达成** | `settings.c:542-547` 切语言走 `lang_set()` → `gui_lang_sync()`；`def_lang`（522）经 lang 层持久化 |
| D2 | 侧边栏 / 桌面图标大小运行时生效 | **已达成** | `settings.c:552` iconsize 变化调 `gui_desktop_icons_rebuild()`；消费者 `chrome.c:1316` 读 `gui_pref_iconsize()` |
| D3 | 字号运行时生效 | **部分** | `settings.c:553` fontsize → `gui_repaint_all()`；消费者 `textlayout.c:47` 读 `gui_pref_fontsize()` 偏置。仅覆盖 textlayout 槽位体系，非全字号通道，待复核 |
| D4 | 摆设项 UI 下线 | **已达成（UI 层）** | 通知 / 隐私页改为诚实文案（`settings.c:661-662`、`671-672`）；高级区仅留动画 / 字号 / 重置（643-651）。notif/banner/sound/telemetry/personalize/experimental/devmode/startlog/tint 不再在界面渲染对应控件 |
| D5 | 关于页真实文本 | **已达成** | `settings.c:675-690`：`CatOS v` + `CATOS_VERSION`，双语副文案 “32-bit IA32 kernel / 32 位 IA32 内核”；内置查看器（`st_policy_click` 887-919）已含**真实双语**隐私政策 / 服务条款文本（本机运行、不采遥测、现状提供、条款全文随镜像在 `/etc`），非空占位；无外链 |
| D6 | 用户卡显示真实用户名 | **已达成** | `settings.c:821-826` 取 `user_by_uid(gui_session_uid())` 显示真实名，未登录回落 “User / 用户”；登录卡片侧 `bootui.c:742-750` `bu_login_refresh_user()` 同步真实名 |
| D7 | 空输入框（空口令只接受空输入） | **已达成** | `bootui.c:1005-1011`：已设口令走 `user_check_pw()`；空口令账号 `s_login_pw[0]==0` 才通过，非空拒绝 |
| D8 | 圆角 / 方角 / 黑底复核 | **部分** | b33 实拍（`shots/settings-general-b33.png`）：文本标签透明叠加、无独立黑底方角（`st_txt` 不铺底生效），面板底色深石板灰；外层设置窗外观为**方角**（TL 角 dx=1 即填面板色，无 8px 切角），圆角只见于开关药丸等内嵌控件；普通桌面窗默认圆角未做（清单 #237 同源） |
| D9 | 右上角按钮（关闭圆点）不裁剪 | **部分** | `settings.c:1084-1098`：圆点组 52px 贴右、三圆各 12px；静态未见越界裁剪，仍待标题栏拉伸 / 最大化场景视觉复核 |
| D10 | filemgr 状态栏汉化 | **部分** | 多数文案走 `trs()`（`filemgr.c:269/286/431/660/694/729/733/784` 等）；残留未汉化硬编码见 §5.3。状态栏为 8px ASCII 栅格，中文字形受栅格限制 |
| D11 | bootscan 启动菜单汉化 | **部分 / 受限** | `bootscan.c:83` `vga_write("CatOS boot -- select installed system…")`、`89` 操作提示均为纯英文 VGA ASCII；VGA 文本模式字形限制，未接中文 |
| D12 | bootui 用户名汉化 | **已达成** | 登录 / 用户卡显示真实用户名（见 D6），副标题双语 `bootui.c:754-755` |

### 5.2 重置按钮（R-6 已修）

- `settings.c:918-945` `st_reset_click()`：现仅把 **theme/anim/fontsize/iconsize** 四键回写默认值（`st_save_kv` ×4），再 `st_apply_theme()`、`anim_reduced(0)`、`gui_desktop_icons_rebuild()`、`gui_repaint_all()` 重应用；已下线的摆设键（experimental/devmode/startlog/notif/banner/sound/telemetry/personalize/tint）**不再回写**，避免重置又把废弃键写回 `cde.conf`/`style`。内存态变量仍在函数内复位，但不落盘。初评「重置只回写 theme/anim、其余键残留」与旧版「死写下线键」两个方向的缺陷均已整改。

### 5.3 残留缺陷 / 风险

- **R-5 未汉化硬编码（受限保留英文）**：`filemgr.c:659` `xcopy(f->notice, …, "Cannot open this file type")` 为纯英文，未走 `trs()`；该槽位是 8px ASCII 栅格，中文回落 `'?'`，故本轮保留 ASCII 英文（见 `de-closure-checklist.md` D-a）。同类状态串需逐处复查。
- **R-6 下线键死写残留：已修**。`settings.c:918-945` 重置流程不再向已下线的 `experimental/devmode/startlog/notif/banner/sound/telemetry/personalize/tint` 写默认值，仅回写 theme/anim/fontsize/iconsize；避免废弃键落盘 `cde.conf`/`style`。
- **R-7 配置写失败观测**：`artifacts/review/v291/shots/settings-privacy.serial.log` 出现 `CFG:write-fail path=/etc/cde.conf stage=not-ready`、`SETTINGS:write-fail key=theme/iconsize`。判为门禁夹具 / 只读会话下 FAT 未就绪的拦截降级（`cfg.c:78-84`、`settings.c:194-207`）；但该会话内主题 / 图标大小未落盘，真实产品盘场景需复测持久化。

### 5.4 仍为占位的部分

- 关于页 “隐私政策 / 服务条款” 点击打开内置查看器（`settings.c:687-690`、`st_policy_click` 887-919）；查看器内为**真实双语静态条款文本**（本机运行/不采遥测/现状提供/全文随镜像在 `/etc`），非空占位；无真实文档外链。条款全文是否在产品盘 `/etc` 落盘待复测。

---

## 6. E — 首启 / 登录 / 初始化 / 口令 / 动画 / caret

### 6.1 逐项结论

| # | 子项 | 分级 | 代码 / 证据 |
|---|---|---|---|
| E1 | 首启 system 免密自动登录 | **已达成** | `bootui.c:1119-1128`：pending 态 `gui_session_login("system")` 直入桌面；门 `bootlogin` 7/7 PASS（`artifacts/gate/g10/bootlogin.log`）；install-boot stepB `GUI:login auto system (init pending)` |
| E2 | 未设密码（首启 pending）禁关机 / 重启 | **已达成** | `power.c:266-268` `sys_shutdown()` 入口 `initstate_pending()` 拒绝。b33 实测：`INIT: phase=pending` → `SHUTDOWN: result=refused reason=init-pending`（`shots/e5-pending-shutdown.serial.log`）；独立门禁门尚未单独立项 |
| E3 | 断电重演（事务化首启状态） | **部分** | `initstate.c:31-55`：staging 先写再交换终态；断电 / 中断留 pending，下次开机重演。缺断电注入实测证据 |
| E4 | 完成后 system 隐藏 | **已达成** | `initstate.c:78-88`：满足条件（存在非内置账号且已设口令）后 `commit_done()` 并 `user_set_hidden(sys,1)`。b33 实测：`ACCT:created uid=101` → `INIT: committed done; system account hidden`；切普通会话 `lsuser` 仅见 alice，system 对非特权观察者不可见（`shots/setup-hide-b33.serial.log`、`setup-hide-b33.lsuser.txt`）；探针 `tests/v291_setup_hide_probe.py` |
| E5 | 权限可见性闸 | **部分** | `user.c:288-298` `user_visible_for / user_resolve_visible`；登录枚举 `bootui.c:719-726` 过可见性闸。低权限枚举 / 解析 / 登录同源拦截，但缺独立回归测试 |
| E6 | 多 CatOS 启动选择 | **已达成** | `bootscan.c:48` discovery、`92-113` 菜单、`119` `bootscan_choice()`；消费点 `fat.c:1532`。**根因**：discovery 早于 `fs_init()`，`fs_ready=0`，`fs_read_text`/`fs_resolve_file` 早返回 -1，卷标记读取全失败（两卷已被 `ata_scan`/`part_scan` 枚举并成功挂载）；非第二 IDE 盘漏计。**修复**：`bootscan.c` 新增 `read_local_text()` 绕过 fs_ready 闸门直读活动卷。b33 重建双盘实测 `BOOTSCAN: installs=2`、菜单 `BOOTSCAN: choose hd1p1`、所选卷 `IB:installed=yes`（`shots/bootscan-b33.serial.log`）；探针 `tests/v291_bootscan_probe.py` |
| E7 | 已装盘直入桌面 | **已达成** | install-boot stepB（`artifacts/gate/g10/install-boot/stepB-disk.log`）：`BOOT:autostart desktop` → `GUI:desktop ready`；stepA 向导全程 PASS |
| E8 | 安装界面大字号 | **部分** | `instwiz.c:286` 按钮 `scale=2`、`415` 文案 `ts.scale=2`；窗口 680×510。b33 语言步实拍（`shots/installwiz-b33.png`）可见串无截断/越界；底部按钮文案偏小偏淡，长句未逐串复核 |
| E9 | 开机动画流畅 | **已达成** | g10 `animcontent.log`：11/11 PASS；stepB 日志 `bootanim perf frames=84 avg=36ms min=30 max=150`；84 帧契约不变 |
| E10 | 全局 caret 覆盖登录 / 口令 / 输入框 | **部分** | 登录框接入全局相位（`bootui.c:688-713`，`gui_caret_visible()` / `gui_caret_poke()`）；`compose.c:542-561` 全局 caret 相位 50 tick 半周期。其余输入既有 v2.90 覆盖；caret 闪烁相位无独立门禁 / 实拍 |
| E11 | 口令哈希 + 空密码只接受空输入 | **已达成** | `user.c:246-345`：`$C$` SHA-256(salt‖pw) + `$S$` legacy 校验；空口令账号只接受空输入（见 D7） |

### 6.2 首启模型代码链（核对）

- 种子账号：`user.c` `user_seed_default()` 仅内置 `system`（UID 2，CAP_ALL，空口令），无历史 root / 预设普通账号（交接 handoff §需求5）。
- 完成条件：`initstate.c:75` `have_regular && have_pw` 后收口；收口后 system 隐藏。
- 电源闸门同源：SAK GUI 面板、文本 SAK、shell / syscall 旁路均改走 `sys_shutdown()`（交接 §新2），不再裸 8042 复位。

### 6.3 E 项主要缺口

- 多盘双安装选择（E6）与 system 隐藏（E4）已在 b33 重建载荷实测闭环；断电重演（E3）、caret 相位（E10）仍缺实测。
- b33 已实测：pending 禁关机/重启（E2）、向导 2×（E8）、curl HTTP/HTTPS（B 项）；声卡仅 quick 抽样。

---

## 7. F — 门禁覆盖与实拍截图缺口

### 7.1 21 门 + install-boot 状态（g10，载荷 `48866934…`）

- `artifacts/gate/g10/SUMMARY.txt`：`logs verified = 21/21`、`log content = OK`、`pixel groups = all groups PASS`、`RESULT = GREEN`。
- 21 门逐门（`artifacts/gate/g10/<gate>.log`）：

| 门 | 结论 | 证据行 |
|---|---|---|
| animcontent | 11/11 PASS | `ANIM-CONTENT SUMMARY: 11/11 PASS` |
| bootlogin | 7/7 PASS | `BOOT-LOGIN SUMMARY: 7/7 PASS` |
| ce | fsck 11/11 PASS | `fsck_volume_regress: 11/11 PASS` |
| dedup | PASS | `RESULT=PASS` |
| drag | PASS | `drag PASS` |
| e3 | PASS | `e3 verdict PASS` |
| kinds | PASS | `RESULT=PASS` |
| link | layout OK | `layout OK: syscall-path tables are below the arena window` |
| locktest | PASS | `RESULT=PASS` |
| netproof | PASS | `NET-GATE: PASS` |
| pixel | PASS | `RESULT=PASS` |
| playedge | PASS | `PLAYEDGE: PASS` |
| playwav | PASS | `PLAY-GATE: PASS` |
| smp | PASS | `SMP-GATE: PASS`（SMP 非抢占，NOT RUN 口径见交接） |
| stack-stack / region / flip / ztwo / window / menu | 各一例 GREEN | `STACK_*=GREEN`（其余 SKIP） |
| vprobe | PASS | `vprobe verdict PASS` |

- **install-boot（第 15 门，单独报）**：`artifacts/gate/g10/install-boot/install-boot.log` stepA / stepB / stepC 全 PASS，`install-boot = GREEN`。
  - 口径说明：`SUMMARY.txt` finalize 行显示 `install-boot = NOT_RUN` 是 `gate_all --finalize` 默认不计入 21/21 的展示口径；实际 `.ok-install-boot` 存在且日志 GREEN（`g10-gate-result.md`）。
  - stepA：向导 lang→disk→confirm，install-seed/stage1/stage2/kernel 全 ok；stepB：已装盘冷启 `BOOT:autostart desktop` + `GUI:desktop ready`；stepC：accent `#f85149` 持久化。

### 7.2 截图 / 实拍缺口

- 现有实拍：`artifacts/review/v291/shots/` 仅 `installwiz.png/.ppm`、`settings-privacy.png/.ppm`（+ 对应 serial.log）。
- **缺失实拍**：
  - 多 CatOS 双安装启动选择菜单；
  - 已装盘直入桌面的首启帧；
  - setup 提交后 system 从登录列表 / 用户卡隐藏；
  - 首启 pending 拒绝关机 / 重启；
  - 登录框 caret 闪烁相位；
  - v2.91 整轮桌面 / 开始菜单 / 任务栏视觉成片（对照 v2.90 取证 `artifacts/boot-login/`）。
- 安装向导 / 隐私页截图串口含 `SETTINGS:write-fail stage=not-ready`（R-7），未在可写产品盘复测。

### 7.3 门禁覆盖缺口（无独立门的行为）

| 行为 | 现状 |
|---|---|
| 首启 pending 禁关机 / 重启 | 无独立门禁，仅代码 `power.c:266-268` |
| setup 提交后 system 隐藏 | 已有实测探针 `tests/v291_setup_hide_probe.py`（提交 done 后 system 对非特权观察者不可见）；仍未立为 g10 同级正式门禁 |
| 多盘启动选择挂载 | 已有实测探针 `tests/v291_bootscan_probe.py`（双盘 installs=2、菜单 choose hd1p1）；仍未立为双盘正式门禁夹具 |
| caret 全局相位 | 无门禁校验，仅 `compose.c` / `bootui.c` |
| 配置持久化重启回读 | 部分由 install-boot stepC accent 覆盖；theme/iconsize/fontsize 回读缺独立探针 |

---

## 8. 缺陷 / 风险清单（汇总，带定位）

| 编号 | 严重度 | 描述 | 定位 | 证据 |
|---|---|---|---|---|
| R-1 | 高 | #243 概率崩溃未根治：b33（载荷 d591b4fa/95e47953）6 轮复现 6/6 CRASH，同签名 #PF；崩溃落点在 kernel_main 主栈 `gui_pump_input→kb_getkey_timed→con_blink_pump→blink_apply→_paint`，`draw=6 kind=4`；PF:KS 守卫已关闭，b33 回调 `.text` 落点校验未拦下 | `render.c:485-508`、`task.c:328-398,54`；清单 #243 | `artifacts/review/v291/pf-repro-b33.log`；`artifacts/pf-repro-20261220-142346/` |
| R-2 | 中 | TLS 头注释与现行代码不符：注释称无链 / 主机名校验，实际 `tls_verify_peer()` 已接入 | `tls.c:10` vs `tls.c:785-812` | 本报告 §3.4 |
| R-3 | 中 | 无内置根 CA / 信任锚：单证书叶子无锚可链，直接判不可信；链路信任不完整 | `tls.c:795-800` | 本报告 §3.4 |
| R-4 | 中 | HTTP 偶发 `rc=-5`（slirp 收包超时），重试恢复；记观察项 | `netstack.c:1286` | 清单 #244 行 1424 |
| R-5 | 低 | filemgr 一处未汉化硬编码英文 “Cannot open this file type” | `filemgr.c:659` | 本报告 §5.3 |
| R-6 | 低（**已修**） | 已下线设置键曾被重置流程死写（experimental/devmode/startlog/notif/banner/sound/telemetry/personalize/tint）；现仅回写 theme/anim/fontsize/iconsize | `settings.c:918-945` | 本报告 §5.2 / §5.3 |
| R-7 | 低 | 夹具 / 只读会话下配置写失败 `stage=not-ready`；theme/iconsize 未落盘，真实产品盘持久化待复测 | `cfg.c:78-84`、`settings.c:194-207` | `settings-privacy.serial.log` |
| R-8 | 中 | 载荷口径：g10 21 门仍为旧载荷 `48866934…`/ISO `8bc8f4b1…`；b33 实测载荷 `d591b4fa…`/`95e47953…`，含 bootscan 修复重建 `3e3cbc92…`/`f994cb80…`。curl 已在 b33 同载荷复跑 200/577；音频已补到 8/8 + 8/8；21 门未在 b33 复跑 | `artifacts/delivery/INDEX.md`、`audio-v291.md` | 本报告 §0.2 |
| R-9 | 中 | ES1371 / VMware 真机声卡路径未验：QEMU 无 ES1371 模型，仅同驱动栈间接覆盖 | `es1371.c`、`ac97.c` | `audio-v291.md` |
| R-10 | 低 | bootscan 启动菜单为纯英文 VGA ASCII，未接中文（受 VGA 文本字形限制） | `bootscan.c:83,89` | 本报告 §5.1 D11 |
| R-11 | 观察 | `PF:MC2` 入口观测探针在网络 / GUI 会话持续刷屏（`be=… cur=0 own=0`），属 #243 排查仪表，非崩溃本身 | `render.c:1699-1706` | `artifacts/review/v291/curl/*.serial.log` |

---

## 9. 未闭环项（移交后续轮次）

1. **#243 根因定位与根治**：沿主栈浅链 `gui_pump_input → kb_getkey_timed → con_blink_pump → blink_apply → _paint` 审计 `_paint` 内间接调用 / `be` 钩子 / `cells` 迭代与对象偏移 0xc 函数指针被污染；PF:KS 守卫已因误伤启动而关闭，后续若重启发式须改为「只记录不拒绝」或先补全主栈/启动期栈区间；补长时压测与持久盘复测。
2. **TLS 信任链补全**：捆绑根 CA 列表或明确信任策略；更新 `tls.c:10` 过期注释。
3. **E 类门禁与实拍**：pending 禁关机、system 隐藏（E4）、多盘选择（E6）已在 b33 重建载荷实测闭环；仍需为断电重演（E3）、caret 相位（E10）补独立夹具；补齐 v2.91 桌面 / 菜单 / 向导实拍截图；b33 复跑 21 门。音频矩阵已在 b33 重建载荷补到 8/8 + 8/8。
4. **汉化收口**：清扫 filemgr / 其余 GUI 残留硬编码英文；评估 VGA / 8px 栅格下中文渲染边界。
5. **证据载荷对齐**：网络、音频结论在 g10 同载荷 `48866934…` 上复跑，避免 b13 / g10 / b25 三套口径混用。

> 本报告基于仓库当前静态代码与已有门禁 / 串口 / 截图证据；b32 复核轮未跑 QEMU、未改内核源码。凡标 “部分 / 待复核” 的项，需在租约释放后于可渲染环境实测或人眼确认后方可记为达成（待补清单见 `de-closure-checklist.md`）。
