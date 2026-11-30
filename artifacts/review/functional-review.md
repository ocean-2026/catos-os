# CatOS GUI 稳定性重构（P0–P5，六刀）功能/正确性全量审查报告

- 审查日期：2026-11-30（UTC+8）
- 仓库：`/home/user/Doubao/chats/38453665424926722/CatOs`（origin `https://github.com/ocean-2026/catos-os.git`）
- 审查时 HEAD：`e2139855dc8e7d7b0c8b4f6c0be44f898705718b`（`docs(history)` 提交；`kernel_v25/` 与绿构建基线 `08fd5dc` **零源码差异**，见 §1.4）
- 审查性质：**只读审查**，未修改任何仓库源码，未执行 git 提交/推送，未触碰 `/home/user/work/catos-iso-build`。
- 审查口径：对照 `docs/gui-contracts/01~04`、`A7.1-unique-writer-audit.md`、`P4-任务定义.md`、`P5-门禁预算-预支记录.md` 与 `kernel_v25/src/gui/{registry,chrome,compose,layout,paint,input}.c` 实际实现逐条核验。

---

## 0. 结论摘要

**总体判定：通过（可交付）。** 交付链条三箭头逐字节一致；本轮全量门禁 14/14 GREEN；契约—代码一致性抽查的 7 项核心条款全部在代码中落地；红线（版本号、CE ABI、许可证、.bss、栈）未见违规。发现 **0 个阻塞项**、**6 个非阻塞项**（残留历史路径/文档漂移/观测建议），另列 5 条改进建议。

| 维度 | 判定 | 依据 |
|---|---|---|
| 交付链条（PE→bin→ISO payload） | ✅ 符合 | §1：`cmp` 逐字节一致；`verify_iso_payload.py` RESULT=MATCH |
| 门禁全量复跑 | ✅ 符合 | §2：本轮 `20261130-130753`，14/14 GREEN，logs verified=14/14 |
| 几何唯一写者 | ⚠️ 基本符合（有残留历史路径） | §3.1：paint/input 零直写；canvas 嵌入路径残留直写 |
| z 合法来源三处 | ✅ 符合 | §3.2：仅 desc 镜像 / raise / ui_z_front |
| 脏位收口 | ⚠️ 部分符合 | §3.3：paint 位业务路径已收口；layout 位交互路径残留 5 处直写 |
| focus 唯一入口 + kind 单表 | ✅ 符合 | §3.4 / §3.5：`gui_focus_set` 唯一写 active；kind 表单一定义 |
| inst_register 拒收未登记 kind | ✅ 符合 | §3.6：范围 + 表项名空双闸 |
| CE 记录结构单一来源 | ✅ 符合 | §3.7：8 个 typedef 在 `include/*.h` 各恰好 1 次 |
| 版本号 / CE ABI append-only | ✅ 符合 | §4.1 / §4.2 |
| GPL/AGPL 引入 | ✅ 符合（有历史字体许可证备注） | §4.3 |
| 大数组未进 .bss / 8KB 栈 | ✅ 符合（1 条栈帧观测建议） | §4.4 / §4.5 |
| 边界诚实性（无"为绿放宽断言"） | ✅ 符合 | §5：唯一放宽为已记录的墙钟指标；基线常量未降；红证齐全 |
| 用户可见修复 | ✅ 5 条可感知缺陷已修并定位修点 | §6 |

---

## 1. 交付链条自证

### 1.1 产物清单与哈希（本轮实测）

| 产物 | 路径 | 大小（字节） | sha256 |
|---|---|---:|---|
| 内核 PE（objcopy 前中间产物） | `kernel_v25/build/kernel.pe` | 1,750,329 | `be1b96415318d7fb7e5d0d4a9b8183b9aa9d1dbfba5928afee46406197fc559c` |
| 内核二进制（载荷） | `kernel_v25/build/kernel.bin` | 1,654,992 | `346355e54ec44d0167f161114b883cccf08633d9e7f6d28b9e6ddf2ae9812265` |
| 交付 ISO | `kernel_v25/catos-v2.82.iso` | 12,382,208 | `5413bf3916215c50653f6f6d9783951f6c68908a608b98ec11c1bb7a6f388f1c` |
| 构建副本 ISO | `kernel_v25/catos.iso` | 12,382,208 | `5413bf3916215c50653f6f6d9783951f6c68908a608b98ec11c1bb7a6f388f1c`（与交付 ISO 逐字节相同） |

### 1.2 箭头①：PE → bin（`objcopy -O binary`）

命令：`objcopy -O binary kernel_v25/build/kernel.pe /tmp/review-kernel.bin`，随后 `cmp /tmp/review-kernel.bin kernel_v25/build/kernel.bin`。

- 判定：**IDENTICAL（逐字节一致）**。
- 说明：PE 与入库 `kernel.bin` 载荷同源，无手工改 bin 痕迹。

