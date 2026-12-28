# 契约 04 · focus 与实例归属（Registry / Focus Singleton / Owner）

| 项 | 内容 |
|---|---|
| 状态 | Draft v1，可实现规格（非散文说明） |
| 范围 | `kernel_v25` GUI 子系统：通用实例 registry、focus 单点收口、任务栏订阅、owner 归属与关闭清理 |
| 上游规格 | `docs/developer/93-设计规格/gui/块化GUI-设计规格.md` §1（owner 预留字段）、§8（焦点单槽 + focus_stack、模态 inert）；`docs/developer/93-设计规格/gui/块化GUI-v2-规格.md` §5（页池堆分配、不新增 .bss 大数组） |
| 冻结对象 | 本契约只规定口径与门禁断言；本轮不改 `kernel_v25/` 源码、不构建、不提交 |
| 术语 | 实例（instance）：一个可被独立聚焦、独立持有键盘路由的应用子树（终端 / 文件管理器 / 浏览器 / 记事本）；registry（实例登记表）；focus（当前键盘路由实例）；owner（实例归属 pid，0=内核） |

> 编号约定：条款号 `04-Cx.y`；每条条款下挂「现存散点」，散点格式 `file:line`，
> 行号均经 grep / 通读核实。阶段归属见文末「缺陷归因表」：P2 = 布局与容器，
> P3 = 交互完整度（焦点链），P4 = 系统层（z-order / 多窗口 / CE 归属）。

---

## 1. 现状问题定调

- 当前四类组件各自维护一份静态/堆实例池与一份 `active` 槽位变量，focus 切换由各
  组件私有函数完成，直接写全局单键盘钩子；任务栏再反向逐类询问「谁在跑、谁是
  active」。registry 与 focus 单点两层均缺失。
- 本契约先定目标口径（registry 接口 + focus 唯一入口 + 订阅关系 + owner 清理），
  现状散点作为迁移清单列出；迁移按 P3（focus 链）→ P4（registry / owner）推进。

**现存散点**
- `kernel_v25/src/gui/term.c:61-62`：`static term_t terms[TERM_MAX]; static int active = -1;`。
- `kernel_v25/src/gui/filemgr.c:47-48`：`static fm_inst_t *pool[FM_MAX] = {0}; static int fm_active = -1;`。
- `kernel_v25/src/gui/browser.c:115-116`：`static br_inst_t *pool[BR_MAX] = {0}; static int br_active = -1;`。
- `kernel_v25/src/gui/notepad.c:33`：`static int np_active;`（单实例，无池）。

---

## 2. 通用实例 registry

### 04-C2.1 记录结构与字段归属

- registry 每条记录对应一个在跑实例，字段如下，字段归属唯一，不允许组件另存副本：

  ```c
  typedef enum {
      INST_KIND_TERM = 1, INST_KIND_FM = 2,
      INST_KIND_BR   = 3, INST_KIND_NP = 4
  } inst_kind;

  typedef struct {
      uint32_t    inst_id;      /* registry 内唯一，0 = 无效 */
      inst_kind   kind;
      block_id    root;         /* 实例根块 id（btable 可查） */
      const char *title;        /* 任务栏 / 探针展示标题 */
      uint8_t     active;        /* 1 = 当前 focus 实例；全表恒有至多一条 active=1 */
      uint8_t     owner;        /* 0 = 内核；>0 = CE pid（镜像根块 owner） */
      void       *focus_ud;     /* 组件私有上下文，交单键盘钩子路由 */
  } inst_rec_t;
  ```

- `root / title / owner` 是声明期落库字段；`active` 是 focus 期运行字段，只允许由
  04-C3.1 的 focus 入口改写；`focus_ud` 由组件在注册时提供，钩子派发时原样回传。

### 04-C2.2 容量策略与内存归属

- registry 描述符表为固定上限小表，容量 **16 个在跑实例**（`GUI_REG_CAP`，按实例 id 管理、不按 tid 索引，与任务槽位 `MAX_TASKS` 解耦）；描述符
  每条 ≤ 32B，描述符表走堆（`kvmalloc`），不进 `.bss` 大数组。
