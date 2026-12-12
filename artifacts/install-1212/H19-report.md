# H19 报告（2026-12-13 04:10–05:00）

基线 `2c88073`。本轮目标：定性 pixel 剩余 `dlg`/`corner` 两组红，重跑 finalize。

## 1. dlg / corner 定性（未修，记 RED，未放宽断言）

### 实测（fresh 当前载荷，`gui np-dlg`，1280×1024）
- 串口 `GUI:dlggeom panel=170,114,328,64 r=8 pad=8 mo=8 b0=178,146,88,24
  b1=282,146,88,24 b2=386,146,88,24`。
- `corner` FAIL：`panel r8 fill=(42,42,52) cut 角未切(=8)；穿模(=4)`。
- `dlg` FAIL：`x=173 面板色段数=0（期望 1）`；`r=8 四角外切点落面板内=4`。
- 角点实测（面板 rect 170,114,328,64）：四角与内切圆外四点全部 `(42,42,52)`
  （=notepad 本体 panel `0x2A2A34`），而不是被圆角切除后的桌面底 `(30,30,38)`；
  面板中段为 `(58,58,72)`=bar，按钮 b1/b2=`(42,42,52)` 直角像素=0。
- 对照帧：`artifacts/render-1212/corner-regression/H9-dlg-pass.png`（P58 旧帧，面板圆角可见）
  vs `H19-corner-now.png`（当前帧，四角透出下层本体）。

### 归因（未二分锁定到具体一刀，如实记录）
- H9 基线 `64ae3e8` → HEAD，角渲染相关源码改动面：
  - `paint.c` 仅 **1 行**：`calm_on()` 的 HC 判定由 `active_style != HC 样式指针`
    改为 `active_token != TOK_HIGH_CONTRAST`（d08f89c）。
  - `compose.c`：0faddf3（surface_off 移位/干净窗重设 target）、d08f89c（玻璃采样下移）、
    f788822（探针槽位）、a76a71a（遮挡方向 later_opaque_covers）。
  - `notepad.c` / `blkgen.c` / `desc.c`（spec→block 角字段拷贝）**本轮无改动**。
- 面板角半径走 cap2 路径：spec `corner_tl=8` → desc.c 下发到 block →
  `resolve_corner` raw=8 → `cap2_bucket(8)=8`（`CAP2_RADII[1]=8`），未被 `<4` 清零；
  该路径**不经过 calm_on 门控**，故那一行 token 判定改动不直接解释 cap2 角未切。
- 最可疑面：**合成/表面顺序**——对话框是挂在桌面根上的 LAYER_OVERLAY 子块，
  四角透出的是 notepad 本体 `0x2A2A34`，提示不透明根窗（notepad 离屏 surface）在
  合成/ blit 时盖回了弹窗角区，与 0faddf3 surface_off 移位或 a76a71a 遮挡判定同域。
  本轮未在二分内确认是哪一刀，**记 RED，不放宽 pixel 断言/容差**。

### 下一轮排查入口
- 弹窗（LAYER_OVERLAY 子块）与 notepad 根窗在 `gui_frame` roots 排序 / surface blit
  次序里的先后；`later_opaque_covers` 是否把覆盖关系算反导致弹窗角区被根窗实底回填。
- `[corner]` 探针 id=10/13/14/15 `ri=-1` 是 calm 阶梯索引，cap2 路径另看
  `fill_round_cap2` 实际下发的 r[4]。

## 2. dark（夹具场景，判死，产品不动）
- `gui sample` 仍落 Installer 语言选择向导（`IB:installed=no` `wizard-first`），
  无任务栏；`(65,65)`、`(640,1009)`、`(20,1009)` 取桌面底。
- 夹具 `reach_text_shell` 已 Esc→Enter 退到文本 shell，重进 GUI 向导按首跑未安装态自开；
  判定**非 surface 吃根窗**。夹具在 wizard-first 会话下达不到桌面 idle，dark 无法判定，
  记 RED（夹具未达到桌面态）。帧 `artifacts/render-1212/dark-frame-H18.png`。

## 3. 门禁口径
- 本轮**无产品代码改动**（工作树仅新增证据帧），payload 仍 `b06b73d9…`，
  H18-final 分片日志继续有效。
- GREEN 13：e3 vprobe locktest drag dedup kinds stack-stack/region/flip/ztwo/window/menu link。
- RED：pixel（dark / dlg / corner）。MISSING：ce（会话夹具，未重跑 600s 门）。
- **13/15**。install-boot 在 v2.83.24 字节副本上三路径 GREEN（H18 已取证，payload 未变）。

## 4. scratch ISO（本轮无代码改动，不重建）
- `artifacts/iso-scratch/catos-v2.83.24.iso` 12,691,456 B，整镜像 sha256
  `3231421258a3998fa7d30927111f140a87d2de8eb13ce18dc4193024acb9f115`，
  payload `b06b73d9…`，`verify_iso_payload RESULT=MATCH`。未进 delivery、未 push。
- 因本轮无产品改动，未重建 ISO；install-boot 沿用 H18 新 ISO 三路径 GREEN。

## 5. 约束
- 只 commit 不 push、不拷 delivery；QEMU 单实例已清；临时盘已删。
- 未改断言迁就红灯；dlg/corner/dark/ce 均如实标红或 MISSING，未写 PASS。
