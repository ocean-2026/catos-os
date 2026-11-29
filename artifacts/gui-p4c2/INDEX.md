# P4-C2 / #229b: 光标移动旧位置回拷擦残影 — 归因收口 + 证据索引

构建：`kernel_v25/catos.iso` / `build/kernel.pe`（mtime 03:52:47，干净重建，内核源码 net 改动 = 0）。
本批唯一源码改动面：`tests/gui_cursor_move.py`（探针终点矩形排除 bug 修复）；`be_vbe24.c`、`compose.c`
诊断临时改动已全部回退，`git diff` 为空。未改版本号 / CE ABI / pixel 期望值；未做 git。

## ① 归因定论（#229b，二选一已坐实）

**结论：移动帧在空桌面纯底色区不存在覆盖性重绘；旧位置白箭头的擦净者是 `mc_restore()` 的
LFB 直写分支（不是合成后覆盖，也不是 hover/脏标回调）。**

### 真凶定位（文件 + 行号）

- 擦净者：`mc_restore()`，`kernel_v25/src/be_vbe24.c:295-318`；其中 **LFB 直写分支 310-313**，
  由 `v24_mouse_cursor_hide()`（399 行调用）在每帧 hide 时刻执行。
- 帧序（`compose.c`）：401 `dmg_reset()` → 407 hide() → 413-427 脏块收集 → 428 `dmg_coalesce()`
  → 431 `vbe24_shadow_sink(1)` → 合成 → 471 `vbe24_shadow_sink(0)` → 473 dmg 矩形 blit → 478 show。
  **hide 时刻 `g_sink_shadow=0`**（标志 84 行），`dst_is_shadow()`（86 行）为假，故 `mc_restore()`
  不走影子分支（305-308 写 `g_shadow`），而走 **LFB 分支（310-313）**，把上一帧存底的干净底色
  直接写进 LFB 旧 12×12 矩形——旧箭头像素由此被擦净。
- 父代理 prescribed 的 hide 内 `vbe24_shadow_blit_rect(ox,oy,MC_W,MC_H)`（be_vbe24.c:401）被
  `if(dst_is_shadow())` 门控；hide 时刻该条件为假，**该行在产品路径上不执行**。真正的旧矩形
  LFB 擦除是 `mc_restore()` 的 LFB 分支。该行作为防御性保留（未删，合成前擦旧底色、零风险），
  但其判别力依赖未来 damage 精确化。

### DMG 实测（排除覆盖性重绘，不登记 #230）

临时打开 `s_probe_dmg_dump=1`（诊断，已回退 0）重出 ISO 跑移动探针，空桌面纯底色区移动帧实测：

- **移动帧 `rects=0 area=0`**——无覆盖旧位置的脏矩形，不存在整屏/覆盖性重绘。
- 非零矩形仅两条任务栏 / hover 相关，不在走廊带内：
  - `x=382 y=562 w=26 h=38 area=988`
  - `x=718 y=566 w=82 h=34 area=2788`

故**不登记 #230 全屏重绘缺陷**：空桌面移动帧 dmg=0/0，符合 P3「安静帧 0/0」精神。
（注：dmgdump 实时串口片段随诊断 ISO 覆盖未留存，矩形数字为本批现场读取记录；干净构建串口只
保留首帧 `rects=1 area=480000`。）

### 决定性自证（跳过 `mc_restore()` 整体，非仅注释 blit 行）

- 对照构建：hide 里 `mc_restore()` 整体跳过 → `attribution-red-restore-skip.log`：

  ```
  CURSOR_MOVE corridor_white=168 end_white=28
  CURSOR_MOVE result=0
  ```

  `168 = 6 个中间旧箭头 × 28 白像素`，`end_white=28`（终点箭头未被误擦），**探针变红**。
- 恢复 `mc_restore()` 后干净构建 → `move-probe.log`：

  ```
  CURSOR_MOVE corridor_white=0 end_white=28
  CURSOR_MOVE result=1
  ```

### 两问正面回答

1. **`corridor_white=0` 被谁擦干净（行号）**：`mc_restore()` LFB 直写分支
   （be_vbe24.c:295-318，LFB 分支 310-313，hide 399 行调用）。
2. **这条擦除路径是否无条件成立**：在 `mc_valid=1`（上一帧箭头已显示）时**无条件**擦除箭头像素；
   存底是上一帧箭头下的底色。条件性风险是：若旧位置底下内容已变，恢复的底色可能滞后一帧——
   那是 #229 静态旧存底病，与白色轨迹是两回事。带窗口的走廊里旧箭头同样被擦（restore 写入
   无箭头的存底），**白色轨迹不会残留**；条件性风险是滞后底色涂抹，不是白残影。

### 探针判别力修复