- 实例大缓冲（终端行环 / 历史环、浏览器 HTML 池与物理页、文件管理器条目表、
  记事本文件缓冲）**不进 registry 描述符、不进 `.bss` 大数组**，沿用各组件堆分配
  （`kvmalloc` / `kvmfree`），注册时只把句柄/指针记入 `focus_ud`。
- 栈硬限 8 KiB：focus 切换、registry 遍历回调路径上禁止分配大数组；遍历输出缓冲
  由调用方提供定长数组，遍历器逐条回填。

**现存散点（容量与内存现状）**
- `kernel_v25/src/gui/term.c:27`：`TERM_MAX = 4`；`:61` `terms[TERM_MAX]` 静态 `.bss` 池；`:48-50` 每实例 `ring[200][80]`（16000B）+ `hist[32][80]`（2560B），四槽合计约 76KB 进 `.bss`。
- `kernel_v25/src/gui/filemgr.c:31`：`FM_MAX = 3`；`:355` `kvmalloc(sizeof(fm_inst_t), 16)` 堆分配；`:37-41` 条目/名称/原始表在实例结构内随堆分配。
- `kernel_v25/src/gui/browser.c:44`：`BR_MAX = 2`；`:1124` `kvmalloc` 实例结构；`:1127-1130` 物理页 / 图像页 / HTML 池 / 历史串均 `kvmalloc`。
- `kernel_v25/src/gui/notepad.c:26`：`np_buf[FS_DATA_MAX]`（`FS_DATA_MAX=4096`，`include/fs.h:13`）静态 `.bss` 单实例缓冲。
- `kernel_v25/src/gui/btable.c:11-13`：块表 256 槽静态 `.bss`（既有先例，registry 描述符规模须远小于此）。
- `kernel_v25/src/task.c:143`：任务内核栈 `8192`B；`kernel_v25/src/task.c:3446` `THREAD_KSTACK_SZ 8192u`。
- `kernel_v25/include/task.h`：`MAX_TASKS = 32`。

### 04-C2.3 registry 接口（唯一入口集）

- 注册 / 注销 / 遍历 / 查活跃四个入口，签名冻结如下，组件不得绕过直接读写记录表：

  ```c
  uint32_t inst_register(inst_kind kind, block_id root, const char *title,
                         void *focus_ud, uint8_t owner);
  void     inst_unregister(uint32_t inst_id);
  int      inst_iterate(inst_rec_t *out, int cap);   /* 回填在跑实例数；0 = 空 */
  const inst_rec_t *inst_active(void);               /* 无活跃返回 0 */
  ```

- 注册成功返回非 0 `inst_id`；表满或 `root == 0` 返回 0，调用方按 04-C6.2 失败口径处理。
- 注销必须在组件拆块子树之前调用；注销后其 `active` 位由 focus 入口按 04-C3.3 接管。
- 遍历器只读回填，不允许在遍历回调里注册/注销（防迭代器失效）；变更只允许打脏位，
  下一帧由订阅层（04-C4）重建按钮。

**现存散点（当前等价的私有入口，待收口）**
- 终端：`kernel_v25/src/gui/term.c:417-452` `gui_term_open()` 选槽 + 置 active + 挂钩子；`:635-644` `gui_term_reset()` 清槽。
- 文件管理器：`kernel_v25/src/gui/filemgr.c:349-362` 选槽 + 堆分配 + 入池；`:321` `gui_filemgr_close()` 全量关。
- 浏览器：`kernel_v25/src/gui/browser.c:1231-1239` 选槽 + `br_inst_alloc` 入池；`:1169` `gui_browser_close()` 全量关。
- 记事本：`kernel_v25/src/gui/notepad.c:254-299` 打开（先 `gui_notepad_close()` 再建）；`:220-232` 关闭。

### 04-C2.4 门禁断言（registry）

- A1：注册 n 个实例后 `inst_iterate` 回填数 = n，每条 `root != 0`、`kind` 合法、`owner` 与根块 owner 一致。
- A2：注销某实例后，遍历结果不含该 `inst_id`；其根块子树已随 `b_remove` 拆除，块表无泄漏（对齐 v1 §9 第 5 条）。
- A3：registry 描述符表规模 ≤ 16 条；静态扫描确认不存在新增的组件级大 `.bss` 实例数组。