### 1.3 箭头②③：ISO 内载荷 ↔ bin（`tools/verify_iso_payload.py`）

命令：`python3 tools/verify_iso_payload.py kernel_v25/catos-v2.82.iso kernel_v25/build/kernel.bin`，实测输出：

```
ISO sha256     = 5413bf3916215c50653f6f6d9783951f6c68908a608b98ec11c1bb7a6f388f1c
ISO size       = 12382208
payload offset = 10725376
payload size   = 1654992
payload sha256 = 346355e54ec44d0167f161114b883cccf08633d9e7f6d28b9e6ddf2ae9812265
RESULT=MATCH
```

- 判定：**MATCH**。ISO 内偏移 10,725,376、长度 1,654,992 的载荷与 `kernel.bin` 逐字节一致。

### 1.4 源码—产物一致性

- `git diff --name-only 08fd5dc..HEAD -- kernel_v25/`：**空**。绿构建基线 `08fd5dc` 之后仅追加了 `artifacts/`、`docs/history.md` 等文档/截图提交，`kernel_v25/` 源码零改动。
- 本轮门禁 `--no-build` 复用既有 PE/bin/ISO；因源码与基线零差异，**既有产物即当前源码产物**，交付链条自证成立。
- 工作区 `git status --short` 干净，无未提交改动混入产物。

---

## 2. 门禁全量复跑

### 2.1 执行方式

- 命令（脱离调用生命周期，避免沙箱 SIGKILL）：
  `setsid nohup sh tools/gate_all.sh --no-build > /tmp/gate-review.log 2>&1 < /dev/null &`
- 门禁目录：`artifacts/gate/20261130-130753/`
- 未使用 `pkill -f qemu-system-i386`；结束后实测无残留 `qemu-system` / `gate_all` 进程。

### 2.2 SUMMARY 原文（本轮新跑，非旧 SUMMARY 冒充）

```
gate_all 20261130-130753
booted payload sha256 = 346355e54ec44d0167f161114b883cccf08633d9e7f6d28b9e6ddf2ae9812265
logs verified   = 14/14
RESULT = GREEN
```

`artifacts/gate/20261130-130753/sha.txt` 箭头数值：

```
346355e54ec44d0167f161114b883cccf08633d9e7f6d28b9e6ddf2ae9812265  kernel_v25/build/kernel.bin
be1b96415318d7fb7e5d0d4a9b8183b9aa9d1dbfba5928afee46406197fc559c  kernel_v25/build/kernel.pe
5413bf3916215c50653f6f6d9783951f6c68908a608b98ec11c1bb7a6f388f1c  kernel_v25/catos.iso
ISO_BLOB_SHA256=346355e54ec44d0167f161114b883cccf08633d9e7f6d28b9e6ddf2ae9812265
ISO_BLOB_OFFSET=10725376 SIZE=1654992
RESULT=MATCH
```

### 2.3 14 项门禁明细（本轮日志）

| # | 门禁 | 日志 | 本轮判定 | 关键观测 |
|---:|---|---|---|---|
| 1 | ce（CE 记录单来源） | `ce.log` | **PASS** | `counts: gfx_rect_t=1 gfx_blit_t=1 ce_canvas_t=1 cv_present_t=1 ce_blk_rec_t=1 ce_blk_event_t=1 ce_blk_rec2_t=1 ce_blk_event2_t=1` |
| 2 | e3（坏指针/并发） | `e3.log` | **PASS** | `PASS badptr verdict PASS`、`PASS conc verdict PASS`；`steps=2 ok=2 fail=0` |
| 3 | vprobe | `vprobe.log` | **PASS** | `PASS wr/fw/pw verdict PASS`；`steps=10 ok=10 fail=0` |
| 4 | pixel（像素回归 6 项） | `pixel.log` | **PASS** | `6/6 checks passed`；`RESULT=PASS` |
| 5 | drag（拖拽结构序/损伤面积） | `drag.log` | **PASS** | `measured=0 total=5 subtree=2 damage_rects=1 damage_area=768 frame_us=3955 budget_ok=1 b_same=1 result=1`；`SUMMARY 2/2 PASS` |
| 6 | dedup（任务栏去重/IM 可聚焦） | `dedup.log` | **PASS** | `PASS np=1 im=1 unknown=0 click_im=1`；`RESULT=PASS` |
| 7 | kinds（kind 单表完整性） | `kinds.log` | **PASS** | `RESULT=PASS`（n=5 miss=0，见 §5.2） |
| 8 | stack-stack（层叠组） | `stack-stack.log` | **GREEN** | `STACK_BUTTON result=GREEN` |
| 9 | stack-region（关窗区域补齐） | `stack-region.log` | **GREEN** | `REGION_CLOSE result=GREEN`；窗口内部相对关窗前变化 ≥40% |
| 10 | stack-flip（置前后第三方绘制序不变） | `stack-flip.log` | **GREEN** | `RAISE_FLIP result=GREEN` |
| 11 | stack-ztwo（双终端 z 序/active） | `stack-ztwo.log` | **GREEN** | `ZORDER_TERM result=GREEN`；`active == 1` |
| 12 | stack-window（窗口上墨 WINDOW_INK） | `stack-window.log` | **GREEN** | `WINDOW_INK result=GREEN`；状态行墨色 ≥8 |
| 13 | stack-menu（菜单高亮落点） | `stack-menu.log` | **GREEN** | `MENU_SEL_ROW result=GREEN`；首行选中、首行在末行上方、行内墨色 ≥20 |
| 14 | link（链接布局严格检查） | `link.log` | **GREEN**（RC=0） | `_bss_end = 0x0214f558`；仅 warn 级 arena 窗口静态表提示，无 FAIL/拒绝项 |

