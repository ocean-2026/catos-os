# CatOS v2.95.0 集成 ISO 客态回归报告（2026-12-26）

- ISO（最终）：`kernel_v25/catos.iso`，13,969,408 B，sha256 `092e76e0b848fe634f6ab679970983fce9b523637790f0243281dd96134143c3`（`kernel.bin` 3,203,056 B）
- 中间构建 `779817f89161958c2c847c4e5840f697740800f20a0ab6576449f6abb9281b9e`：下表回归矩阵在该构建上执行（含 taskmgr ASCII 名称列修复）；其后仅改 `compose.c` 一行（玻璃候选跳过 `ROLE_TASKBAR`，修任务栏顶灰白条）重建为最终 ISO `092e76e0…`，并在最终 ISO 上复跑 GUI 17 帧 + taskmgr 探针（见下）
- 版本：`catos_version.h` = `2.95.0`；集成树 `integ/v2.93-1225`，合并 gui-theme(a830ad19+b099df4f)、gui-upstream(cca21cfe)、gui-perf(366879a5)、https-algos(c041f3eb)、gui-taskmgr(903e5753)、b5-rem(1d513639→fa3bc83c) 及集成侧 taskmgr 名称列修复
- 运行方式：QEMU（`/home/user/qemu-root/usr/bin/qemu-system-i386`，e1000 + slirp），串口 + screendump
- 最终 ISO `092e76e0…` 上复跑：`tests/v295_gui_fix_probe.py` 17 帧全出图 bad=-（`v295gui3.log`）、`tests/v295_taskmgr_probe.py` PASS 7/7（`taskmgr-final.log`）；其余矩阵项（HTTPS/自举/L3/ELF/Links/webdump）与 `compose.c` 玻璃候选条件无关，未重跑

## 回归矩阵（全部 rc=0）