---

## 3. focus 单点

### 04-C3.1 唯一 focus 入口

- 全局当前 focus 实例只允许通过唯一入口切换：

  ```c
  int gui_focus_set(uint32_t inst_id);   /* 成功返回 1；id 无效/已注销返回 0 */
  ```

- 入口职责（顺序固定，不可拆分到组件侧）：
  1. 查 registry：旧活跃记录 `active = 0`，对应根块 `focused = 0`；
  2. 新记录 `active = 1`，根块 `focused = 1`；
  3. 切换全局单键盘钩子为该实例的钩子函数与 `focus_ud`；滚轮钩子同步切换；
  4. 标题条 / 按钮高亮脏位（新旧两条记录的根块标题子树 `dirty_paint = 1`）；
  5. `gui_raise_to_front(root)` 置前（层序口径见契约 02-C2.2）；
  6. 无活跃实例（`inst_id == 0`）时清空键盘/滚轮钩子，`active` 全表清 0。
- 除本入口外，任何组件不得直接写全局钩子变量或私有 `active` 变量完成焦点切换。
- 现状钩子单槽散点见 04-C3.2；各组件分散实现清单见 04-C3.4。

### 04-C3.2 键盘钩子现状：全局单钩子

- 键盘钩子是全局单槽：一个函数指针 + 一个归属指针；同一时刻只有一个实例接管
  按键。focus 入口是该单钩子的唯一合法写方；组件按键回调返回 1 表示消费。
- 滚轮钩子同为全局单槽，与键盘钩子成对切换；无滚动条容器的自绘组件（终端 /
  记事本）经它接管 notch。

**现存散点**
- `kernel_v25/src/gui/input.c:75-76`：`key_hook` 函数指针 + `key_ud` 归属指针单槽；`:80-81` `wheel_hook / wheel_ud` 单槽；`:90-93` `gui_set_key_hook(fn, ud)` 直接写两静态槽（现状非收口入口）；`:98-101` `gui_set_wheel_hook(fn, ud)`。
- `kernel_v25/src/gui/input.c:96`：`gui_key_hook_owner()` 只读返回 `key_ud`；`:535-536` 按键分发 `key_hook(k, key_ud)`，返回 1 消费；`:596` 探针注入 `gui_inject_key()` 复用同一钩子槽。

### 04-C3.3 禁止条款

- F-1：禁止组件各自维护 `active` 变量并反查「谁是 active」；活跃口径只读
  `inst_active()` / 记录 `active` 位。
- F-2：禁止组件在自己的点击/打开路径里直接调 `gui_set_key_hook` 完成聚焦；
  必须经 `gui_focus_set(inst_id)`。
- F-3：禁止用钩子归属指针反推实例身份（现状 `gui_key_hook_owner()` 与组件 ud
  比对判定高亮）；身份判定只认 registry `inst_id`。
- F-4：关闭当前焦点实例时，focus 移交由入口统一完成（移交到 registry 内下一个
  在跑实例；空表则清钩子），禁止组件各自扫描私有池补位。

### 04-C3.4 当前分散实现清单（迁移目标）

**终端 term.c**
- `kernel_v25/src/gui/term.c:304-319`：`t_focus(idx)`：私有 `active = idx` → `gui_set_key_hook(t_key, &terms[idx])` → 滚轮钩子 → `gui_raise_to_front` → 新旧标题条补脏。
- `kernel_v25/src/gui/term.c:321-327`：`t_root_click` 点击反推槽位 `(int)(t - terms)` 后调 `t_focus`；`:298-299` 标题条自绘按 `(t - terms) == active` 反推高亮。
- `kernel_v25/src/gui/term.c:329-353`：`t_close_inst`：关闭后若 `active == idx`，私有扫描 `terms[]` 找下一个在用槽并重写钩子（`:340-351`）；`:443-445` `gui_term_open` 后置 `active = idx` 并挂钩子。
- 对外反查访问器：`:553` `gui_term_active_idx()`；`:555-558` `gui_term_focus_ud(idx)`；`:624-627` `gui_term_root(i)`。