首版跳过 restore 的对照探针有 bug：轨迹存在时旧+新箭头白像素并入合并 bbox，排除终点矩形时把
整条走廊一起排除，导致 `corridor_white=0` 漏检。已修 `gui_cursor_move.py`：终点箭头矩形改为
「最右 12 列」（`fx0=bb1[2]-MC_W+1`），不再按合并 bbox 整体排除。修后跳过 restore 复现
168 白 / result=0；恢复 restore 后 0 白 / result=1，判别力闭环。

## ② 干净构建移动 + 静止探针

`move-probe.log`（干净构建 03:52:47）：

```
CURSOR_MOVE start_bbox=(549, 419, 557, 430) end_bbox=(693, 419, 701, 430)
CURSOR_MOVE corridor=(x=549,y=419,w=153,h=12) exempt=[(700, 575, 100, 25), (370, 288, 60, 28)]
CURSOR_MOVE corridor_white=0 end_white=28
CURSOR_MOVE result=1
```

`static-probe.log`（#229 静止帧探针，干净构建）：`same_pos=1 static_area=480000 result=1`。

## ③ 六门禁（干净构建 03:52:47）

| 门禁 | 结果 |
|---|---|
| link --strict | RC=0，warn=454（同 P4-C0b 口径） |
| pixel | 6/6 PASS，`RESULT=PASS`，期望值零改动 |
| drag | 2/2 PASS，`damage_rects=1 damage_area=768 b_same=1` |
| e3 | steps=2 ok=2 fail=0 |
| vprobe | steps=10 ok=10 fail=0 |
| stack all | 6 组全 GREEN |

```
== SUMMARY: STACK_BUTTON=GREEN REGION_CLOSE=GREEN RAISE_FLIP=GREEN
           ZORDER_TERM=GREEN WINDOW_INK=GREEN MENU_SEL_ROW=GREEN ==
```

WINDOW_INK 墨量基线逐项一致：`win=10015 title=6537 body=1579 status=391`。
违例计数：`dirty_paint=1` 非白名单写点 = 0。

面积基线：首帧 `rects=1 area=480000`；拖拽 `damage_rects=1 damage_area=768 b_same=1`；
关窗 `rects=1 area=480000 [(0,0,800,600)]`；安静帧 `rects=0 area=0`。

## ④ 第二段 P4-1 readiness（本批未动工实现）

按 `P4-任务定义.md` 批次切分，本批第二段范围属 P4-a / P4-b / P4-d / P4-e 多个独立批次，
**未在本批开工**，避免焦点/实例池半成品迁移。 readiness 要点：

- **registry 四接口（P4-a，04-C2.3 冻结签名）**：`inst_register / inst_unregister /
  inst_iterate / inst_active`；记录结构 `inst_rec_t`（04-C2.1）：`inst_id/kind/root/title/
  active/owner/focus_ud`。容量 16 槽（对齐 `MAX_TASKS=16`）。父代理口径：**16 槽描述符走堆**，
  不进 `.bss`；每条 ≤32B，16 条 ≤512B。
- **堆余量**：kvheap 窗口 32MiB（`KVHEAP_SIZE=0x02000000`，8192 帧）；现存影子缓冲约 1.44MiB
  常驻。kvheap 仅暴露 `kvheap_inuse_bytes()/kvheap_inuse_objs()`，**无 free-bytes 接口**；
  P4-a 探针须用 inuse 前后差值贴数字，不拍脑袋。
- **focus 单点（P4-b，S4）**：目标唯一入口 `int gui_focus_set(uint32_t inst_id)`；现状业务钩子
  直调 30 处（F1-F8）+ 私有 `active` 4 声明 / 15 赋值（A1-A4）。归零时 grep 口径按附则 D5
  锚定标识符 `([A-Za-z_][A-Za-z0-9_]*)(\.|->)focus *=`，禁用松式 grep。
- **`terms[4]` 迁堆（P4-4）**：`term.c:27 TERM_MAX=4`、`:61 terms[TERM_MAX]` 静态 `.bss`；
  每实例 `ring[200][80]`(16000B)+`hist[32][80]`(2560B)，四槽约 76KB 在 `.bss`，迁堆。
- **owner 注释（P4-5，O5）**：`block.h:289` `owner` 字段注释「v1 恒 0」滞后；写入点
  `decl.c:352/398/464`（声明期）。注释须按实测语义改写，不"顺手改成对的"。

## 文件清单

- `tests/gui_cursor_move.py` — 移动走廊探针（终点排除改为最右 12 列）
- `artifacts/gui-p4c2/attribution-red-restore-skip.log` — 跳过 mc_restore：168 白 / result=0
- `artifacts/gui-p4c2/attribution-green-dmgdump.log` — dmgdump 开启、restore 在位绿色跑
- `artifacts/gui-p4c2/move-probe.log` / `static-probe.log` — 干净构建移动/静止探针
- `artifacts/gui-p4c2/{link,pixel,drag,e3,vprobe,stack}.log` — 六门禁原始片段
- `artifacts/gui-p4c2/area-baselines.txt` — 面积三项 + 静止帧