| 项 | 脚本 | 结果 | 证据 |
|---|---|---|---|
| 任务管理器（问题 6） | `tests/v295_taskmgr_probe.py` | PASS 7/7；`TM:row pid=0 src=0 name=shell`、`pid=1 src=1 name=taskmgr` | `artifacts/review/v295-taskmgr/`、`taskmgr.log` |
| GUI 主题/标题栏帧（问题 1/3/4/5/7） | `tests/v295_gui_fix_probe.py` | 17 帧全出图 bad=-（classic/fresh/upstream 明暗、hc、term/files/browser/tm、inputbox×3）+ `tm-fresh-light` 复跑 rc=0 | `artifacts/review/v295-gui/*.png`、`gui_tm_fresh.log` |
| HTTPS 多站点 + 负例 | `tests/v2941_https_sites.py` | **15/15 PASS**：example.com / httpbin.org / www.baidu.com 均 200 + `TLS:chain ok anchor=alb-outbound-gateway CA` + `trust=verified-root-anchor`；self/mismatch/**expired** 三类各 3 断言（curl (60)、serial `[curl] FAIL rc=-9`、webdump `HTTPS fetch failed: (60)`） | `https_sites.log`、`https-sites/` |
| HTTPS v2.94 全项回归 | `tests/v294_https_verify.py` | **15/15 PASS**（A–K 含 gzip/deflate/chunked/302/redirect loop/`curl -o`） | `https_verify.log`、`https-verify/` |
| 自举固定点（客态两段） | `tools/verify_bootstrap.sh --iso … --port 4821` | PASS：CC2==CC3 259,349 B md5 `4dd76c58c3847d525c0b4337102f93d7`（与 B5 后宿主固定点一致） | `verify-boot/`、`verify_boot.log` |
| L3 ldce 自举链 | `tests/l3_ldce_guest_probe.py <iso>` | ALL PASS（banner `multi-module link OK`，三段 exit 0） | `l3_ldce.log`、`l3_ldce_serial.txt` |
| Linux ELF | `tests/linux_elf_probe.py --fixture hello|file|sys` | 3× PASS | `elf_hello/`、`elf_file/`、`elf_sys/` |
| Links musl | `tests/links_local_probe.py`（ET_EXEC + PIE） | 2× PASS（`/bin/links-musl.elf -dump /TEST.HTML` 出 `Links Probe Heading`） | `links_exec/`、`links_pie/` |
| webdump 内置命令 | `tests/v294_webdump_local_probe.py` | PASS | `webdump_local/` |

## 7 项 GUI 缺陷在 v2.95.0 上的状态

1. **文字压扁**：根因（8px 粗体只画上半：`f8_ascii_bold` 写 16 行 vs `cov_at(eight=1)` 只读 8 行）已修（b099df4f）；客态 hc/classic/fresh Settings 帧里粗体标题、正文行高正常（`hc-personal.png`、`classic-dark-personal.png`）。残差：8px 非粗体 ASCII 字模由 VGA 8×16 两两 OR 压成 8 行，体高天生偏矮（字模问题，非管线裁剪；v2.95.0 未换 8×8 专用字模）。
2. **鼠标方块**：16×16 五形状点阵 + XOR 反相 + 白描边 + 形状热点 + 晃动 2× 放大（a830ad19）；各帧实拍可见箭头光标（如 `browser-fresh-light.png` 308,305 处）。`gui cur-probe` 形状走查在探针同会话里被桌面键盘吞掉（串口无 `CURSOR:shape=`），五种形状切换未取得客态断言证据（代码 + 箭头实拍在）。
3. **黑底矩形 / 任务栏灰白条**：黑底矩形 a830ad19 已把设置页左列容器改透明（Settings 帧无黑底块）。**任务栏顶灰白条已修**：根因是任务栏根块（`ROLE_TASKBAR`）被 `compose.c` 玻璃后处理（`glass_capture/glass_apply`）当成浮层窗口——`blend(body,back,8,2)` 把条身 `3A3A48` 压成 `343441`，顶缘镜面高光再提亮 5 行成 `666670`（与用户 `v3.png` 一致）。修：玻璃候选跳过 `ROLE_TASKBAR`。复测：`classic-dark-personal.png` 行 992–999 全为 `3A3A48`、无 `666670`；`hc-personal.png` 任务栏全 `202020`；`upstream-dark-personal.png`/`fresh-*` 任务栏均按令牌着色。
4. **主题 / accent / HC**：classic/fresh/upstream 各明暗 + hc 共 7 帧均正常（`hc-personal.png` = 黑底黄强调白字）；`shot-settings … fresh light` 帧的 Settings 本体仍按启动时持久化暗色绘制（探针不重建块树），light 档在 app 窗（browser/taskmgr/files/term）实拍生效（`browser-fresh-light.png` 等）。accent 即时切换 / 重启持久化未客态跑。
5. **Fresh 输入框**：浏览器地址栏 Fresh 亮态正常（圆角、深字、清晰边框，`browser-fresh-light.png`）；`shot-e3-input` 夹具失效（输入框落 (0,0)，见 `inputbox-fresh-*.png` 为空白大窗），四态未逐项客态核对。
6. **任务管理器只有 shell**：已修并复测 PASS（`shell` K 行 + `taskmgr` G 行，名称为 ASCII kind 名）；`v295-taskmgr.png`、`tm-fresh-light.png`。
7. **上游标题栏**：活动标题条 #1E3A8A 白字 / 任务栏 #9CA3AF / Start 3D 凸起 / 时钟 HH:MM / 壁纸 #06101E（cca21cfe，`upstream-dark-personal.png`、`upstream-light-personal.png`）；非活动标题栏未取双窗对照帧；终端纸面/hover/几何/Aero 玻璃未做。

## 仍开放（如实）

- Links 原生 HTTP 端到端未通（feat/links-port-1224 abb20adb 未合入：响应段未进 rcv_buf）；HTTPS P-384 未实现（uECC 无该曲线）。
- 问题 4 accent/持久化、问题 5 输入框四态、问题 7 非活动标题栏、光标五形状走查缺客态断言证据（探针夹具限制或未覆盖）。
- 多核/SATA、块变量约束求解仅设计文档 + varscope 切片（9/9 宿主 PASS），未接入内核。