- 日志个数：14 份 `.log` + `SUMMARY.txt` + `sha.txt`；`logs verified = 14/14`。
- 说明：`link` 门禁脚本 `tools/check_link_layout.py --strict` 本轮单独复跑 RC=0；`link.log` 内 460 行全部为 `[link][warn]`（arena 窗口静态表审计提示），无 `FAIL`/拒绝项。

---

## 3. 契约—代码一致性抽查

> 行号以审查时 HEAD `e213985` 为准；判定分「符合 / 偏离（已记录）/ 偏离（待收敛）」三档。

### 3.1 几何唯一写者（契约 01 R1；A7.1 §3.1–3.3）

| 条款 | 代码位置 | 判定 | 说明 |
|---|---|---|---|
| R1.1 paint 期只读绝对几何 | `paint.c` 全文 | ✅ 符合 | `grep '->(x\|y\|w\|h) =' paint.c`：**0 处**几何直写 |
| R1.1 input 期只读绝对几何 | `input.c` 全文 | ✅ 符合 | **0 处**绝对几何直写（仅滚动容器/拖动目标的 `dirty_layout` 位，见 §3.3） |
| R1.1 layout 是几何写者 | `layout.c:108,145,176,203`（`layout_child` 系列） | ✅ 符合 | 绝对坐标/尺寸由 layout 阶段按声明属性与父框算定 |
| R1.1 合成期根框帧尺寸重置 | `compose.c:664-665` | ✅ 符合 | A7.1 §3.1 已列合法类别：根节点帧宽高重置，非业务块几何 |
| R3.1 layout 阶段不得 clamp 子块 | `layout.c:19-31` `clamp_child()`；4 处调用 `181,212,234,323` | ⚠️ 偏离（契约 01 R3.3 要求删除，但代码保留为"溢出硬约束双保险"） | 钳制发生在 **layout 阶段内部**，未下沉到 paint/input；与 v2 规格 `块化GUI-v2-规格.md` 中 clamp_child 的现行描述一致。属契约 01（Draft v1.0，基线 ce3e250）与 v2 规格/实现之间的文档漂移，见 §7 非阻塞项 N2 |
| canvas 嵌入块直写 layer/几何 | `browser.c:644`（`bl->layer = LAYER_WORK; bl->visible = 1;`）；`images.c:327-329`（`b->layer = LAYER_WORK; b->visible = 1; b->x = 152; b->y = 72;`） | ⚠️ 偏离（A7.1 §3.1 已登记的保留类残留） | 两块均由 `btable_alloc(BLK_CANVAS)` 直接建块、不经 `b_panel/b_rect` 规格提交，故 desc 镜像路径未覆盖，layer/visible/几何为直接初始化。与 `canvas.c:116` 同类；非 paint/input 期写入 |

### 3.2 z 合法来源三处（契约 02 C2.2；A7.1 §2.1）

| 来源 | 代码位置 | 判定 | 说明 |
|---|---|---|---|
| (a) 规格声明镜像 | `desc.c:35` `b->z = s->z;`；变体 `canvas.c:107` `b->layer = s->layer; b->z = s->z;` | ✅ 符合 | 规格字段 `s.z / row.z` 等在声明期赋值，提交时经镜像落到块 |
| (b) 置前单点 | `compose.c:589` `gui_raise_to_front()`，`b->z = layer_max_z(b->layer) + 1;` | ✅ 符合 | 只改目标块 z，不重排同层其他块；整树标脏 |
| (c) 新实例挂树后置前 | `compose.c:559` `ui_z_front()`，`b->z = layer_max_z(b->layer) + 1;` | ✅ 符合 | 取本层 max+1，仅赋新块 |
| 反查：`layer_max_z` 读点 | `compose.c:547` 定义；仅被 `559`、`589` 两处调用 | ✅ 符合 | 无第三处计算 z |
| 反查：`reorder_z` / 扁平全量重排 | 全 `src/gui/*.c` | ✅ 符合 | `grep reorder_z/preorder` = 0 残留 |

### 3.3 脏位收口（契约 03 D1.1–D1.3；A7.1 §2.3）

按位分类统计（`->dirty_paint = 1` / `->dirty_layout = 1`，剔除 `==` 比较）：

