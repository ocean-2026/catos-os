# H4 — 降级直画窗口裁剪 + 真实序列复现 + .22 对照

> 块目标：降级直画 clip 限制在窗口矩形；1280×1024 真实序列（先开记事本 → 开始菜单点设置）3 轮；
> `.22` 同宏对照定性；摘临时探针。只改降级路径，surface 正常路径未动。

## 1. 改动

**产品代码（只动降级 legacy 直画路径）**
- `paint.c`：新增裁剪栈 `g_clip_stack[8]` + `paint_clip_push_window(x,y,w,h)` / `paint_clip_pop_window()`；`paint_begin_frame` 复位栈深。
- `compose.c`：legacy 二遍逐节点绘制前，在 damage 口之上再交窗口根矩形（`br->x/y/w/h`），画完弹回，避免子块越出本窗溢到邻窗。
- `gui_int.h`：声明两个新接口。

**未改**：surface 离屏合成路径、z 序、排序、置 z；未改背景缓存策略。

## 2. 真实序列实测（HEAD，1280×1024，先开记事本 → 菜单点设置，3 轮 open/close/reopen）

`RENDER:` 末态（每步一致）：`alloc_ok=1 alloc_fail=0 surf_win=1 deg_win=0`，`surf_pool=3932160/8000000`，空闲物理 51772/58802 帧、堆在用 20.32MB；**无 PANIC/#PF/#GP/#UD/EIP/CR2/CR3**，无 `coveredskip` 告警。帧：`frames/h4-settings.png`（设置窗标题栏 + 左导航 + 右面板 + 任务栏，未见越界溢色）。

## 3. 三版对照（串口均无异常标记）

| 版本 | alloc_ok | alloc_fail（首→末） | surf_win | deg_win | 崩溃 |
|------|---------|----------------------|----------|---------|------|
| `.22` d7e30ec（预-J7，旧 1.8MB 池） | 0 | 34→67 | 0 | 1 | 无 |
| `.23`/HEAD 修前（旧 1.8MB 池） | 0 | 34→71 | 0 | 1 | 无 |
| HEAD 修后（8MB 池 + 单面 4MB + 窗口 clip） | 1 | 0 | 1 | 0 | 无 |

**定性**：surface 分配失败在预-J7 `.22` 上同样 100% 复现，**非 J7 引入**，是既存 1.8MB 表面预算装不下整屏离屏面（3.93MiB）的预算缺陷；J7 等待点未挂渲染路径，怀疑面 ③ 降权。

## 4. 探针清理

- H3 临时取证计数 `dbg_fail_slot/budget/nomem`、`last_req=w×h bytes` 已从 `render_surf.c` 摘除（BSS 回落）；`RENDER:` 保留 `mem_free_frames/heap_inuse/surf_pool` 只读诊断。
- 测量脚本 `h4_measure.py`（HEAD 真实序列）、`h4_measure22.py`（.22 基线）随证据入库，用途见文件头。

## 5. NOT DONE

- 用户口径崩溃串口原文（异常号/EIP/CR2/PANIC）仍未抓到；本序列三版均未崩，不能排除"多窗叠加 + 特定坐标"路径。
- 整屏根块被纳入 roots、窗口独立 surface 未落地（属后续裁剪/归属优化）；未跑 15 门全量。
- `.22` 基线在 `/tmp/catos-22` worktree 拣入探针构建，未合入本树；临时 worktree 待收束。

## 6. 证据

- 串口：`serial/serial-h4-real.log`（HEAD）、`serial/serial-22.txt`（.22）
- 帧：`frames/h4-settings.png`
- 对照：`artifacts/bug-1212/compare.md` §4.3
- 脚本：`h4_measure.py`、`h4_measure22.py`
