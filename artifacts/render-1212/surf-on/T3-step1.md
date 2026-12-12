# T-03 第①步：compose.c surface_off 时序 + 干净窗重设 target

时间：2026-12-13 00:09→00:20（本地，只 commit 不 push，未出交付 ISO）
依据 commit `8b4a3d3` 读码结论；只做第①步两件事，未动 `glass_capture` 位置、未动 `bgcache_snapshot`、未碰全局样式。

## 改动（`kernel_v25/src/gui/compose.c` 合成循环）
1. `vbe24_surf_off()` 从「脏窗 paint_node 之后、blit 循环之前」移到 **blit 循环之后**。
2. 离屏 target 提到 `if (root_dirty)` 之外：脏窗重画；干净窗复用上帧持久 buf（pool 按 id 留存），blit 前重新 `surf_target` 再 blit。

## 取证（`artifacts/render-1212/surf-on/`，1280×1024，驱动 `t3_surf_probe.py`）

| 项 | before（改前 ISO） | after（改后 ISO） |
|---|---|---|
| 帧 | `t3-before.png`：W/B 窗体只剩边框，body 全空背景 | `t3-after.png`：W 浅灰底 + B 灰面板 + 移到右下的白 W，窗体正常落屏 |
| GL:sample | c0=c1=0x1E1E26 lum0=30 lum1=30 **diff=0** | c0=c1=0xD2D2D3 lum0=210 lum1=210 **diff=0** |
| GL:blur | raw0=blur0=0x1E1E26（无模糊） | raw0=blur0=0xD2D2D3（blur 仍 == raw） |
| GL:hl-in bg | 0x1E1E26（桌面底色，未随白/深底翻转） | 0xD2D2D3（已不再是桌面底色） |
| RENDER | alloc_ok=2 alloc_fail=0 **surf_win=2 deg_win=0** occl=1 | alloc_ok=2 alloc_fail=0 **surf_win=2 deg_win=0** occl=1 |
| surf_pool | 356400/8000000 | 356400/8000000 |

## 判定：① 部分通过 —— surface 已进影子/屏上，但 GL:sample diff 仍为 0
- **已通**：改前窗体空（影子只有背景）；改后 W/B 窗体落屏，`hl-in bg` 从桌面底色 0x1E1E26 变成浅灰 0xD2D2D3，证明 `g_surf` 不再是 0、blit 不再拷空——**不是**「target 未设 / blit 仍空」。
- **未达 ≥20 判据**：两帧 `c0==c1`，`diff=0`。卡点（按现有证据，未越界改玻璃逻辑）：
  1. 干净窗持久 buf 未在帧2 刷新，B 复用上帧内容，背景 W 移走后采样不变；
  2. `glass_capture` 在 B 中心读到的是 B 自身面板（surface 已合成进影子），而非 B 背后的背景层。
  这两点属玻璃采样深度（第②③④步范围），本轮未动。
- `GL:blur` 仍 `blur==raw`：模糊链未生效，同样留后续步。

## 备注
- 构建 BUILD=0；strict link RC=0，`_bss_end=0x01a2dca8`（BSS 未增）；无 PANIC/#PF/#GP/#UD。
- 未跑 15 门；H9–H13 门禁账照旧记，本块不改动其结论。