**文件管理器 filemgr.c**
- `kernel_v25/src/gui/filemgr.c:273-287`：`fm_focus(slot)`：私有 `fm_active = slot` → 钩子 → raise → 标题补脏。
- `kernel_v25/src/gui/filemgr.c:289-311`：`fm_close_inst`：关闭后 `:303-308` 私有扫描 `pool[]` 补位并重写钩子。
- `kernel_v25/src/gui/filemgr.c:423-424`：打开后置 `fm_active = slot` 并挂钩子。
- `kernel_v25/src/gui/filemgr.c:76-80`：`fm_active_inst()` 按 `fm_active` 反查；`:255-261` 标题高亮按指针相等判定。
- 对外访问器：`:430` `gui_filemgr_active()`；`:480` `gui_fm_active_slot()`；`:482-483` `gui_fm_focus_ud(slot)`；`:473` `gui_fm_in_use(slot)`。

**浏览器 browser.c**
- `kernel_v25/src/gui/browser.c:1050-1069`：`br_focus(slot)`：私有 `br_active = slot` → 钩子 → raise → 地址栏补脏。
- `kernel_v25/src/gui/browser.c:1156-1161`：关闭后私有扫描 `pool[]` 补位并重写钩子。
- `kernel_v25/src/gui/browser.c:1242-1243`：打开后置 `br_active = slot` 并挂钩子。
- `kernel_v25/src/gui/browser.c:151-154`：`br_active_inst()` 按 `br_active` 反查。
- 对外访问器：`:1261` `gui_browser_active()`；`:1275` `gui_br_active_idx()`；`:1277-1280` `gui_br_focus_ud(slot)`；`:1282-1285` `gui_br_root(slot)`。

**记事本 notepad.c（单实例）**
- `kernel_v25/src/gui/notepad.c:212-218`：`np_root_click`：raise + `gui_set_key_hook(np_key, 0)`。
- `kernel_v25/src/gui/notepad.c:234-239`：`gui_notepad_attach_keys()` 按 `np_active` 挂/卸钩子。
- `kernel_v25/src/gui/notepad.c:220-232`：关闭直接清钩子，无移交概念。
- `kernel_v25/src/gui/notepad.c:298-299`：打开置 `np_active = 1` 并挂键。
- 对外访问器：`:389` `gui_notepad_active()`；`:397` `gui_notepad_root()`；`:400-401` `gui_notepad_focus()`。

**输入层既有焦点槽（块级，保留但不复用为实例 focus）**
- `kernel_v25/src/gui/input.c:33-35`：`focused` 块指针 + `focus_stack[4]` + `focus_n`（块级焦点链，对应 v1 §8）。
- `kernel_v25/src/gui/input.c:245-256`：`focus_set(b)` 清旧块 `focused` 位、压焦点栈。
- `kernel_v25/src/gui/input.c:330-341`：按下命中后块级 `focus_set`；`:338` 输入框单独挂 `ib_key` 钩子。
- `kernel_v25/src/gui/input.c:549-556`：`gui_focus_raise(id)` = `focus_set` + `gui_raise_to_front`（块级提升入口，非实例 focus 入口）。
- `kernel_v25/src/gui/input.c:615-622`：`gui_modal_inert(overlay_id)` 模态下压低层 inert。

### 04-C3.5 门禁断言（focus 单点）

- B1：全表至多一条 `active = 1`；`gui_focus_set(a)` 后 `inst_active()->inst_id == a`，且 `key_ud` 等于 a 记录的 `focus_ud`。
- B2：连续在两个实例间切换，旧实例根块 `focused = 0`、新实例 `focused = 1`；旧实例缓冲行不被新实例按键写入（隔离探针同 04-C5.3）。
- B3：静态扫描：除 `gui_focus_set` 外，不存在组件源文件内对 `gui_set_key_hook` 的业务调用（探针注入路径 `gui_inject_key` 除外）。
- B4：关闭焦点实例后，钩子归属 registry 内下一个在跑实例；空表时 `key_hook == 0 && key_ud == 0`。

---

## 4. 任务栏订阅 registry

### 04-C4.1 订阅口径

- 任务栏按钮列表 = registry 在跑实例的投影：`tb_collect` 遍历 `inst_iterate()`，
  按 `(kind, inst_id)` 顺序生成按钮；**不允许在任务栏侧硬编码 kind 分支反查各
  组件私有池**。
