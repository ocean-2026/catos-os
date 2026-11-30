# CatOS GUI 增量复核报告（e213985..e6bedcd）

- 复核日期：2026-11-30（UTC+8）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`
- 复核区间：`e213985..e6bedcd`（工作区 HEAD `1363edc`；`e6bedcd..HEAD` 仅证据/截图提交，`kernel_v25/` 零源码差异）
- 复核性质：**只读增量审查**，未改源码、未 git 提交/推送、未起 QEMU。
- 基线门禁（按要求不重算，直接引用）：`artifacts/gate/20261130-2042/`，14/14 GREEN；
  payload sha256 `2c6c2c46917d9c677f07d9ba9f0351ae2f80038c3068ebe1c4524e6b6dfb1ae8`（1,655,008 B）；
  ISO sha256 `cf25e00da43536f85bb1d781a777543b33e26d96661920e4df7df4fad02876df`；`RESULT=MATCH`，offset 10,725,376。

---

## VERDICT = **BLOCK**

- **BLOCK-1（1 项）**：图片查看器（Images）标题条加高 16→20 后，根框高度未同步补 4px，状态行被底边裁切 4px。可定位 `kernel_v25/src/gui/images.c:306`（根高 `VP_H+56`）对照 `images.c:316`（标题条 20）/ `images.c:343`（状态行 16）；复现路径见 §5.1。
- 其余三块（browser 关闭路径/标题条、icons 表扩容、paint 按钮图标分支、build_ce.sh 断言）**未发现功能缺陷**，详见 §1–§4。
- 非阻塞观察 4 条，见 §6。

> 说明：BLOCK-1 为窗口布局算术回归（同轮 browser 已按同类问题补高，images 漏补）。状态文字在成品帧中仍可辨，但状态条底部 4px 被裁、下 padding 丢失，属本 diff 引入的可见回退，建议下一迭代先修再交付。

---

## 1. `browser.c` 标题条 / 关闭路径

### 1.1 结论：✅ 符合（关闭路径无二次释放/无泄漏；标题条占位与 accent 兼容）

| 检查项 | 代码位置 | 判定 | 证据 |
|---|---|---|---|
| 前向声明 | `browser.c:893` `static void br_click_close(...)`；`browser.c:894` `static void br_close_inst(int slot, int report)` | ✅ | 两函数定义分别在 `1111`、`1191`，先声明后使用，无隐式声明告警路径 |
| 关闭钮取值 | `browser.c:1113-1117` | ✅ | `btable_get(id)` → `bl->usr` 取 `br_inst_t *b`；`!b \|\| !b->in_use` 双守卫后 `br_close_inst(b->slot, 1)` |
| `usr` 注入 | `browser.c:952` `cbtn.usr = b;`；`b_button` 经 `desc.c:190-195` 整份 spec 拷贝 | ✅ | 回调拿到的 `b` 与实例指针一致；`b->slot` 在 `browser.c:1187` 分配时写入 |
| 关闭路径二次释放 | `browser.c:1191-1212` `br_close_inst` | ✅ | 入口 `1192` 槽位范围 + `1194` `in_use` 守卫；`1199` 先 `br_close_subtree` 摘块树，`1201` 释放 `phys/img_phys/pool/hist`，`1202` 四指针置 0，`1203` `in_use=0`，`1204` `kvmfree(b)`，`1205` `pool[slot]=0`，`1206` `br_inst_id[slot]=0`，`1207` 单次 `inst_unregister(iid)`。同一缓冲只 free 一次并置空；回调侧 `in_use` 守卫阻断二次进入 |
| 泄漏（新增标题条/按钮块） | `browser.c:937-955` 标题条、`966-974` 工具条按钮 | ✅ | 块表归属 `btable`，关闭由 `br_close_subtree`（`1199` → `b_remove(root)`，`878-887`）整树摘除；未发现脱离块表的自持块需要手工释放 |
| 根高算术 | `browser.c:927` 根高 `BR_VP_H+86`=300+86=**386** | ✅ | 子块：标题条 20（`941`）+ 工具条 22（`958`）+ 视口 300（`985`）+ 状态行 16（`989`）= 358；间隙 3×4=12；上下 padding 8+8=16；合计 358+12+16=**386**，与根高严格相等，状态行完整落在根框内 |
| accent 兼容 | `browser.c:942` `title.role_bg = ROLE_BAR`，且标题条是 root **首个直接子块**；`registry.c:35-43` `reg_title_accent` 遍历 root 直接子块按 `role_bg` 匹配 | ✅ | 聚焦：BAR→ACCENT；失焦：ACCENT→BAR（`registry.c:222-223`）。标题条顺序在工具条/视口/状态行之前，`reg_title_accent` 首个命中即本条，口径一致 |

### 1.2 补充核对

- Esc 关闭路径 `browser.c:1262` 与关闭钮、`gui_browser_close`（`1217` 逆序遍历）汇同一 `br_close_inst`，无第二条释放路径。
- 标题条文本叶子 `browser.c:943` 走 `b_text`，按本轮 `desc.c:167-169` 新规强制透明底，不会自带 panel 底把 accent 条割段。
- 遗留观察（非本轮引入）：`br_open_instance`（`1288-1302`）若 `inst_register` 返回 0，UI 已建但未登记，仍按既有降级口径处理；不在本 diff 改动范围。

---

## 2. `icons.c` 表扩容与 `icon_glyph_run()`

### 2.1 结论：✅ 符合（无越界；共用单表；scale 坐标正确）

| 检查项 | 代码位置 | 判定 | 证据 |
|---|---|---|---|
| 表维度扩容 | `icons.c:16` `ICON_GLYPH[9][16]`；新增第 8 行猫头字形 `56-61` | ✅ | 9 图标 ×16 行 ×16bit = 288B 静态，注释口径一致（`icons.c:9`） |
| 越界守卫（icon_draw） | `icons.c:76-77` `ic = b->icon; if (ic >= 9) ic = 0;` | ✅ | idx 8 合法；≥9 回落 0（menu） |
| 越界守卫（glyph_run） | `icons.c:144-145` `if (idx >= 9) idx = 0;` | ✅ | 同上口径，第二入口同样有闸 |
| scale 非 1 坐标 | `icons.c:150-155` `px = x0 + col*scale + sx`，`py = y0 + row*scale + sy`；返回 `16*scale` | ✅ | 行列 ×scale 再补子像素偏移，任意正 scale 几何自洽；`scale<=0` 在 `143` 早退返回 0 |
| 表共用、无第二份循环 | `icons.c:78` 与 `146` 均引用同一 `ICON_GLYPH`；混合路径同走 `blk_cov` + `blk_px_blend` | ✅ | 未抄第二份位图/第二套混合循环；`icon_glyph_run` 头注明确要求调用方不得再抄循环（`gui_int.h:110` 声明一致） |
| 越界像素保护 | `icons.c:151` `blk_cov(b, px, py)`；`paint.c:758` 块外返回 cov=0 | ✅ | 坐标未在函数内显式钳制，靠覆盖率走廊裁掉块外像素，与 `icon_draw` 既有口径相同 |

### 2.2 遗留观察（非阻塞）

- `desc.c:150` `b_icon()` 构造器仍按旧口径掩码 `b->icon = (uint8_t)(ic & 7)`；新图标号 8 走 spec 镜像 `desc.c:84 b->icon = s->icon`（无掩码）进入，当前 Start 按钮路径不受影响。但若后续有人用 `b_icon(parent, spec, 8)` 传第 8 号，会被折成 0。建议掩码改 `& 15` 或去除（见 §6 N2）。

---

## 3. `paint.c` `BLK_BUTTON` 图标分支

### 3.1 结论：✅ 符合（钳制/着色/互斥均正确）

| 检查项 | 代码位置 | 判定 | 证据 |
|---|---|---|---|
| 分支互斥 | `paint.c:1032` `if (b->img && *b->img)`（svg 分支）→ `else if (b->icon)`（内置字形分支） | ✅ | 同一按钮不会两套图标并画；`img` 优先，`icon` 兜底 |
| `ix/iy` 计算 | `paint.c:1038-1039` `ix = b->x + (pad_l ?: 4)`；`iy = b->y + (b->h - 16)/2` | ✅ | 左缩进取 `pad_l` 缺省 4；纵向居中 |
| 横向钳制 | `paint.c:1040` `if (ix + 16 > b->x + b->w) ix = b->x + b->w - 16;` | ✅ | 窄按钮图标右缘不越块 |
| 纵向钳制 | `paint.c:1041` `if (iy < b->y) iy = b->y;` | ✅ | 矮按钮图标顶不越块；下缘越界由 `blk_cov` 裁 |
| 着色（反色） | `paint.c:1026-1027` 未聚焦 `fgc=fg`；聚焦 `fgc=bg, bgc=fg`；`1042` 图标以 `fgc` 绘制 | ✅ | 聚焦反色时图标随文字一起反转，着色口径与 svg 分支 `button_icon_blit(b, ic, fgc)`（`1035`）一致 |
| 文字区让出 | `paint.c:1043` `l_inset = 16 + 3 = 19`；`1045` `txt_draw_block_lr(b, fgc, l_inset, 0)` | ✅ | 图标 16px + 3px 间隙，文字不从图标下穿过 |
| 尺寸适配 | Start 按钮 `chrome.c:1407` 72×24，`pad_l=4`，`icon=8`；字形 16px 在 24px 高内纵向居中 | ✅ | `iy = y+(24-16)/2 = y+4`，不越框 |

### 3.2 补充核对

- `fg/bg/border_on/bw` 均在 `paint_node_body` 函数作用域内（`paint.c:971-976`），按钮分支复用，无未定义引用。
- 分支 `scale=1` 硬编码（`1042`）：当前按钮图标均为 16px 档；`icon_glyph_run` 预留 scale 参数供后续放大，不构成缺陷。

---

## 4. `build_ce.sh` / `build.sh` 构建脚本

### 4.1 结论：✅ 符合（非空断言不会误伤正常路径；LD 列表无变化风险）

| 检查项 | 代码位置 | 判定 | 证据 |
|---|---|---|---|
| `.o` 非空断言 | `extapp/build_ce.sh:90-94` 遍历 `$NAME / ce_stub / ce_app`，`[ ! -s ...o ]` 即 `exit 1` | ✅ | 三个 `.o` 在 `70`（`$NAME.o`）、`72-73`（`ce_stub.o`）、`75-76`（`ce_app.o`）**无条件编译** |
| ce_app.o 被跳过的路径 | `81-86`：应用自定义 `__ce_api` 时 `LINK_CE_APP=""`，**仅从 LD 命令行剔除，不跳过编译** | ✅ | 不存在"合法不产出 `ce_app.o`"的构建分支；断言在自定义 `__ce_api` 路径上也不会误报。跳链接 ≠ 跳编译 |
| LD 列表 | `117-119` `"$NAME.o" "$CEBASE/build/ce_stub.o" $LINK_CE_APP` | ✅ | 本 diff 未改 LD 列表；`LINK_CE_APP` 空串时自然省略，与旧行为一致 |
| 前置失败语义 | 脚本 `set -e`（`16`）：编译失败本就会提前退出；断言只补"0 字节截断/并发写"这一 `set -e` 抓不到的情形 | ✅ | 报错文案点明并发/中断原因，不把截断误判成源码坏 |
| `build.sh` | 区间内 `git diff --name-only -- kernel_v25/build.sh` 为空 | ✅ | 主内核构建脚本本区间零改动 |

### 4.2 残留说明

- `ce_app.o` 在自定义 `__ce_api` 路径下被编译但不链接，属既有行为（多余一次编译），本轮未改、不构成风险。

---

## 5. BLOCK 项明细

### 5.1 BLOCK-1：Images 窗口状态行被底边裁切 4px（根高漏补）

**位置**

- `kernel_v25/src/gui/images.c:306`：根框 `blk_spec root = im_panel(LAYER_WORK, VP_W + 16, VP_H + 56, 1);`（`VP_H=400` → 根高 **456**，未随标题条加高而调整）。
- `kernel_v25/src/gui/images.c:316`：标题条 `title = im_panel(LAYER_WORK, VP_W, 20, 0);`（本 diff 由 16 改为 **20**）。
- `kernel_v25/src/gui/images.c:333`：视口块 `b->req_h = VP_H`（400）。
- `kernel_v25/src/gui/images.c:343`：状态行 `blk_spec st = im_panel(LAYER_WORK, VP_W, 16, 0);`。

**算术复核**（根 `pad_t=8, pad_b=8, gap=4`，`images.c:307-308`；默认 `OVF_CLIP=0`，`include/gui/block.h:44`）

| 项 | 高度（px） |
|---|---:|
| 根框内容高 ch = 456 − 8 − 8 | 440 |
| 标题条 | 20 |
| 视口 | 400 |
| 状态行 | 16 |
| 间隙 2×4 | 8 |
| 子块合计 + 间隙 | 444 |
| **溢出** | **4（状态行底部被裁）** |

- 改动前：标题条 16 → 16+400+16+8=440，与 ch=440 严格相等；改动后标题条 +4，根高未补，状态行被 `clamp_child`（`layout.c:19-31`）裁到内容框底，可见高度 12/16，底部 padding 8px 丢失。
- 对照：同轮 browser 已把根高从 `+56 → +78 → +86` 补齐（`browser.c:927`，见 §1.1），images 漏做同型补偿。

**复现路径**

1. 启动镜像 → 任务栏 Start → 菜单打开 **Images（图片）**；
2. 观察窗口底部状态行（`unsupported format` / `blocks=` 信息条）：文字贴在窗口底边线上，状态条底部 4px 与下 padding 被裁入边框；
3. 静态复核：`VP_H=400`（`images.c:27`），按上表算术即得 4px 溢出；成品帧 `artifacts/final-shots-r2/13-images.png` 中状态文字位于窗口最底边、无下留白（对照 `14-browser.png` 状态条距底边有正常留白）。

**建议修法（任选其一，不在本审查内改动）**

- 根高 `VP_H + 56` → `VP_H + 60`（460），补足标题条多出的 4px；或
- 标题条高度回落 16，与根高预算对齐。

**影响面**：仅 Images 窗口；不崩溃、不泄漏；状态文字 8px 字形在 12px 可见高度内大体仍可辨，但条底/下 padding 缺失，属可见布局回退。现有 14 门门禁不含 Images 状态行几何断言，故未被绿跑拦住（见 §6 S1）。

---

## 6. 非阻塞项与建议

### 6.1 非阻塞项

| 编号 | 事项 | 位置 | 说明 |
|---|---|---|---|
| N1 | `gui_focus_set(0)` 不清旧根 accent | `registry.c:200-207` | 清槽分支只清 active/钩子，未调 `reg_title_accent(old_root, 0)`。当前清空场景与实例关闭同时发生、根块已摘除，实际无害；若后续出现"根块存活而焦点被显式清空"的路径，残留 accent 不会自动还原 |
| N2 | `b_icon()` 掩码仍为 `& 7` | `desc.c:150` | 第 8 号图标当前走 spec 镜像无掩码路径；构造器掩码未随表扩容到 9，属潜在口径不一致 |
| N3 | 标题条注释陈旧（沿用前轮） | `chrome.c:1235` | 注释仍称"BR 尚未登记 registry"，函数体已是 registry 单源；不影响行为 |
| N4 | `icon_glyph_run` 未做坐标下界钳制 | `icons.c:147-155` | 上界/纵向由调用方 `paint.c:1040-1041` 钳制，块外像素由 `blk_cov` 拦；窄按钮 `ix` 理论上可负，依赖覆盖率走廊兜底，与 `icon_draw` 旧口径一致 |

### 6.2 建议

| 编号 | 建议 |
|---|---|
| S1 | 为 Images（及各窗）状态行补一条几何/墨色门禁断言（状态条完整落在根框内、下 padding 非零），把 §5.1 这类算术回归纳入绿跑覆盖 |
| S2 | 修 BLOCK-1 后回归 `gui imtest` / 桌面图片帧，确认状态行底边与下 padding 正常 |
| S3 | 把 `b_icon` 掩码统一为 `& 15`（或删除掩码，交由表内 `>= 9 → 0` 守卫），消除构造器与 spec 镜像两条路径的口径差 |
| S4 | 评估 `gui_focus_set(0)` 分支补一次旧根 accent 还原，与聚焦移交路径对称 |

---

## 7. 复核范围与限制

- 本次仅静态读码 + 既有成品帧/串口日志核对；未重跑构建、未起 QEMU。基线门禁 14/14 GREEN 与 payload/ISO 哈希按任务给定引用，未重新计算。
- 区间内其余源码改动（`chrome.c` 菜单行去双线/Start 按钮化、`desc.c` 文本叶子透明底、`paint.c` 文本填充与根框描边、`term/filemgr/notepad/settings` 关闭钮语汇统一、`registry.c` accent 切换、`tools/gate_all.sh` 分片/finalize 机制）已浏览，未发现独立功能缺陷；其中 `gate_all.sh` 的 PARTIAL 早退与 `--finalize` 三方一致断言逻辑自洽，基线 2042 全量绿跑通过。
- 未修改任何仓库源码；未执行 git 提交/推送。

---

## 8. 收口确认（fix `df8591e` 后）

BLOCK-1 已由提交 `df8591e` 修复并核销；最终收口结论与同构窗口预算排查见
**`artifacts/review/functional-review-final.md`**：`VERDICT = PASS`。N1–N4 观察项保持记录，未要求修复。
