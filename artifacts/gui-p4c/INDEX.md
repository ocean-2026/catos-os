# P4-c 证据台账（S4 钩子归零 + 私有实例池全并 registry）

> 批次：P4-c　基线 HEAD `1890bb8`（P4-b 入库，树 0 脏）
> 本批时间盒 ≤25 min；硬约束：六门禁全绿、04-C5 分配纪律、`CATOS_VERSION` 2.82 不动、
> CE ABI append-only、8KB 栈、`git checkout -- artifacts/`、不做 git。
> 证据目录：`artifacts/gui-p4c/`。

## 0. 本批结论（先读）

**P4-c 主体（七组件钩子归零 + 私有池/active 删除 + chrome 旧分派拆除）本批未落地。**
七组件协调改造（focus_set 多 kind 钩子解析、实例描述符迁 registry、访问器改走 iterate、
chrome 三条兜底扫描与 `inst_id=0` 分支拆除）叠加六门禁复跑，超出本时间盒可安全收口的范围；
为遵守「别把半迁移留在树里」「六门禁全绿」两条硬约束，本批**未改任何钩子调用点与私有池**，
工作树只含一处行为中立、可独立收口的注释改动（O5），编译通过、`.bss`/warn 与基线一致。

已完成 / 已定论：
- **O5**：`block.h:289` owner 注释按实测语义改写（见 §4）。编译通过，`_bss_end`/warn 零变化。
- **MW:term `iso=0`**：按 04-C5.3 规则 3 定论为**实例状态/cwd 持久化隔离缺陷（04-C2 范畴）**，
  非 focus 钩子串槽；登记进 A7.2 遗留（见 §6）。非本批回归。
- 前序基线全表已抓全（§1–§3），作为下一批迁移前后对照基准，无需重抓。

未完成（留给下一批，见 §5 迁移规格）：F2/F3/F4/F5/F6/F7/F8 钩子直写、A2/A3/A4 私有 active、
O2/O3/O4 私有池/缓冲、chrome 三条 `<8` 兜底扫描与 `inst_id=0` 旧分派。

---

## 1. 钩子直写全表（before，业务路径，已排除 setter 定义 `input.c:90/98`）

`grep -n "gui_set_key_hook\|gui_set_wheel_hook"`，逐文件 key/wheel 计数：

| 文件 | key | wheel | 违例 ID | 归属 |
|---|---:|---:|---|---|
| `registry.c` | 2 | 2 | — | **唯一合法写方**（2 清空 + 2 切 TERM 钩子） |
| `term.c` | 0 | 0 | F1 | P4-b 已清 |
| `browser.c` | 4 | 0 | F3 | 待迁 |
| `filemgr.c` | 4 | 0 | F2 | 待迁 |
| `input.c` | 2 | 0 | — | **豁免槽**：`ib_key` 块级输入框（04-C3.4），P4 不改归属 |
| `notepad.c` | 3 | 2 | F4 | 待迁 |
| `images.c` | 3 | 0 | F5 | 待迁 |
| `chrome.c` | 2 | 0 | F6 | 菜单钩 `menu_key`（open/close） |
| `canvas.c` | 1 | 0 | F7 | close_all 清钩 |
| `settings.c` | 1 | 0 | F8 | close 清钩 |

- 除 `registry.c` 外**真实 S4 业务直写**：key 18（browser4+filemgr4+notepad3+images3+chrome2+canvas1+settings1），wheel 2（notepad）。
- 豁免：`input.c:347/350` 输入框挂/清 `ib_key`，不计违例。
- 收口判据（下一批验收）：除 `registry.c` 外 key/wheel 直写 **全 0**（豁免槽 `input.c` 2 处保留）。

### 待迁钩子点位（行号以审计 A7.1 §2.4 为准，工作树 Read 复核）
- F2 filemgr：`:277` fm_focus 挂钩；`:307/308` close 补位/清槽；`:424` open 挂钩。
- F3 browser：`:1059` br_focus；`:1167/1168` close 补位/清槽；`:1253` open 挂钩。
- F4 notepad：`:216` root_click 挂钩；`:222/223` close 清 key/wheel；`:236/237` attach_keys。
- F5 images：`:243` close 回钩；`:249` 清槽；`:336` open 挂钩。
- F6 chrome：`:1720` menu_open 挂 `menu_key`；`:1728` menu_close 清槽。
- F7 canvas：`:267` close_all 清钩。
- F8 settings：`:143` close 清钩。

## 2. 私有池 / active 静态变量清单（before）