- 新实例注册 → 下一帧订阅轮询自动出按钮；实例注销 → 按钮自动消失；标题变更 →
  按钮标签随 registry `title` 刷新。
- 活动高亮只读 registry `active` 位；按钮点击 = `gui_focus_set(inst_id)`，不再
  按 kind 分派到各组件私有 focus 函数。

### 04-C4.2 现状散点（待改造）

- `kernel_v25/src/gui/chrome.c:1215-1237`：`tb_collect()` 四段硬编码：终端扫 8 槽 `gui_term_root(i)`、文件管理器扫 8 槽 `gui_fm_in_use(i)`、浏览器扫 8 槽 `gui_br_root(i)`、记事本单例 `gui_notepad_active()`。
- `kernel_v25/src/gui/chrome.c:1191-1202`：`tb_is_active()` 按 kind 分别调 `gui_term_active_idx()/gui_fm_active_slot()/gui_br_active_idx()` 并与 `gui_key_hook_owner()` + 各 `*_focus_ud()` 比对。
- `kernel_v25/src/gui/chrome.c:1239-1250`：`tb_btn_click()` 按 `e->kind` 分派 `gui_term_focus / gui_fm_focus / gui_br_focus / gui_notepad_focus`。
- `kernel_v25/src/gui/chrome.c:1252-1291`：`tb_rebuild()` 摘空 slot 子块 → 收集 → 逐块 `b_button` 重建。
- `kernel_v25/src/gui/chrome.c:1294-1315`：`tb_poll()` 指纹比对（kind+idx+label），变了才重建；`:1309-1313` 逐按钮按 `tb_is_active` 同步 `focused` 位。
- `kernel_v25/src/gui/chrome.c:123-134`：`TB_KIND_*` 枚举、`tb_entry_t{kind,idx,btn,label[24]}`、`TB_MAX=12`、`tb_ent / tb_n / tb_slot / tb_sig`。

### 04-C4.3 门禁断言（订阅）

- C1：注册/注销实例后，任务栏按钮集合与 registry 遍历结果一一对应（数量、kind、标题一致）。
- C2：新增一类内置实例时，任务栏侧零分支改动即可出按钮；静态检查 `tb_collect` 内无 `TB_KIND_*` switch/if 链。
- C3：按钮高亮与 `inst_active()` 一致；点击按钮后 `inst_active()` 变为该按钮对应实例。

---

## 5. owner 归属与关闭清理

### 04-C5.1 owner 字段口径

- `block.owner`：`0 = 内核实例`，`>0 = CE pid`。registry 记录 `owner` 镜像根块
  owner；同子树内事件回投沿父链上溯到最近带 owner 的祖先。
- CE 提交声明时由声明通道写入 owner；内核内置组件（终端/文件管理器/浏览器/记事本）
  注册时 `owner = 0`。

**现存散点**
- `kernel_v25/include/gui/block.h:289`：`owner` 字段（预留：0=内核，>0=pid；v1 恒 0 注释已滞后于现状）。
- `kernel_v25/src/gui/decl.c:352`、`:398`、`:464`：CE 块 `b->owner = (uint8_t)p->tid;`。
- `kernel_v25/src/gui/input.c:283`：滚轮回投沿父链 `while (own && !own->owner) own = own->parent;`。
- `kernel_v25/src/gui/input.c:365`：命中块 `if (b->owner)` 走 `decl_post_click` 回投所属应用队列。
- `kernel_v25/src/gui/tree.c:101`：`tree_reset_keep_ce()` 按 `owner != 0` 保留 CE 子树跨会话存活。
- `kernel_v25/src/gui/inputbox.c:45`、`:73`：输入框记录 `ib_owner`，按 owner 重置。

### 04-C5.2 关闭时的 owner 清理

- 实例关闭路径（registry 注销）必须按 owner 分流：
  1. `owner == 0`（内核实例）：拆块子树、归还组件堆缓冲、registry 注销；
  2. `owner != 0`（CE 实例）：先向 owner 队列回投 dismiss/退出事件，再拆子树；
     该 pid 的其他实例不受影响；pid 退出时按 owner 批量清理其全部实例。
