# CatOS v2.92.5（设置页液态玻璃）独立功能验收终审报告

> 验收性质：只读审阅，未改代码、未重编、未跑新测试。验收人：独立功能验收终审子代理。
> 验收基准：仓库 `/home/user/Doubao/chats/38453665424926722/CatOs`，HEAD `8bc6340e105fe17af072d3cca689500d590db719`（含实现提交 `19a37f8c` + 验证提交 `8bc6340e`）。
> 验收日期：2026-12-23。
> 说明：本报告只做**功能/正确性**终审；审美观感结论另见 `aesthetic-r5.md`（其意见作为风险项记录，不改变功能判定）。

---

## 1. 检查项清单与结论

| # | 检查项 | 结论 | 关键证据 |
| --- | --- | --- | --- |
| 1 | 交付 ISO 完整性（尺寸 / sha256） | **PASS** | `artifacts/delivery/catos-v2.92.5.iso` = 12,855,296 B；sha256 `de26d6e0c88fea8e2118c65a78ee266518a7015d719feacfc31db5cd3005a752`，与任务口径、`artifacts/gate/g22/sha.txt` 一致。`kernel_v25/catos.iso` 同 sha，为同一镜像副本。 |
| 2 | ISO → 载荷解包一致性 | **PASS** | `python3 tools/verify_iso_payload.py <iso> kernel_v25/build/kernel.bin` → `RESULT=MATCH`；blob sha256 `688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0`，offset 10,725,376，SIZE 2,088,904。磁盘上 `kernel_v25/build/kernel.bin` 2,088,904 B，sha256 同上，与门禁 SUMMARY 首行、`sha.txt` 载荷行一致。 |
| 3 | 门禁 g22 总体 | **PASS（附 CAVEAT）** | `SUMMARY.txt`：`RESULT = GREEN`，`logs verified = 21/21`，`log content = OK`，`pixel groups = all groups PASS`。runner.log 10 个分片 + install-boot 全部 rc=0；`.ok-*` 标记 11 个齐全；logcheck 自检 5/5 OK。 |
| 4 | g22 分片明细（pixel / drag / 栈 / 音频网 / 动画登录） | **PASS** | `pixel.log` 10 组（dark, dots, dots-hc, dots-term, tbar-keys, dlg, corner, st-grow, im-grow, br-grow）全部 `RESULT=PASS` rc=0；`drag.log` 2/2 PASS（deny PASS、drag PASS，damage_area=48216）；`ce.log` fsck 11/11 PASS；其余分片日志无 FAIL/ERROR（`logcheck-selftest.log` 命中的 "ERROR" 是自检 RED 样本，属预期）。 |
| 5 | install-boot（安装→磁盘启动→重启持久化） | **PASS（附 CAVEAT）** | `install-boot/install-boot.log`：stepA 安装 stage1/stage2/kernel ok → `IB:install-ok`；stepB 磁盘 stage1 `magic=0x43415431`、`installed=yes`、`installed-shell`、`desktop-up`；stepC 重启后 `installed=yes`、`cfg accent=#f85149`、`desktop-up`，三步骤均 PASS，文件尾 `RESULT = GREEN / install-boot = GREEN`；`.ok-install-boot` 存在，shard 日志 rc=0，stepC `.stepC.out` `RESULT: OK`，readback 磁盘镜像已生成。 |
| 6 | #243 鼠标压测（3 轮 no-crash） | **PASS** | `pf/summary.md` / `summary.json`：3 轮全部 valid、`crashes=false`、verdict=no-crash、481 帧/轮、`pfks=[]`；触发率 0/3 = 0.0%。3 份 `run-01..03/result.json` 一致（eip/cr2/esp/cs/err 均 null，stack 空）。3 份 serial.log 经 grep：`VK:BAD / PANIC / TRIPLE / CRASH / PF:KS / FAULT` 命中数均为 0。 |
| 7 | 三主题静态实拍（9 张） | **PASS** | `artifacts/review/v2925/ui/` 9 张 1280×1024 8-bit RGB PNG（classic/fresh/upstream × 通用/个性化/关于）。抽审：classic 个性化（深灰卡片、蓝轨白 knob 右置）、fresh 个性化（薄荷奶油、teal 开关、白纸面）、upstream 个性化（钢蓝窗框、白纸面保留、侧栏未加压亮线）；classic 关于页显示 `CatOS v2.92.5`，版本号已上屏。11 份 `.serial.log` 坏标记计数全 0。 |
| 8 | 液态玻璃 on/off 对照 | **PASS（附 CAVEAT）** | on：`glass-on-personal.png` 经典深色态，卡片磨砂底、开关蓝轨白 knob 右置；off：`glass-off-personal.png` 普通面板、开关灰轨白 knob 左置，串口 `CFG:get key=glass val=off`。off 态由种子盘 `/etc/style glass=off` 出图，未由真实点击路径直接产生（见缺口 G1）。 |
| 9 | 交互流畅度（桌面 / 设置页） | **PASS（附观察项）** | `interact-desktop.json`：idle 23.95 fps / 18.74 ms，active 29.68 fps / 18.28 ms；`interact-settings.json`（玻璃 on）：idle 17.92 fps / 22.20 ms，active 22.26 fps / 19.89 ms。设置页 idle 帧数少（4 帧）系既有帧门控节流，活动段 ~19.9 ms 仍在既有 ~30fps 吞吐区间；桌面与 v2.92.3/v2.92.4 基线持平，未见玻璃装饰引入逐帧模糊或掉帧。 |
| 10 | 源码改动面（是否越界） | **PASS** | `git show 19a37f8c --stat`：仅 4 文件——`catos_version.h`（2.92.4→2.92.5）、`settings.c`（+90 行）、两份评审文档。`19a37f8c → 8bc6340e` 之间只新增 artifacts/tests/tools 与文档，**未触碰** `glass.c` / `compose.c` / `chrome.c` / 令牌主题 / 其他应用源码。当前工作树 `kernel_v25/` 干净。 |
| 11 | 玻璃默认开启 + 可切回普通样式 | **PASS** | `settings.c` `st_load()`：`st_glass_on = 1`（默认开），仅当 `cfg_get(ST_PATH,"glass")` 读到 `off` 才关。`st_card()` 仅在 `st_glass_on` 时挂 `st_glass_card_render`；`st_build_sidebar()` 仅在开时挂 `st_glass_side_render`；关闭时回落到既有默认面板渲染，无残留自定义 render。 |
| 12 | 持久化 `/etc/style glass=on|off` | **PASS（附 CAVEAT）** | 写：`st_glass_toggle_click` → `st_save_kv(ST_PATH, "glass", on/off)` → `cfg_set`；只读会话经 `ro_mode_active()` 拦截并提示，失败打 `SETTINGS:write-fail` 不假成功。读：`st_load()` 经 `cfg_get(ST_PATH,"glass",v,16)` 恢复。键名 `glass` 与既有 `style/iconsize/tint` 无冲突；值 `"on"/"off"` 长度在 16B 缓冲内。 |
| 13 | 低内存 / 全局玻璃关闭退化 | **PASS** | `st_glass_card_render`：高光条 / 内阴影仅在 `glass_enabled() && !up` 时绘制；全局关闭或上游风味跳过装饰线，仍保留混色磨砂面 + 1px 描边。`st_glass_side_render`：上游直接 return，`!glass_enabled()` 直接 return。新代码未新增逐像素混合或额外高斯模糊。 |
| 14 | 回归风险：堆分配 / 空指针 / 未声明引用 | **PASS（附 CAVEAT）** | 新增代码路径无 `malloc/free/kvmalloc/kvmfree`；复用既有 `tg_slots[24]` 槽位。`tg_render` 对 `sl && sl->ptr` 判空，`st_toggle_click` 对 `!sl || !sl->ptr` 返回；`st_glass_toggle_click` 不读槽位、直接翻转状态，空槽也不会崩。`st_rebuild_content` / `st_glass_toggle_click` 前向声明齐全；编译链接通过（门禁 kernel.bin 即由该源码构建）。新增代码段无新编译告警（build.log 中 settings.c 告警均位于既有函数 1369/1591/1615 行）。 |
| 15 | 主题基线 / 其他应用不被污染 | **PASS** | `st_glass_on` 为设置页文件内静态状态，不外泄；全局 `glass.c` 的 `g_on` 与窗口级模糊/折射/高光流水线未改；设置页改动不影响桌面、文件管理器、终端等其他应用的玻璃基线。 |

