# P4-b：term 成为 registry 首个真实登记人/消费者 + focus 单点收口

构建：`kernel_v25/catos.iso` / `build/kernel.pe`（绿构建 mtime 05:59:59）。
范围：term 开/关/聚焦接线 registry；`gui_focus_set` 唯一 focus 入口；任务栏
`tb_collect` 改 `inst_iterate` 投影。`CATOS_VERSION` 2.82 未动；CE ABI 只 append；
8KB 栈未触；合成期不分配（04-C5.2）；未做 git。

## 一、接线点逐条（file:line）

### term.c（首个登记人）
| 动作 | 位置 | 调用 |
|---|---|---|
| 句柄字段 | `term.c:60` | `term_t.inst_id`（0 = 未登记） |
| 活跃只读 registry | `term.c:85-88` | `t_active_inst()` = `inst_active()->focus_ud`，删除私有 `static int active` |
| 聚焦走唯一入口 | `term.c:337-343` | `t_focus()` → `gui_focus_set(t->inst_id)`，不再直接挂钩子/写私有 active |
| 注销 | `term.c:361-366` | `t_close_inst()` → `inst_unregister(iid)` |
| 关闭移交 | `term.c:371-376` | `inst_iterate` 取下一个 TERM 在跑实例 → `gui_focus_set(next)`；空表 `next=0` 清钩子 |
| 注册 | `term.c:480` | `inst_register(INST_KIND_TERM, root, title_buf, t, 0)`（owner=0 内核实例） |
| 注册失败降级 | `term.c:481-487` | 返回 0 → 拆半初始化子树、`TERM:full`、不开新槽 |
| 聚焦 | `term.c:489` | `gui_focus_set(t->inst_id)` |
| 钩子句柄导出 | `term.c:708-710` | `gui_term_key_fn/wheel_fn()` 回传 `t_key/t_wheel`，钩子指针不进组件私有态 |
| 复位 | `term.c:716-723` | 逐槽 `inst_unregister` → `gui_focus_set(0)` |

### registry.c（focus 单点）
- `registry.c:116` `int gui_focus_set(uint32_t inst_id)`：旧活跃清位 → 新记录 active=1
  → 按 kind 切单键/滚轮钩子（TERM 取 term 钩子句柄 + `focus_ud`）→ 置前 → 根块补脏；
  `inst_id==0` 全表清 0 并卸钩子（`registry.c:120-123`）。
- 钩子写点仅本入口：`registry.c:121/122`（清空）、`138/139`（切 TERM 钩子）。

### chrome.c（registry 产品消费者）
- `chrome.c:1251-1260` `tb_collect()` 主源 = `inst_iterate(recs, TB_MAX)`，按钮标签
  取 registry `title`，条目记 `inst_id`；不再扫 term 私有池。
- `chrome.c:1224-1231` `tb_is_active()`：registry 条目只读 `inst_active()->inst_id` 比对。
- `chrome.c:1284` 按钮点击：`inst_id` 非 0 → `gui_focus_set(inst_id)`。
- `chrome.c:1367-1378` 探针 `gui rlive`：`inst_iterate` + `inst_active` 串口投影。

## 二、三条判据实测数字

### 判据 1：registry 三接口外部引用 ≥ 3
```
term.c:366   inst_unregister(iid)          （关闭注销）
term.c:480   inst_register(INST_KIND_TERM, …)（打开登记）
term.c:717   inst_unregister(terms[i].inst_id)（复位注销）
```
`grep -rn "inst_register|inst_unregister|inst_set_active(" src/gui | grep -v registry.c | grep -v gui_int.h` = **3**（≥3 ✓）。
> `inst_set_active` 不在组件侧直调：唯一写方是 `gui_focus_set`（registry.c 内），符合 F-1。

### 判据 2：`inst_iterate` 产品路径调用 ≥ 1
| 位置 | 路径 |
|---|---|
| `chrome.c:1254` | `tb_collect` 任务栏投影（产品路径） |
| `term.c:372` | 关闭后 focus 移交选下一个在跑实例（产品路径） |
| `chrome.c:1370` | `rlive` 探针取证（产品读取口径同 tb_collect） |

### 判据 3：focus/hook 写点收口计数（附则 D5 锚定式）

钩子写点（`gui_set_key_hook|gui_set_wheel_hook`，剔除 `input.c` 两槽定义 90/98、头文件声明）：

| 文件 | 迁前(HEAD) | 迁后 | 说明 |
|---|---|---|---|
| term.c | 12 | **0** | 直写全部移除，收进 `gui_focus_set` |
| registry.c | 0 | 4 | focus 入口：2 清空 + 2 切 TERM 钩子 |
| filemgr.c | 4 | 4 | 未迁，遗留 P4-c |
| browser.c | 4 | 4 | 未迁，遗留 P4-c |
| notepad.c | 5 | 5 | 未迁，遗留 P4-c |
| canvas.c | 1 | 1 | 演示态卸钩，遗留 |
| images.c | 3 | 3 | 演示态，遗留 |
| settings.c | 1 | 1 | 演示态卸钩，遗留 |
| chrome.c | 2 | 2 | 菜单键钩，遗留 |
| input.c（业务 ib_key） | 2 | 2 | 块级输入框内部，豁免 |
| **业务合计** | **34** | **26** | term 12 → 0；focus 入口 +4；净 −8 |

D5 锚定式 focus 字段写点 `([A-Za-z_]\w*)(\.|->)focus *=`：迁前 **0**、迁后 **0**
（块级 `focused` 位由 input.c 焦点链与任务栏按钮高亮维护，与实例 focus 单槽是两层）。