- focus 移交不看 owner：关闭后下一个在跑实例（无论内核/CE）接管钩子；owner 清理
  与 focus 移交是两步，顺序为：回投 dismiss → 注销 registry → focus 入口补位。

**现存散点**
- `kernel_v25/src/gui/decl.c:788-810`、`:879-955`：按 owner 归属查 pid 元数据 / 校验 tid 的既有回投路径。
- `kernel_v25/src/gui/tree.c:94-127`：CE 子树摘链暂存与重挂（跨会话保留口径）。
- 现状内核组件关闭未走 owner 分流：`term.c:329-353`、`filemgr.c:289-311`、`browser.c:1142-1161`、`notepad.c:220-232`。

### 04-C5.3 `MW:term iso=0` 待复验项定论口径

- 探针现状：开两个终端，A 留未提交行缓冲、切焦点到 B 键入，比对两实例 cwd /
  行缓冲 / 历史是否隔离，串口 `MW:term ... iso=`。
- 定论规则：
  1. `iso = 1`：实例缓冲隔离成立；记录为通过项。
  2. `iso = 0` 且串槽发生在**按键归属**（B 的键入落进 A，或钩子 ud 指向 A）：
     归到 focus 单点缺失（04-C3），不修实例缓冲；
  3. `iso = 0` 且两实例共享了同一行环 / 历史环 / cwd：归到实例池隔离缺陷（04-C2）。
- registry 化后，`iso` 判定增加结构比对：两记录 `root / focus_ud` 指针不等，
  且 `owner` 字段各自正确；缓冲内容比对口径不变。

**现存散点**
- `kernel_v25/src/gui/chrome.c:3380-3399`：`MW:term` 探针：`gui_term_open` ×2、`gui_term_type(0,"hel")`、`gui_term_focus(1)`、注入 `xy`；`:3391-3392` `iso` 判定（cwd0=/work、cwd1=/、buf0=hel、buf1=xy）；`:3393-3399` 打点。
- 同类隔离探针：`kernel_v25/src/gui/chrome.c:3400-3417`（fm iso）、`:3436-3454`（focusnp 记事本/终端交叉）。

### 04-C5.4 门禁断言（owner）

- D1：CE pid 提交的子树根块 `owner == pid`；registry 记录 owner 与之一致；内核内置实例 `owner == 0`。
- D2：关闭某 CE 实例后，其块子树全部归还块表，同 pid 其他实例仍在表内、可命中。
- D3：`MW:term iso` 复测结论归类落档：钩子串槽记 04-C3，缓冲共享记 04-C2；不允许把两类根因合并记为「终端 bug」。

---

## 6. 静态实例池 + focus 反查的归因与上限策略

### 04-C6.1 缺陷归因

- 「`terms[4]` 静态 `.bss` 池 + focus 归属反查」归到本契约两层缺失：
  - **04-C2 registry 缺失**：实例集合以固定静态数组存在，无统一注册/注销/遍历，
    容量写死在组件内；
  - **04-C3 focus 反查缺失**：活跃身份由组件私有 `active` 下标 + 钩子 ud 指针
    相等比对反推，没有实例级 focus 记录。
- 同类问题同样存在于 filemgr / browser（堆池 + 私有 active 下标）与 notepad
  （单例静态缓冲 + `np_active` 标志）。

**现存散点**
- `kernel_v25/src/gui/term.c:27` `TERM_MAX=4`；`:61` 静态池；`:62` `active` 下标；`:298` `(t - terms)` 指针反推槽位；`:553` `active_idx` 对外反查。
- `kernel_v25/src/gui/filemgr.c:31` `FM_MAX=3`；`:47` 堆池；`:48` `fm_active`；`:76-80` 活跃实例反查。
- `kernel_v25/src/gui/browser.c:44` `BR_MAX=2`；`:115` 堆池；`:116` `br_active`；`:151-154` 活跃反查。
- `kernel_v25/src/gui/notepad.c:33` `np_active`；`:26` 静态 4096B 缓冲。
- 任务栏侧二次反查：`kernel_v25/src/gui/chrome.c:1191-1202`。

### 04-C6.2 registry 化后的上限策略与失败提示

