# P4-c（第一批）：notepad + images 钩子归零 / 私有 active 并 registry

> 基线 HEAD `1890bb8`（P4-b）；本批只收 **NP + IM** 两组件，不碰 FM/BR/canvas/settings/chrome 兜底。
> 硬约束：`CATOS_VERSION` 2.82 不动、CE ABI append-only、8KB 栈、04-C5 分配纪律（getter 不分配、
> 合成期不分配）、`git checkout -- artifacts/`、不做 git。证据目录 `artifacts/gui-p4c/`。

## 1. 结论

- notepad / images 业务钩子直写 **0 / 0**；open/close/click 全走 `gui_focus_set(inst_id)`。
- 两组件私有 `active` 删除，活跃身份只认 registry 句柄；`np_buf` 4096B 静态缓冲改堆分配。
- registry 消费者 **3 → 7**（term 3 + notepad 2 + images 2）。
- 关闭移交跨 kind 走新增 `inst_focus_topmost()`；表驱动钩子分派，未登记 kind 显式清钩子不继承。
- 六门禁全绿；两红证（绕开 focus 直写 / 注销残留）均复现红，恢复后全绿。

## 2. 钩子直写前后对照（业务路径，排除 setter 定义 `input.c:90/98`）

| 文件 | before key/wheel | after key/wheel | 说明 |
|---|---|---|---|
| `registry.c` | 2 / 2 | 2 / 2 | 唯一合法写方（清槽 + 切已登记实例钩子） |
| `term.c` | 0 / 0 | 0 / 0 | P4-b 已清 |
| **`notepad.c`** | **3 / 2** | **0 / 0** | 本批迁移 |
| **`images.c`** | **3 / 0** | **0 / 0** | 本批迁移 |
| `browser.c` | 4 / 0 | 4 / 0 | 下一批 |
| `filemgr.c` | 4 / 0 | 4 / 0 | 下一批 |
| `input.c` | 2 / 0 | 2 / 0 | 豁免槽 `ib_key`（04-C3.4） |
| `chrome.c` | 2 / 0 | 2 / 0 | 菜单钩，下一批 |
| `canvas.c` | 1 / 0 | 1 / 0 | 下一批 |
| `settings.c` | 1 / 0 | 1 / 0 | 下一批 |

静态门禁 `tests/gui_focus_hook_gate.py`：MIGRATED={term,notepad,images} 直写 0，
每文件 `gui_focus_set(` ≥1、open 路径 `gui_raise_to_front` = 0。

## 3. registry 调用 3 → 7（实测行，`grep inst_register/inst_unregister` 排除 registry.c）

```
images.c:259    if (iid) inst_unregister(iid);
images.c:343    im_inst_id = inst_register(INST_KIND_IM, im_root, im_name, (void *)im_root, 0);
notepad.c:232   if (iid) inst_unregister(iid);
notepad.c:302   np_inst_id = inst_register(INST_KIND_NP, np_root, np_title, (void *)np_root, 0);
term.c:366      if (iid) inst_unregister(iid);
term.c:480      t->inst_id = inst_register(INST_KIND_TERM, t->root, t->title_buf, t, 0);
term.c:717      if (terms[i].inst_id) inst_unregister(terms[i].inst_id);
```
合计 **7**（register 3：term/np/im；unregister 4：term×2、np、im）。

## 4. 私有静态变量删除清单（`git diff` 负行）

- `notepad.c`：`-static char np_buf[FS_DATA_MAX];`（4096B → `kvmalloc` 堆分配，close/失败路径 `kvmfree`）；
  `-static int np_active;`；`-static void gui_notepad_attach_keys(void)`（随钩子直写一并删）。
- `images.c`：`-static int im_active;`。
- 两组件内部守卫 `if (!np_active / !im_active)` 一律改为 `np_is_open() / im_is_open()`
  （= `inst_id != 0`）；对外访问器 `gui_notepad_active() / gui_images_active()` 签名不变，改返回在开判定。

## 5. registry / focus 改造（父代理四条修正落实）

1. **表驱动钩子分派 + 兜底**：`registry.c` 新增 `k_focus_hooks[]`（kind → key/wheel 访问器）；
   查不到的 kind **显式清钩子**，不继承上一窗口键位。枚举加哨兵 `INST_KIND_MAX`，
   注册边界改为 `kind >= INST_KIND_MAX` 拒收，不再硬编码 `INST_KIND_IM`。
2. **跨 kind 关闭移交**：新增 `uint32_t inst_focus_topmost(void)`（在跑记录 z 最大、平手取后登记者）；
   NP/IM close 路径 `gui_focus_set(inst_focus_topmost())`，不再只扫同类。
3. **开窗顺序统一**：`build → layout_run → register → focus_set`，删 open 尾部二次 `gui_raise_to_front`；
   置前/标脏由 focus 唯一入口完成。迁移组件 open 路径 `raise_to_front` 命中 **0**。