| 脏位 | 出现文件（次数） | 判定 |
|---|---|---|
| `dirty_paint` | `canvas.c` 3、`compose.c` 3、`desc.c` 2、`layout.c` 2、`paint.c` 1（清位） | ✅ 业务组件（browser/images/notepad/filemgr/term）**0 处** paint 位直写；paint 位收口成立 |
| `dirty_layout` | `desc.c` 4、`layout.c` 4、`decl.c` 2、`compose.c` 1、`tree.c` 1、`chrome.c` 1、`canvas.c` 1、`browser.c` 1、`images.c` 1、`input.c` 4、`cap2p_interact.c` 3（探针） | ⚠️ 部分符合：layout 位在交互路径残留直写 |

残留 layout 位直写明细（产品路径）：

| 位置 | 上下文 | 判定 |
|---|---|---|
| `input.c:283` | 滚轮：`sb_wheel` 后 `sc->dirty_layout = 1; gui_mark_dirty(sc->id);` | 偏离（已配标脏并集入口，但位本身直写） |
| `input.c:306` | 滚动条 thumb 按下：`sc->dirty_layout = 1; gui_mark_dirty(sc->id);` | 同上 |
| `input.c:385` | thumb 拖动：`sb->dirty_layout = 1; sb->moved = 1; gui_mark_dirty(sb->id);` | 同上 |
| `input.c:438` | 块拖动/resize 收尾：`b->dirty_layout = 1;` | 同上 |
| `images.c:328` | 新建视口 canvas 块初始化 `b->dirty_layout = 1;` | 偏离（与 §3.1 canvas 嵌入同类残留） |

- 收口入口 `gui_mark_dirty` / `gui_mark_dirty_union` 位于 `compose.c:577` / `566`，标脏并集语义在各残留点均有配对调用；未发现"直写脏位但漏标损伤矩形"的路径。
- 结论：paint 位收口完成；layout 位残留属 A7.1 S3"待收敛(P3)"在册清单，未构成本轮阻断。

### 3.4 focus 唯一入口（契约 04 C3.1 / F-1 / F-2）

| 条款 | 代码位置 | 判定 | 说明 |
|---|---|---|---|
| F-1 active 位唯一写方 | `registry.c:95-113` `inst_set_active()`；唯一调用方 `gui_focus_set()`（`registry.c:183`） | ✅ 符合 | 全树 `->active =` 业务写点仅 registry.c；`anim.c` 的 `active` 是动画槽位，与实例 focus 无关 |
| F-2 业务打开路径经 `gui_focus_set` | 调用点：`term.c:342,376,489,723`；`filemgr.c:281,311,444`；`images.c:245,262,352`；`notepad.c:219,236,311`；`browser.c:1072,1179,1271`；`chrome.c:1256`（任务栏按钮点击） | ✅ 符合 | 五组件开/关/点/移交全部走唯一入口；关闭移交经 `inst_focus_topmost()` |
| 钩子唯一写方 | `registry.c` `gui_focus_set` 内切/清钩子；`input.c:347,350` 块级 inputbox 内部（C3.4 豁免） | ✅ 符合 | 见 §3.4.1 残留槽分类 |

#### 3.4.1 残留钩子槽（已在册，pending-migration / 模态豁免）

| 位置 | 上下文 | 归类 |
|---|---|---|
| `canvas.c:267` | 演示态关闭：`gui_set_key_hook(0, 0);`（清槽） | 未迁演示组件，P4-c INDEX 登记"下一批" |
| `settings.c:143` | 设置面板关闭：`gui_set_key_hook(0, 0);`（清槽） | 同上，未迁 |
| `chrome.c:1685` | 菜单打开：`gui_set_key_hook(menu_key, 0);` | 模态浮层（非 registry 实例）保留槽 |
| `chrome.c:1693` | 菜单关闭：`gui_set_key_hook(0, 0);` | 同上 |
| `input.c:347,350` | inputbox 内部 `ib_key` 挂钩 | 04-C3.4 块级输入框豁免 |

- 静态门禁 `tests/gui_focus_hook_gate.py`：`MIGRATED={term,notepad,images,filemgr}` 直写必须为 0；其余仅计数上报。本轮被迁组件直写 = 0。
- 注：`browser.c` 已在 P4-c-3 并入 registry，但其未列入该静态门禁 MIGRATED 集合；实测 browser.c 内无 `gui_set_key_hook` 直写（grep = 0），口径与代码一致，建议后续把 BR 补进门禁集合（§7 建议 S2）。

### 3.5 kind 单表（契约 04 C2.5；P5 §4.1）