- 描述符上限 16 槽（04-C2.2）；各组件大缓冲仍受自身资源约束（终端行环 / 浏览器
  HTML 池 / 文件管理器条目表），注册满 = 描述符满或组件堆分配失败。
- 失败口径（不崩、不开新槽）：
  1. 描述符满 / 堆分配失败：`inst_register` 返回 0；
  2. 向当前 focus 实例回一行提示（终端走其行环，其余走状态行/串口），串口打点
     `INST:full kind=<kind>`；
  3. 焦点保持在现有实例，不自动切换；不产生半初始化子树挂在块表上。
- 现状各组件失败提示口径（迁移后统一到本条款）：

**现存散点**
- `kernel_v25/src/gui/term.c:419-429`：满槽扫描失败后向 active 实例行环推「terminal limit reached (4)」，串口 `TERM:full`。
- `kernel_v25/src/gui/filemgr.c:351-353`：满槽 `fm_focus(fm_active)` 聚焦现有实例，不崩。
- `kernel_v25/src/gui/browser.c:1233-1235`：满槽 `br_focus(br_active)` 聚焦现有实例，不崩。
- `kernel_v25/src/gui/chrome.c:3423-3426`：`MW:cap` 探针：连开 5 个终端，断言 count=4。

### 04-C6.3 门禁断言（上限与隔离）

- E1：注册到 16 槽后第 17 次注册返回 0，块表 live 数不增长，无半挂子树。
- E2：各组件大缓冲走堆分配；静态扫描 `.bss` 内不存在新的实例记录大数组（终端行环类大缓冲随 registry 化迁出静态池）。
- E3：满槽提示到达当前焦点实例；非焦点实例缓冲不被写入提示行。

---

## 6.9 分配纪律（04-C5，2026-11-30 定）

实例池迁堆后，**分配点必须唯一且明确**，两条硬规则：

- **04-C5.1 getter 不得分配**：所有只读访问器（`gui_term_cwd/lines/scroll_top/line/type/hist_n/run` 等）走纯取址器 `t_at(i)`，池未分配即返回空值（"未开过终端 ⇒ 读到空"是契约，不是缺陷）。禁止"惰性自愈分配"——那会让读路径改堆状态，且首次读成本不可预期。
- **04-C5.2 合成路径不得分配**：合成/绘制/脏区计算期间（`shadow_sink` 打开到帧末 blit 之间）禁止任何 `kvmalloc/kfree`；分配只允许发生在明确的创建点（`gui_term_open`）。理由：合成期改 kvheap 会在帧内引入不可复现的时序故障，排查成本极高。
- **04-C5.3 唯一分配点可复核**：`grep -c "terms_ensure()" term.c` 必须为 1（仅创建点）；`grep -n kvmalloc term.c` 只允许落在 `terms_ensure` 函数体内。后续 FM/BR/NP 迁堆按同一纪律执行。

## 7. 禁止条款汇总

- F-1：禁止组件私有 `active` 变量作为焦点真源（04-C3.3）。
- F-2：禁止绕过 `gui_focus_set` 直接写键盘/滚轮钩子（04-C3.1 / 04-C3.3）。
- F-3：禁止用钩子 ud 指针反查实例身份做高亮/判定（04-C3.3）。
- F-4：禁止任务栏侧硬编码 kind 分支扫组件私有池（04-C4.1）。
- F-5：禁止实例大缓冲进 `.bss` 静态大数组；禁止 focus 路径上分配栈上大数组（04-C2.2）。
- F-6：禁止 CE 实例关闭时不回投 owner 直接拆树（04-C5.2）。

---

## 8. 缺陷归因表