| 文件 | 行 | 声明 | 违例 ID | 处置 |
|---|---|---|---|---|
| `browser.c:115` | `static br_inst_t *pool[BR_MAX=2]` | O3 | 删池，实例描述符走 registry，按 focus_ud 反查 |
| `browser.c:116` | `static int br_active = -1` | A3 | 删，身份认 `inst_active()` |
| `filemgr.c:47` | `static fm_inst_t *pool[FM_MAX=3]` | O2 | 删池，同上 |
| `filemgr.c:48` | `static int fm_active = -1` | A2 | 删 |
| `notepad.c:26` | `static char np_buf[FS_DATA_MAX]`（4096B 静态单例缓冲） | O4 | 缓冲改堆分配（04-C5：大缓冲不进 `.bss` 大数组） |
| `notepad.c:33` | `static int np_active` | A4 | 删 |
| `images.c:38` | `static int im_active` | — | 删 |
| `canvas.c:30` | `static struct cv_alloc cv_pool[2]` | — | 实例记录走 registry（cv_pool 为演示实例记录） |
| `canvas.c:32` | `static int cv_active` | — | 删 |
| `settings.c:30` | `static int st_active` | — | 删 |

> 注：term `terms[]` 池与 `active` 已在 P4-4/P4-b 迁堆 + 删私有 active（O1/A1 已收口）。

### chrome.c 遗留兜底扫描（`inst_id=0` 旧分派，下一批连同分支全删）
- `:1263` FM 兜底：`gui_fm_in_use(i)` → `inst_id=0`。
- `:1268` BR 兜底：`gui_br_root(i)` → `inst_id=0`。
- `:1273` NP 兜底：`gui_notepad_active()` → `inst_id=0`。
- 配套 `tb_is_active()`（`:1224`）内 FM/BR/NP 旧口径分支一并拆除，只读 `inst_active()`。

## 3. registry 消费者计数（before）

- `inst_register(`：**1** 处消费者 —— `term.c:480`。
- `inst_unregister(`：**2** 处消费者 —— `term.c:366`、`term.c:717`。
- `inst_iterate / inst_active / inst_set_active / gui_focus_set` 消费者：`chrome.c`、`term.c`。

收口判据（下一批）：`inst_register/unregister` 消费者数 ≥ 组件数（term + fm + br + np + im，canvas/settings 按实登记）。

### `.bss` / 链接账（before = after，本批仅注释改动）
- `_bss_end`：`0x0214f498`（P4-b 值，本批复测一致，零漂移）。
- link warn：**456**（基线 456，本批零变化）。
- 构建：`cd kernel_v25 && export PATH=/home/user/bin:$PATH && sh build.sh iso` → OK，`catos.iso` 12378112 bytes。

## 4. O5 owner 注释新旧对照（本批已改）

实测语义（`decl.c:352/398/464` 写入；`decl.c:788/789/801/809/810` 隔离判定）：
- `owner == 0`：内核内置块；
- `owner > 0`：所属任务 tid，声明期落库；任务隔离时与当前 tid 比对；
- `owner >= MAX_TASKS`：视为非法。

| | 内容 |
|---|---|
| 旧（`block.h:289`） | `/* 预留：0=内核，>0=pid；v1 恒 0 */` |
| 新（`block.h:289`） | `/* 0=内核内置块；>0=所属任务 tid（decl 期落库，任务隔离判定用）；owner>=MAX_TASKS 视为非法 */` |

> 旧注释「v1 恒 0」与现状不符：owner 早已承载 tid，并非恒 0。本次为注释改写，无代码行为变化。

## 5. 下一批迁移规格（P4-c 主体，未落地）

### 5.1 registry 侧扩展（先做，独立编译过一遍）
- `inst_rec_t` **冻结不可加字段**（CE ABI append-only）。钩子函数句柄不进描述符。
- 现状 `gui_focus_set` 只解析 `INST_KIND_TERM`（按 `gui_term_key_fn/wheel_fn()` 取句柄）。
- 扩展方案（append-only，不改冻结结构）：registry.c 内按 kind 取组件导出的钩子句柄访问器，
  范式同 term：组件暴露 `int (*gui_<x>_key_fn(void))(int,void*)` / wheel 同款，registry.c `extern` 取回；
  `gui_focus_set` 按 `rec.kind` 分派到对应句柄 + `rec.focus_ud`。