| 条款 | 代码位置 | 判定 | 说明 |
|---|---|---|---|
| kind 枚举唯一来源 | `src/gui/gui_int.h:214-218`（`INST_KIND_TERM=1 … INST_KIND_IM=5, INST_KIND_MAX`） | ✅ 符合 | 枚举仅此处定义；`TB_KIND_*` 平行表 `gui_int.h:229` |
| kind 元数据单表 | `registry.c:141-147` `k_inst_kinds[INST_KIND_MAX]`；声明 `gui_int.h:238` | ✅ 符合 | 5 行 designated initializer：term/files/browser/notepad/image；每行含 name/tb_kind/key/wheel 访问器 |
| 自检缺项即红 | `registry.c:150-160` `kinds_selfcheck()`；串口 `KINDS:ok n=5 miss=0` | ✅ 符合 | 配合 `tests/gui_kinds_probe.py` 断言 `n==5 && miss==0` |

### 3.6 inst_register 拒收未登记 kind（契约 04 C2.4）

`registry.c:38-45` `inst_register()` 三道闸：

```c
if (!root) return 0;
if (kind < INST_KIND_TERM || kind >= INST_KIND_MAX) return 0;
if (!k_inst_kinds[kind].name) return 0;   /* 未登记 kind：认识不了就拒收 */
...
if (slot < 0) return 0;                   /* 表满 */
```

- 判定：✅ 符合。范围越界、表项 name 为空（未登记）、根块为空、表满均拒收返回 0；调用方按失败口径降级（如 `term.c:481-487`）。

### 3.7 CE 记录结构单一来源（P5 §3 / 契约 04-C2.5 同类）

| 类型 | `include/ce_rec_gen.h` 行号 | 全 `include/*.h` 定义次数 | 判定 |
|---|---|---:|---|
| `gfx_rect_t` | 15-18 | 1 | ✅ |
| `gfx_blit_t` | 19-22 | 1 | ✅ |
| `ce_canvas_t` | 27-31 | 1 | ✅ |
| `cv_present_t` | 33-36 | 1 | ✅ |
| `ce_blk_rec_t` | 41-52 | 1 | ✅ |
| `ce_blk_event_t` | 53-59 | 1 | ✅ |
| `ce_blk_rec2_t` | 64-94 | 1 | ✅ |
| `ce_blk_event2_t` | 98-110 | 1 | ✅ |

- 本轮 `ce.log` 实测：8 项计数全部 = 1，`RESULT=PASS`。
- `ce.h` / `ce_abi.h` 仅 `#include` 该生成头，不再手抄结构体体；`ce_header_t`、`catos_api_t` 仍在两侧各自保留（P5 §3 已登记的遗留项，非本轮 8 个记录类型）。

---

## 4. 红线核查

### 4.1 版本号

- `kernel_v25/include/catos_version.h:13`：`#define CATOS_VERSION "2.82"`。
- 判定：✅ 符合，本轮未抬版本号。

### 4.2 CE ABI append-only

- 对照基线 `08fd5dc^`（HEAD~1）`ce.h` / `ce_abi.h` 手抄镜像与新 `ce_rec_gen.h` 逐字段比对：
  - `gfx_rect_t`：`int32 x,y,w,h; uint32 rgb;` —— 字段类型/顺序一致；
  - `gfx_blit_t`：`const uint8_t *src; int32 x,y,w,h;` —— 一致；
  - `ce_canvas_t`：`int32 res; int32 w,h,stride; void *buf;` —— 一致；
  - `cv_present_t`：`int32 res; int32 x,y,w,h;` —— 一致；
  - `ce_blk_rec_t`（40B base）/ `ce_blk_event_t`（20B base）：字段一致；
  - `ce_blk_rec2_t` / `ce_blk_event2_t`：base 段在前、扩展段在后，无字段删改/重排。
- 判定：✅ 符合（append-only）。内核消费点 `task.c:2418-2437`、`cvchan.c:102,177,251` 读取的 `res/w/h/stride/buf` 与头文件布局一致，未发现字段错位。
- 备注：`gfx_rect_t/gfx_blit_t` 在当前内核 `src/` 内已无消费点（`SYS_GFX_BLIT` 在 `task.c` 已 `sys_deny`），类型保留为 ABI 头兼容；未在本轮被改动语义。

### 4.3 GPL/AGPL 代码引入

- `kernel_v25/src/`、`kernel_v25/include/` 源码许可证扫描：除字体注释外 **0 处** GPL/AGPL 头文件引用。
- `third_party/stb/`：`stb_image` v2.34，**public domain**（Wuffs 子集 MIT/Apache，未在本内核链入）。
- 字体资产（历史遗留，非本轮引入）：
  - `src/font_hz.inc:7`、`src/render_font.c:8`：字体数据 **GPLv2+ with GNU Font Embedding Exception / SIL OFL 1.1** 双授权；
  - 对应许可证文本 `kernel_v25/tools/UNIFONT-LICENSE.txt`、`OFL-1.1.txt`；
  - `git log` 证实字体文件随 `799c2e5 v2.21 baseline snapshot` 入库，**不在本轮 P0–P5 改动范围**。