静态门禁 `tests/gui_focus_hook_gate.py`：term.c 直写必须为 0；其余未迁组件只计数上报、
不在本批判失败。绿跑 `TERM direct hook writes = 0 / result=1`。

## 三、两条红证（串口计数断言；本机低 64MiB 身份映射掩蔽 NULL，不用崩不崩判据）

### 红证①：绕过 `gui_focus_set` 直写钩子 → 门禁变红
`artifacts/gui-p4b/red1-bypass-hook.log`：临时在 `gui_term_open` 注入一行
`gui_set_key_hook(0,0)`（绕开 focus 入口），跑静态门禁：
```
TERM direct hook writes = 1
FOCUS_HOOK_GATE result=0
```
恢复注入行后绿跑 `TERM direct hook writes = 0 / result=1`（`focus-hook-gate.log`）。

### 红证②：term 关闭后未注销 → 遍历计数与 active 不一致 → 变红
`artifacts/gui-p4b/red2-unregister.log`：临时注释 `t_close_inst` 里的
`inst_unregister(iid)`，重出 ISO 跑 `gui rtest`：
```
R1 n=2 active=2 | id=1 active=0 | id=2 active=1
R2 n=2 active=1 | id=1 active=1 | id=2 active=0   ← 期望 n=1，残留 stale id=2
R3 n=2 active=1 | id=1 active=1 | id=2 active=0   ← 期望 n=0 active=0
FAIL R2 n=2 want 1 / FAIL R3 n=2 active=1 want 0/0  RLIVE result=0
```
恢复注销后绿跑（`serial-rlive.log`）：
```
R1 n=2 active=2 | id=1 active=0 | id=2 active=1
R2 n=1 active=1 | id=1 active=1
R3 n=0 active=0                                   RLIVE result=1
```

## 四、`.bss` / 链接账

| 口径 | 上批(P4-4) | 本批(P4-b) | 差值 |
|---|---|---|---|
| `_bss_end` | `0x0214f458` | `0x0214f498` | +64 B |
| link warn（--strict） | 457（父代理 HEAD `f1d60dc`） | **456** | −1 |
| link RC | 0 | **0** | — |

- warn −1：term 私有 `active` 下标 int 标量移除；`tb_entry.inst_id` 是结构体成员，
  不产生新的独立静态 warn 条目。
- `_bss_end` +64：`tb_entry_t` 增 `inst_id`(uint32)，12 槽结构对齐膨胀；registry
  描述符表本体仍在堆（`g_recs` 指针 + `g_next_id` 标量在 `.bss`）。
- nm 符号：`_terms` 32B 堆指针；`_g_recs`/`_g_next_id` 标量；`_tb_ent` 任务栏按钮表。

## 五、任务栏槽数处置（硬编码扫描审计）

- term 私有池扫描 **已删**：`tb_collect` 不再 `gui_term_root(i)` 扫 8 槽，term 条目全量
  来自 `inst_iterate`。
- **遗留兜底（P4-c 返工，本批未迁组件）**：`chrome.c:1263` `gui_fm_in_use(i)`、
  `:1268` `gui_br_root(i)`、`:1273` `gui_notepad_active()` 三条仍扫私有池，
  `inst_id=0` 走旧 `tb_is_active`/私有 focus 分派；FM/BR/NP 登记 registry 后这三条
  一并删除（04-C4.1 F-4）。
- `TB_MAX=12` 为任务栏按钮渲染侧容量，与实例池上限无关。

## 六、六门禁（绿构建 05:59:59）

| 门禁 | 结果 | 证据行 |
|---|---|---|
| link --strict | RC=0，warn=456，`_bss_end=0x0214f498` | `link.log` |
| pixel | 6/6 PASS，期望值零改动 | `pixel.log` `== 6/6 checks passed == RESULT=PASS` |
| drag | `damage_rects=1 damage_area=768 b_same=1 result=1`，2/2 | `drag.log` |
| e3 | steps=2 ok=2 fail=0 | `e3.log` |
| vprobe | steps=10 ok=10 fail=0 | `vprobe.log` |
| stack all | 6 组 GREEN；WINDOW_INK `win=10015 title=6537 body=1579 status=391` | `stack.log` |

面积基线：首帧 480000；拖拽 768；关窗 480000；安静帧 0/0。

## 七、已知遗留（非本批回归）

- **MW:term `iso=0`**（`serial-mw-term.log`）：`buf0=hel buf1=xy` 行缓冲隔离正确
  （钩子路由经 `gui_focus_set` 落到 B），但 `cwd0=/ cwd1=/`（期望 cwd0=/work）。
  同项在 p3b 留档 `serial-scroll-mwterm.log` 已是 `/ / iso=0`，**早于本批**，非 P4-b
  引入；按 04-C5.3 归类为 cwd/缓冲待复验项，留后续批次。
- FM/BR/NP 未登记 registry：私有池/私有 active/私有 focus 钩子直写仍在，归 P4-c。
- `block.h:289` owner 注释、CE owner 分流、i18n #225 未动（P4-e）。

## 文件清单

- `kernel_v25/src/gui/registry.c` — `gui_focus_set` 单点实现
- `kernel_v25/src/gui/term.c` — 注册/注销/移交/钩子句柄导出，删私有 active
- `kernel_v25/src/gui/chrome.c` — tb_collect/active/click 走 registry + `rlive`/`rtest` 探针
- `kernel_v25/src/gui/gui_int.h` — `gui_focus_set` 声明
- `tests/gui_registry_live_probe.py` — rtest 三态遍历/active 断言驱动
- `tests/gui_focus_hook_gate.py` — focus 单点静态门禁
- `artifacts/gui-p4b/` — 两红证 + 六门禁串口/日志 + rlive/selftest 串口