- 未登记/演示面板（canvas/settings/images/menu）若不进 registry，其 close 清钩路径统一收敛到
  `gui_focus_set(0)`（清 key+wheel、全表 active 清 0）；open 挂钩须先登记再 `gui_focus_set`。

### 5.2 逐组件顺序（每迁完一个即编译，不留半迁移）
1. notepad（单实例，最小）：open 登记 NP + 绑钩 + focus_set；close 注销 + 移交；
   `np_active` 改查 registry NP 记录；`np_buf` 4096B 静态缓冲改堆分配。
2. images（单实例）：open 登记 IM + focus_set；close 注销；`im_active` 删除。
3. filemgr（3 实例堆池）：实例结构体保留堆分配，`pool[]` 删除，按 registry focus_ud/iterate 反查；
   `fm_active` 删除；访问器 `gui_fm_*` 改走迭代。
4. browser（2 实例堆池）：同 filemgr 范式。
5. canvas / settings：close 清钩收敛 `gui_focus_set(0)`；演示实例记录按实登记或仅删 `active`。
6. chrome 菜单 F6：menu open/close 钩走 focus 单点；拆除 §2 三条兜底扫描与 `inst_id=0` 分派。
7. input.c `ib_key` 槽**保留不动**（04-C3.4 豁免）。

### 5.3 三条红证方案（串口计数断言，不用崩溃判据；#230 空指针掩蔽）
- 红① 绕开 focus_set 直写钩子：静态门禁对 `gui_set_key_hook/wheel_hook` 非 registry 直调计数 >0 → 红。
- 红② 两组件同时 active：`inst_iterate` 回填中 `active==1` 计数 >1 → 串口红。
- 红③ 注销后 iterate 残留：`inst_unregister` 后 `inst_iterate` 仍含该 inst_id → 串口红。
- 恢复后三态全绿（参照 P4-b `gui_registry_live_probe.py` R1/R2/R3）。

## 6. MW:term `iso=0` 定论（04-C5.3 规则 3）

实测串口（`artifacts/gui-p4b/serial-mw-term.log`，本批复测同值）：
```
MW:term cwd0=/ cwd1=/ buf0=hel buf1=xy hist0=2 hist1=1 iso=0
```

逐项对照探针预期（`chrome.c:3630`）：
| 项 | 预期 | 实测 | 判定 |
|---|---|---|---|
| 行缓冲 | buf0=hel / buf1=xy | hel / xy | **隔离成立** |
| 历史环 | hist0 / hist1 各自独立 | 2 / 1 | **隔离成立** |
| cwd | cwd0=/work / cwd1=/ | `/` / `/` | **未隔离**（A 的 cwd 回退成 `/`） |

**归类**：按键归属正确（B 键入落 B，buf0 未被污染）→ **排除规则 2**（focus 钩子串槽）；
行环/历史环独立，仅 cwd 持久化未隔离 → 按**规则 3 归实例状态/cwd 持久化隔离缺陷（04-C2 范畴）**。

**定论动作**：登记进 A7.2 遗留清单（既有遗留，p3b 留档已是 `/ / iso=0`，早于 P4-b，**非本批回归**）。
待下一批 root-cause：t0 实例结构体与 buf/hist 分离（已证），但 `t0->cwd` 在第二实例 `run` 后回退为 `/`，
需查 cwd 是否被共享全局 shell 状态二次覆盖，或取址器别名。本批不修。

> 注：仓库当前仅有 `A7.1-unique-writer-audit.md`，A7.2 遗留登记文档尚未建；落地时需新建或在 A7.1
> 交叉项表追加条目，归类 04-C2。

## 7. 门禁基线（沿用 P4-b，本批未复跑）

本批唯一 diff 为头文件注释，`_bss_end`/warn 零漂移已证 codegen 不变；六门禁沿用 P4-b 绿基线
（`artifacts/gui-p4b/`），下一批源码改造后必须全量复跑：
- pixel 6/6 期望值零改动；`WINDOW_INK 10015/6537/1579/391`；
- drag `damage_area=768`；面积四项（480000 / 768 / 480000 / 0）；link RC=0；
- e3 steps=2 ok=2；vprobe steps=10 ok=10；stack 六组 GREEN。

门禁脚本：`tests/{e3_regress,vprobe_regress,gui_pixel_regress,gui_drag_probe,gui_stack_gate,gui_focus_hook_gate,gui_registry_live_probe,gui_registry_probe}.py <iso>`。
跑前先清 qemu：`ps -eo pid,cmd | grep qemu-system | grep -v grep | awk '{print $1}' | xargs -r kill -9`。