4. **门禁防绕过**：静态门禁补 `gui_focus_set(` ≥1 与 open 路径 raise=0 两条断言。
5. `inst_iterate` 本地缓冲与 `REG_CAP` 对齐：NP/IM 关闭移交已不再用本地 `tmp[8]`，直接走 topmost。

### 行为探针（关 NP 后焦点回到 TERM）
`gui mw npclose`：开终端键入 `aa` → 开记事本 → 关记事本 → 注入 `xy`。
```
MW:npclose t_before=aaxy t_after=aaxy handoff=1
```
`handoff=1`：关记事本后 `xy` 落回在跑终端（钩子未被清槽吃掉）。
> 注：`t_before/t_after` 均为终端行缓冲的惰性指针，dump 时才取值，故两者同显 `aaxy`；
> 判定信号是 `handoff=1`（注入键到达终端），非两串字面值差异。

### images 登记/注销探针 `gui imtest`
```
REG:live n=1 active=1 | id=1 kind=5 active=1 title=desktop.bmp
REG:live n=0 active=0
```
I1 登记 kind=5；I2 关闭后遍历清空。

### term 回归探针 `gui rtest`（表驱动改造未回归 term）
```
R1 n=2 active=2  ents=[(1,1,0,'Terminal 1'),(2,1,1,'Terminal 2')]
R2 n=1 active=1  ents=[(1,1,1,'Terminal 1')]
R3 n=0 active=0  ents=[]
RLIVE result=1
```

## 6. `.bss_end` / 链接账

| 项 | P4-b 基线 | 本批 after | Δ |
|---|---|---|---|
| `_bss_end` | `0x0214f498` | `0x0214e4b8` | −4064 B |
| link warn | 456 | 456 | 0（无新增/减少） |
| link RC | 0 | 0 | — |

- −4064B 即 `np_buf[FS_DATA_MAX=4096]` 静态缓冲出 `.bss` 改堆分配（对齐/放置差 32B）。
- images 帧缓冲本就走 `frame_alloc`，无 `.bss` 大数组收益；本批 `.bss` 收益≈4KB，
  真池（FM `pool[3]` / BR `pool[2]`）留待 P4-c-2。
- warn 456 逐条无变化：未新增 `.bss` 静态对象；编译期 `int→void*` 告警已用 `(void *)` 强转消除。

## 7. 六门禁片段

| 门禁 | 结果 | 关键值 |
|---|---|---|
| e3 | PASS | `steps=2 ok=2 fail=0` |
| vprobe | PASS | `steps=10 ok=10 fail=0` |
| pixel | PASS | `6/6 checks passed`，期望值零改动 |
| drag | PASS | `damage_rects=1 damage_area=768 b_same=1 result=1`；deny `result=1` |
| stack | 六组 GREEN | `STACK_BUTTON/REGION_CLOSE/RAISE_FLIP/ZORDER_TERM/WINDOW_INK/MENU_SEL_ROW=GREEN` |
| WINDOW_INK | GREEN | `win=10015 title=6537 body=1579 status=391` |
| link | RC=0 | `_bss_end=0x0214e4b8`，warn 456 |

面积基线：首帧 480000 / 拖拽 768 / 关窗 480000 / 安静帧 0-0（drag `area=768` 已录，其余沿用 P4-b 基线）。

## 8. 两红证（串口/静态计数断言，禁用崩溃判据）

- **红① 绕开 focus 入口直写钩子**：临时在 `notepad.c` 插一行 `gui_set_key_hook(np_key,0)`。
  静态门禁：`MIGRATED direct hook writes = 1`，`FOCUS_HOOK_GATE result=0`，**RC=1**（红）。
  还原后 `result=1` RC=0。日志 `red1-bypass-hook.log`。
- **红② 注销后 iterate 残留**：临时注掉 `images.c` 的 `inst_unregister`，重编跑 `gui imtest`：
  ```
  REG:live n=1 active=1 | id=1 kind=5 ... desktop.bmp
  REG:live n=1 active=1 | id=1 kind=5 ... desktop.bmp   ← 关闭后残留（绿态应为 n=0）
  ```
  残留计数 n=1（红）。还原注销 + 重建后 I2 `n=0 active=0`。日志 `serial-imtest-red2.log` / `red2-unregister.log`。

## 9. 未做 / 遗留（下一批 P4-c-2）

- 未迁：filemgr（4 钩子 / `pool[3]` / `fm_active`）、browser（4 / `pool[2]` / `br_active`）、
  chrome 菜单钩 2 处 + 三条 `<8` 兜底扫描与 `inst_id=0` 旧分派、canvas 1、settings 1。
- `input.c` 块级输入框 `ib_key` 2 处为 04-C3.4 豁免槽，不归零。
- MW:term `iso=0` 已按 04-C5.3 规则 3 定论归 04-C2 / A7.2（cwd 持久化隔离），非本批范畴。