- 判定：✅ 本轮未引入新的 GPL/AGPL 代码；历史字体双授权（含字体嵌入例外）作为遗留事项留档，建议后续做一次许可证合规确认（§7 建议 S4）。

### 4.4 大数组未进 .bss

- 登记表演示：`registry.c:24-32` `g_recs` 为堆指针，`reg_ensure()` 一次性 `kvmalloc(sizeof(inst_rec_t) * 16, 16)`，不进 .bss。
- 组件大缓冲迁移账（代码实测）：
  - 终端实例池：`term.c:65` `static term_t *terms`；`term.c:70` `kvmalloc(sizeof(term_t) * TERM_MAX, 16)`（行环/历史环约 76KB 在堆，串口 `TERM:heap bytes=77824`）；
  - 记事本缓冲：`notepad.c:27` `static char *np_buf`；`notepad.c:256` `kvmalloc(FS_DATA_MAX, 16)`，close 期 `kvmfree`（`233,307`）；
  - 图片缓冲：`images.c:44` `static uint8_t *im_buf`，走解码帧缓冲分配；
  - filemgr/browser 仅保留描述符指针数组（`filemgr.c:50` `pool[FM_MAX]`、`browser.c:115` `pool[BR_MAX]`），实例结构与缓冲在堆。
- 链接检查：`link.log` `_bss_end = 0x0214f558`；`check_link_layout.py --strict` RC=0。`.bss` 内现存大块（`bitmap` 128KB、`fat_cache`、`g_nodes`、`fdtab` 等）均为 v2.21 基线遗留的内核全局表，属 link warn 审计范围，非本轮 GUI 实例数组新增。
- 判定：✅ 本轮未新增组件级 .bss 大数组。

### 4.5 8KB 内核栈

- 栈容量：`task.c:143` 与 `task.c:3446` 处 `KSTACK_SZ = 8192`（8 KiB）。
- GUI 栈上定长数组抽样：最大为 `term.c:223` `char cap[2048]`（同帧另有 `pwd[FS_PATH_MAX]=160B`，`term.c:227`）；其余为 `hdr[256]`、`pool[160]`、`app_path[160]`、`line[64]` 等 ≤512B 帧内缓冲；registry 遍历回填 `inst_rec_t recs[16]` ≤512B（`registry.c:228`、`chrome.c:1235`）。
- 本轮 e3/vprobe/stack 六组探针无栈溢出/崩溃记录；门禁 `steps ok=… fail=0`。
- 判定：✅ 未超 8KB。观测项：`term.c` 该帧含 2KB 缓冲且下钻 `shell_ssh_exec_line`，建议补一次栈深采样（§7 建议 S3）。

---

## 5. 边界诚实性核查

### 5.1 门禁阈值是否被"为绿放宽"

| 门禁 | 阈值/断言现状 | 历史核查 | 判定 |
|---|---|---|---|
| drag | 结构判据：`b_same=1`、`measured ≤ subtree+1`、`damage_area ≤ 120000`；基线常量 `total=5 subtree=2 rects=1 area=768` 仍硬断言（`tests/gui_drag_probe.py:61-64,85-88`） | 历史唯一放宽：旧 `frame_us ≤ 4000µs` 墙钟指标移除（共享 2-vCPU 宿主调度抖动不可复现），P5 §1-2 已书面记录；墙钟仅作报告指标，不参与 PASS 判定 | ✅ 放宽有记录、基线常量未降 |
| dedup | `np==1 && im==1 && unknown==0 && click_im==1 && result==1`（`gui_taskbar_dedup.py:76-87`） | 该门禁由 `6725865` 新建，之后无阈值修改提交 | ✅ 未放宽 |
| kinds | `miss==0 && n==INST_KIND_MAX-1(=5)`，串口不得出现 `KINDS:missing`（`gui_kinds_probe.py:26,60-70`） | `08fd5dc` 新建，无后续放宽 | ✅ 未放宽 |
| pixel / stack 六组 | 墨色/面积/位置基线按实测几何标定（如 WINDOW_INK 状态行 ≥8、菜单行内墨色 ≥20、区域内部变化 ≥40%） | `3255257` 有一次"外角断言按实测几何重标到右上角外侧"，属定位校准而非降低判据 | ✅ 未发现静默放宽 |
| 门禁计数 | EXPECT 日志数由 `GATES` 长度自动推出（14 项）；`build.log` 单独判存在，不计入 14（`d8e9668`） | 本轮 SUMMARY `logs verified=14/14` | ✅ 计数口径与脚本一致 |

### 5.2 红证记录真实性核查

#### P5 kind 单表红证（`artifacts/gui-p5/red-proof.txt` + `serial-kinds.log`）

- 做法：临时注掉 `registry.c` 的 `[INST_KIND_IM]` 表项 → 重建 → 跑 kinds 探针；还原后复跑。
- 红态记录（存在）：
  ```
  FAIL: KINDS:missing k=5
  FAIL miss=1 want 0
  FAIL n=4 want 5 (表项数与 kind 空间不符)
  KINDS:missing k=5
  RESULT=FAIL
  ```