---

## 2. 风险与观察项

- **R1（文档/口径不一致，非功能缺陷）**：`SUMMARY.txt` 第 6 行仍打印 `install-boot = NOT_RUN`（模板残留文字），但同目录 `install-boot.log`、`.ok-install-boot`、runner.log rc=0、stepC `.stepC.out RESULT: OK` 均证明 install-boot 实际 **GREEN**。判定以分片证据为准；建议下轮修 SUMMARY 模板文案。
- **R2（持久化端到端未实证）**：`glass=off` 的读回路径由种子盘出图验证；"会话内点击写入 → 重启后读回" 的完整闭环没有直接截图/串口证据。写路径复用既有 `cfg_set/cfg_get` 与 ro 拦截，代码面可信，但跨盘重启落盘未单独取证。
- **R3（槽位计数累积，边缘场景）**：`tg_n` 只在 `gui_settings_open()` 清零（L1461），`st_rebuild_content()` 不复位；本轮新增的玻璃开关每次重建个性化页再占 1 槽。槽位上限 24，判空保护保证**不崩溃**；但同一会话内重建超过 24 次后，超出槽位的新开关不再绑定 `usr`，表现为开关状态显示/落盘停止，不影响其他页面。属既有计数模式叠加新槽位，触发概率低，建议后续在 `st_rebuild_content()` 入口补 `tg_n = 0`。
- **R4（性能观察）**：设置页活动段 22.26 fps / 19.89 ms，低于桌面 29.68 fps；空闲段受帧门控节流。现有数据在基线内，但 64MB 低预算下玻璃卡片装饰 + 窗口级玻璃缓冲仍需持续观察 `alloc_fail / deg`（stepC 串口快照 `alloc_fail=0 deg=0 heap=20443136`）。
- **R5（审美分歧，记录在案）**：`aesthetic-r5.md` 对液态玻璃观感给出「不认可（需一轮迭代）」意见——当前更接近「提亮纯色面板 + 细描边 + 1px 线」，磨砂透出 / 折射 / 镜面层次偏弱，fresh 卡片边界过弱。该意见不影响功能验收结论，但列入下一轮观感迭代待办。
- **R6（REPORT 阶段性措辞）**：`REPORT.md` §3.1/§4 出现「本轮未改产品源码、未重打 ISO」表述，该句对应验证轮（8bc6340e）；实现轮 19a37f8c 确改了 settings.c 与版本号并重打了 ISO。建议措辞按「实现轮 / 验证轮」分阶段写明，避免追溯误读。