| # | 缺陷 | 条款号 | file:line | 修复归属阶段 |
|---|---|---|---|---|
| D-04-01 | 终端静态 `.bss` 实例池 `terms[4]`，容量写死、大缓冲（行环/历史环约 76KB）进 `.bss`，无统一注册/注销/遍历 | 04-C2.1 / 04-C2.2 / 04-C6.1 | `kernel_v25/src/gui/term.c:27`；`kernel_v25/src/gui/term.c:61`；`kernel_v25/src/gui/term.c:48-50` | P4 |
| D-04-02 | 终端私有 `active` 下标 + 指针反推槽位，聚焦/高亮/关闭补位各自扫描私有池，直接写单钩子 | 04-C3.1 / 04-C3.3 / 04-C3.4 | `kernel_v25/src/gui/term.c:62`；`kernel_v25/src/gui/term.c:304-319`；`kernel_v25/src/gui/term.c:329-353`；`kernel_v25/src/gui/term.c:298-299` | P3 |
| D-04-03 | 文件管理器堆池 + 私有 `fm_active`，聚焦/关闭补位直接挂钩子，活跃身份按下标反查 | 04-C3.1 / 04-C3.4 | `kernel_v25/src/gui/filemgr.c:47-48`；`kernel_v25/src/gui/filemgr.c:273-287`；`kernel_v25/src/gui/filemgr.c:289-311`；`kernel_v25/src/gui/filemgr.c:76-80` | P3 |
| D-04-04 | 浏览器堆池 + 私有 `br_active`，聚焦/关闭补位直接挂钩子，活跃身份按下标反查 | 04-C3.1 / 04-C3.4 | `kernel_v25/src/gui/browser.c:115-116`；`kernel_v25/src/gui/browser.c:1050-1069`；`kernel_v25/src/gui/browser.c:1156-1161`；`kernel_v25/src/gui/browser.c:151-154` | P3 |
| D-04-05 | 记事本单例静态缓冲 + `np_active` 标志，点击/打开/关闭各自挂卸钩子，无移交概念 | 04-C3.1 / 04-C3.4 / 04-C6.1 | `kernel_v25/src/gui/notepad.c:33`；`kernel_v25/src/gui/notepad.c:26`；`kernel_v25/src/gui/notepad.c:212-218`；`kernel_v25/src/gui/notepad.c:234-239`；`kernel_v25/src/gui/notepad.c:220-232` | P3 |
| D-04-06 | 任务栏 `tb_collect` 硬编码四类 kind 分支扫组件私有池，新增实例类型必须改任务栏源码 | 04-C4.1 / 04-C4.2 | `kernel_v25/src/gui/chrome.c:1215-1237`；`kernel_v25/src/gui/chrome.c:123-131` | P4 |
| D-04-07 | 任务栏活动高亮靠「active 下标 + 钩子 owner 指针比对」二次反查组件私有状态，与 registry 口径脱节 | 04-C3.3 F-3 / 04-C4.1 | `kernel_v25/src/gui/chrome.c:1191-1202`；`kernel_v25/src/gui/chrome.c:1309-1313` | P3 |
| D-04-08 | 按钮点击按 kind 分派各组件私有 focus 函数，未走统一 focus 入口 | 04-C3.1 / 04-C4.1 | `kernel_v25/src/gui/chrome.c:1239-1250` | P3 |
| D-04-09 | 关闭焦点实例后的钩子补位由各组件私有扫描完成，口径分散（终端/文件管理器/浏览器各一份循环） | 04-C3.3 F-4 / 04-C3.1 | `kernel_v25/src/gui/term.c:340-351`；`kernel_v25/src/gui/filemgr.c:303-308`；`kernel_v25/src/gui/browser.c:1156-1161` | P3 |
| D-04-10 | 内核实例未登记 owner 归属，CE 实例关闭/退出时无统一 dismiss 回投与按 pid 批量清理路径 | 04-C5.1 / 04-C5.2 | `kernel_v25/include/gui/block.h:289`；`kernel_v25/src/gui/decl.c:352`；`kernel_v25/src/gui/input.c:365`；`kernel_v25/src/gui/tree.c:101` | P4 |
| D-04-11 | `MW:term iso=0` 待复验项无归类口径，钩子串槽与缓冲共享两类根因可能被混记为终端隔离缺陷 | 04-C5.3 / 04-C5.4 D3 | `kernel_v25/src/gui/chrome.c:3380-3399` | P3 |
| D-04-12 | 满槽失败口径不统一：终端推行环提示，文件管理器/浏览器仅聚焦现有实例；无统一 `INST:full` 打点与注册返回值约定 | 04-C6.2 / 04-C6.3 E1 | `kernel_v25/src/gui/term.c:419-429`；`kernel_v25/src/gui/filemgr.c:351-353`；`kernel_v25/src/gui/browser.c:1233-1235` | P4 |