- 绿态还原记录（存在）：`KINDS ok n=5 miss=0` / `RESULT=PASS`；本轮 `kinds.log` 复跑 PASS。
- 判定：✅ 红证真实，非事后补写。

#### P4 红证①：browser 注掉注册 → 任务栏无按钮（`artifacts/gui-p4c3/serial-tbbr-red1.log`）

- 红态打点：`TB:br t=1 f=1 b=0 unknown=0 result=0`（b=0，无浏览器按钮；result=0）。
- 绿态对照 `serial-tbbr.log`：`TB:br t=1 f=1 b=1 unknown=0 result=1`。
- 判定：✅ 红证真实。

#### P4 红证②：browser 关闭注掉注销 → registry 残留（`artifacts/gui-p4c3/serial-brclose-red2.log`）

- 红态打点：`MW:brclose tb_after=aa handoff=0`；`REG:live n=2 active=2 | id=1 kind=1 … | id=2 kind=3 …`（关闭后仍残留 2 条，未移交）。
- 绿态对照 `serial-brclose.log`：`MW:brclose tb_after=aaxy handoff=1`；`REG:live n=1 active=1 | id=1 kind=1 active=1`。
- 判定：✅ 红证真实。

#### 其他在册红证（P4-b / P4-c）

- `gui-p4b/red1-bypass-hook.log`：绕 `gui_focus_set` 直写钩子 → `TERM direct hook writes = 1 / result=0`；还原后 0/1。
- `gui-p4b/red2-unregister.log`：term 注销残留 → `R2 n=2 want 1 / R3 n=2 active=1 want 0/0`，`RLIVE result=0`；还原后 `R3 n=0 active=0`。
- `gui-p4c/red1-bypass-hook.log`、`red2-unregister.log`：NP/IM 同型红证，均复现红、恢复绿。
- 判定：✅ 红证链条完整。

---

## 6. 用户可见行为：本轮已修缺陷清单

| # | 缺陷（用户感知） | 根因 | 代码修点 | 提交 / 证据 |
|---|---|---|---|---|
| 1 | **#228 所有窗口整块平底**：打开任意窗口，标题条、标题字、正文、状态行全部不上屏，窗口矩形内非底色像素 = 0；同帧任务栏文字正常 | P2b 把 `sort_paint()` 键从树先序换成扁平 `layer↑z↑id`，丢了"祖先先于后代"；窗口根 z≥1、子块 z=0，父块不透明面板色覆盖整棵子树 | `compose.c:191-197` `block_is_ancestor()`；`compose.c:199-208` `paint_before()`（祖先先于后代 → layer ↑ → z ↑ → id ↑）；`compose.c:210` `sort_paint()` 插入排序 | `826f070`；`stack-window.log` WINDOW_INK GREEN；问题清单 #228 |
| 2 | **任务栏记事本重复双按钮** | 任务栏汇总除 registry 外保留 NP 私有池兜底扫描，同一实例被投影两次 | `chrome.c:1232-1246` `tb_collect()` 主源唯一 = `inst_iterate()` 投影，私有兜底扫描删除；`chrome.c:1284` 起按钮恒带 `inst_id` | `6725865`；`dedup.log` `np=1` |
| 3 | **图片查看器死按钮（kind=?），点击不聚焦** | kind 映射表缺 IM 行，按钮落 "?" 兜底；实例未登记 registry，点击无聚焦目标 | `registry.c:146` `[INST_KIND_IM]` 表行（name=`image`, TB_KIND_IM, `gui_im_key_fn`）；`images.c:343` `inst_register(INST_KIND_IM, …)`；`chrome.c:1216-1220` `tb_kind_from_reg()` 表驱动 | `6725865`；`dedup.log` `im=1 unknown=0 click_im=1` |
| 4 | **浏览器窗口在任务栏永不高亮** | browser 未并入 registry，私有 `br_active` 引用与任务栏高亮口径脱节；idx 槽位身份失效 | `browser.c:1270` 注册 `INST_KIND_BR`；`browser.c:1179` 关闭移交 `inst_focus_topmost()`；`chrome.c:1222-1226` `tb_is_active()` 只读 `inst_active()->inst_id`，私有高亮分支删除 | `57a55b8`；`serial-tbbr.log` `b=1 result=1`；`serial-brclose.log` `handoff=1` |
| 5 | **#229/#229b 光标冻结旧画面 / 移动留白色轨迹** | save-under 采样时机早于合成，旧底色覆盖本帧新内容；修复时误删旧位置回拷，LFB 旧箭头无人擦 | `be_vbe24.c` `v24_mouse_cursor_hide()`（hide 在合成前 `mc_restore` + 影子态回拷旧位置干净底色）/ `v24_mouse_cursor_show()`（影子重采 + 仅回拷箭头矩形）；`compose.c:407` 帧首 hide、`compose.c:478` dmg blit 后 show | `82018fd`（#229）、`81e8933`（#229b 防御行）；问题清单 #229/#229b |