## 3. 已知缺口（任务指定判断是否阻塞）

### G1. 真实指针点击 / 切页 / 拖滑块交互序列未直接取证 —— **不阻塞验收（CAVEAT）**

- 事实：探针 shell 路径下 HMP 相对鼠标在 guest 内落点欠交付（8×8 白方块、落点漂移），方向键钩子在设置页开窗后未挂焦点；`tests/v2925_ui_interact.py` 中 nav-general / nav-to-personal / drag-before / drag-after 等中间帧未进入最终交付目录。真实点击开关、侧栏切页、标题栏拖拽、滑块序列没有由真实输入路径直接出图。
- 已有的替代覆盖：
  - 开关 on/off 状态由种子盘 off 态 + 默认 on 态实拍对照；
  - 指针派发 / 拖拽路径由门禁 `drag.log`（deny + drag 2/2 PASS）与 pixel 几何组（st-grow/im-grow/br-grow 等）覆盖；
  - 点击处理器 `st_glass_toggle_click` 结构与既有 `st_toggle_click` 同构，判空完整，无堆操作。
- 阻塞性判断：本轮功能（玻璃态渲染、可切回、退化、不越界、不崩溃）均有代码或静态证据支撑；缺口集中在**交互链路的端到端实拍**，不构成功能阻塞。列为下一轮待办：焦点挂到设置窗后再注入方向键 / 相对指针，补点击开关、切页、拖滑块实拍序列。
- 其他未闭合：跨重启 `glass=` 持久化读回（R2）；审美观感迭代（R5）。

## 4. 终审 VERDICT

**PASS WITH CAVEATS**

- 交付物自洽：ISO 尺寸/sha、载荷 MATCH、门禁 GREEN、3 轮压测 no-crash、三主题实拍与 on/off 对照齐全，版本号 v2.92.5 已上屏。
- 改动收敛在设置页内部：默认开、可切回、有持久化路径、有低内存/全局关闭退化；未改全局玻璃算法、未碰其他应用与主题基线；无新增堆分配、无空指针崩溃路径。
- 附带事项不阻塞本次验收：install-boot SUMMARY 模板残留文字（R1）、持久化跨重启未端到端取证（R2）、槽位计数边缘累积（R3）、低预算性能持续观察（R4）、审美观感需下一轮迭代（R5）、报告阶段性措辞（R6）、真实指针交互实拍缺口（G1）。

### 关键证据数值（汇总）
- ISO：12,855,296 B，sha256 `de26d6e0c88fea8e2118c65a78ee266518a7015d719feacfc31db5cd3005a752`
- 载荷 kernel.bin：2,088,904 B，sha256 `688633d9a3fea1e6a26a605c6b8af99f5f16b6e1bcfd05d69f73eae8aca6cea0`，verify RESULT=MATCH
- 门禁 g22：21/21 logs，log content OK，pixel 10 组全 PASS，drag 2/2 PASS，install-boot stepA/B/C PASS，RESULT=GREEN
- 压测：3/3 no-crash，481 帧/轮，crash 标记 0
- 实拍：11 张 1280×1024 RGB PNG；桌面 active 29.68 fps/18.28 ms，设置页 active 22.26 fps/19.89 ms