补充观测：#227 为 #228 的症状条目（终端整块无字），根因随 #228 一并修复，未单列二次修点。

---

## 7. 阻塞项 / 非阻塞项 / 建议

### 7.1 阻塞项（Blocker）

**无。** 交付链条一致、14/14 门禁本轮复跑全绿、核心契约条款落地、红线未见违规，可交付。

### 7.2 非阻塞项（Non-blocking）

| 编号 | 事项 | 位置 | 说明 |
|---|---|---|---|
| N1 | canvas 嵌入块绕过规格镜像直写 layer/visible/几何 | `browser.c:643-644`；`images.c:327-329` | `btable_alloc(BLK_CANVAS)` 直建块，未经 desc 镜像；与 A7.1 §3.1 在册残留同类。建议后续走规格提交或补专属 setter |
| N2 | 契约 01 R3.3 与 v2 规格/实现漂移：`clamp_child()` 未删除 | `layout.c:19-31`，调用 `181,212,234,323` | 契约 01 要求删除 layout 阶段钳制；现行实现保留为溢出硬约束双保险，且 v2 规格仍记载该函数。需回写契约 01 或在后续批次移除，消除文档冲突 |
| N3 | `dirty_layout` 位在交互路径残留 5 处直写 | `input.c:283,306,385,438`；`images.c:328` | 均已配对 `gui_mark_dirty` 并集标脏；建议下沉为 layout 脏位 setter，完成 03-D1.1 全量收口 |
| N4 | 残留钩子槽：canvas/settings 清槽 + 菜单模态钩 | `canvas.c:267`；`settings.c:143`；`chrome.c:1685,1693` | P4-c INDEX 登记的 pending-migration 与模态豁免；非实例路径，不违反 F-1，但与 F-2 理想口径有距离 |
| N5 | 任务栏源码注释与现状不符（陈旧注释） | `chrome.c:1235` 注释"P4-c 遗留兜底：BR 尚未登记 registry"，函数体 `1239` 已注明主源唯一、BR 已登记 | 注释漂移，建议随下批注释清理；不影响行为 |
| N6 | 历史字体双授权（GPLv2+ 嵌入例外 / OFL 1.1） | `src/font_hz.inc:7`；`src/render_font.c:8`；`tools/UNIFONT-LICENSE.txt` | v2.21 基线遗留，非本轮引入；建议做一次许可证合规归档确认 |

### 7.3 建议（Suggestion）

| 编号 | 建议 | 理由 |
|---|---|---|
| S1 | 补一次 GUI 最深栈帧采样（尤其 `term.c` 2KB `cap[2048]` 帧下钻 `shell_ssh_exec_line` 的链路深度） | 8KB 栈目前无溢出观测，但缺少栈深量化记录；现有门禁无栈深测量项 |
| S2 | 把 `browser.c` 补进 `gui_focus_hook_gate.py` 的 `MIGRATED` 集合 | BR 已并入 registry 且实测钩子直写 = 0；纳入静态门禁可防后续回潮 |
| S3 | 为 `input.c` 滚动/拖动路径的 layout 脏位收口单列一条 P 批次任务 | 与 N3 配套；当前交互路径是 dirty_layout 直写的主要残留区 |
| S4 | 在 `docs/gui-contracts/` 补一页"残留路径登记台账"，把 N1/N3/N4 的位置、归类、计划批次固化 | A7.1 之后新增组件（BR/IM）已产生同类残留，集中台账便于下批收口与审计对照 |
| S5 | 链接门禁对 warn 级 arena 静态表补一份"已审计 syscall 路径表"清单 | `link.log` 460 行 warn 均为历史全局表；当前仅靠人工判读，留档清单可降低后续误判成本 |

---

## 8. 审查限制与未决事项

- 本轮门禁以 `--no-build` 复跑既有产物；未在审查环境内重新 `build.sh iso`。因 `kernel_v25/` 与绿构建基线 `08fd5dc` 零源码差异（§1.4），既有产物代表当前源码；如需"源码→PE→ISO"全链重出验证，可另行执行 `export PATH=/home/user/bin:$PATH; cd kernel_v25 && sh build.sh iso`（约 58s，构建前需先清 `extapp/build/*.o *.exe *.bin *.nobss.exe` 与 `extapp/bin/*.ce` 暖树陷阱文件）。
- 未启动 QEMU 交互探针做人工目测；用户可见修复结论以本轮门禁串口打点 + 像素墨色断言 + 问题清单条目三方互证。
- `ce_header_t`、`catos_api_t` 两侧手抄结构未在本轮 P5 单一来源化（P5 §3 已登记遗留），不在本次 8 个记录类型核验范围内。
- 本报告未修改任何源码、未提交/推送 git；未触碰 `/home/user/work/catos-iso-build`。
