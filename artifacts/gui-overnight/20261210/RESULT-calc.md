# T-2026-12-10-22 计算器 / T-2026-12-10-15 filemgr 状态栏 `?` 泄漏 — 取证台账

- 工作树：`/home/user/work/catos-calc`（独立工作树，未碰 `catos-merge` / `catos-ui`）
- 分支：`feat/calc-filemgr-1210`（基线 main `96fdaec`）
- 提交：`ef42b08`（仅 commit，未 push；push 由父代理处理）
- ISO：`kernel_v25/catos.iso`，载荷一致性 `RESULT=MATCH`
  ISO 载荷 sha256=`ffae4b6285fda010e99c8de148aba51fb0978a30f208f09de066c00b1bc27ff8`
- 取证分辨率：1280×1024（PNG IHDR 实测 1280×1024）

## 一、T-2026-12-10-22 内置计算器（菜单第 8 项）

### 设计 / 落点

- 新文件 `kernel_v25/src/gui/calc.c`：复用现有 `menu_app` 菜单、现有块子树
  （`b_column/b_row/b_rect/b_button`）与现有 key hook 路径
  （`gui_set_key_hook`），未另建菜单 / 窗口 / 输入栈。
- 运算口径：内核 TU 为 soft-float（`-mno-80387`，无 libgcc 链接），全部用
  **int32_t 定点整数 SCALE=1000**（三位小数），规避软浮点运行时未定义符号；
  左结合链式求值，重复 `=` 复用上一次运算符与右操作数。
- 接线：
  - `kernel_v25/build.sh`：src 循环与 `KERNEL_OBJS` 各加 `calc.c` / `calc.o`。
  - `kernel_v25/include/gui/gui.h`：`gui_calc_open / gui_calc_close_all / gui_calc_active` 原型。
  - `kernel_v25/src/gui/chrome.c`：菜单表 7→8（`menu_app_en/zh[8]`），动作码
    `ACT_CALC=8`，`ACT_SHUTDOWN` 顺延 9；标签越界判定 `a<8`、菜单构建循环
    `a<8`、分派 `case ACT_CALC: gui_calc_open()`。菜单文案 EN `Calculator (&K)`、
    ZH `计算器(&K)`（加速键 K，避开 Canvas 已占的 C）。
  - 探针入口 `gui calc`：沿用既有 `files`/`tm` 探针分派口径（`APP_CALC`），
    不是新菜单或新输入通道，仅供自动化取证。
- 视觉：吃现有 tokens 与圆角规范；根 column pad 8 / gap 8 / radius16；子元素
  留 8px 内外边距；显示区自绘右对齐，超宽走 `gui_text_trim` 截断，不撑破组件。

### 断言结果（串口 `CALC:result` / `CALC:err`）

| 用例 | 期望 | 实测 | 帧（绝对路径） |
|---|---|---|---|
| 菜单第 8 项 | 计算器(K) 为第 8 个应用行 | 帧内第 8 行「计算器(K)」 | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-menu.png` |
| 空窗打开 | 显示 0，按钮网格可见 | 符合 | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-open.png` |
| 加法 7+5 | 12 | `CALC:result=12` | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-add.png` |
| 链式 2+3*4（左结合） | 20 | `CALC:result=20` | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-chain.png` |
| 连按等号 20*4 | 80 | `CALC:result=80` | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-eq-repeat.png` |
| 除零 5/0 | 明确提示，不崩 | `CALC:err=div0`，帧显 `Error: div 0` | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-div0.png` |
| 除零后恢复 9+1 | 10 | `CALC:result=10`（除零态未卡死） | 同上帧 + 串口 `serial-calc.log` |
| 超长数字 123456789012 | 不撑破显示区 | 12 位落在显示条内，组件未变形 | `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/calc-long.png` |

串口台账：`/home/user/work/catos-calc/artifacts/gui-overnight/20261210/serial-calc.log`

## 二、T-2026-12-10-15 filemgr 状态栏 `?` 泄漏（P1）

### 根因（静态定位，修在源头）

- 根因：**未初始化栈缓冲 + 追加式格式化**。`fm_dec_cat` 往目标缓冲追加十进制
  数字，但不先清空缓冲；调用方漏清时，缓冲里的未初始化栈字节被 `xlen` 读到、
  解码成非 ASCII 字节，8px 档回落成缺字占位 `?` 前缀（旧帧 `??18 items`、
  `?1 selected`）。**不是格式串缺字段、也不是缺字表问题**。
- 修法（`kernel_v25/src/gui/filemgr.c` `fm_dec_cat`）：进入函数即 `d[0]=0`，
  按「写新值」口径先清目标缓冲再写。**没有把 `?` 直接替换成空串糊过去**。
- 已审计全部 6 处 `fm_dec_cat` 调用点（`fm_update_status`、状态栏两处、
  `fm_fmt_size` 三处），调用点侧亦先清缓冲；源头兜底消除复发脚枪。

### 取证

- 帧：`/home/user/work/catos-calc/artifacts/gui-overnight/20261210/fm-status.png`
  状态栏：`20 items` · `1 selected` · `Free 63.2 MB` · `Name ^` · `Icon view`，
  无裸 `?`。
- 串口：`FM:open idx=0 cwd=/ view=icon n=20`；`FM:view icon items=20 sel=0`，
  FM 行无 `?`。
  `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/serial-fm.log`
- 对照旧缺陷帧（他线基线留存，只读引用）：
  `/home/user/work/catos-calc/artifacts/gui-overnight/20261210/fm-1024-icon-v2.png`
  （旧态 `??18 items` / `?1 selected`）。

## 三、门禁结果

### 已跑（离线 / 静态）

| 门禁 | 结果 |
|---|---|
| link layout（`check_link_layout.py --strict`） | OK：syscall-path 表在 arena 窗口之下 |
| cc_std（`check_cc_std.sh`） | PASS：9 个头文件 `-std=c89 -pedantic` 干净 |
| geom（`precheck_geom.sh`） | PASS |
| repro（`build_repro_check.sh`） | GREEN：四构建一致（hot×2 / cold×2 / cold==hot），symtab 0 失配 |
| ISO 载荷一致性（`verify_iso_payload.py`） | RESULT=MATCH |

### 未跑（待夜间门禁流水线 / 父代理调度）

- QEMU 绑定门禁：`ce / e3 / vprobe / pixel / drag / dedup / kinds / stack-*`。
  本轮单槽 ≤15 分钟跑不全整轮（含周期性 VM 重启），未在本 slot 执行；
  未跑不记绿。改动为 GUI 局部，离线门禁已过，QEMU 回归留待夜间流水线。

## 四、两栏结论

| 项 | ISO 预览态可见 | 硬盘安装态可用 |
|---|---|---|
| 计算器（菜单第 8 项） | **是**：菜单行 / 空窗 / 四则 / 链式 / 连按等号 / 除零 / 超长 帧已取证（1280×1024） | **待真机取证**：探针未在真机安装盘上验证；预览态与安装态共用同一代码路径，风险低但未取硬盘态证据 |
| filemgr 状态栏 `?` | **是**：fm-status 帧状态栏真实值、无裸 `?`（挂 scratch 副本，n=20） | **待真机取证**：scratch 副本非真机安装盘；硬盘真机安装态待取 |

## 五、遗留 / 卡点

- QEMU 绑定门禁（ce/e3/vprobe/pixel/drag/dedup/kinds/stack-*）未跑，待夜间流水线。
- 硬盘真机安装态两项均未取证，按口径标「待真机取证」，未用 ISO/scratch 帧冒充。
- 未 push（22:00–06:00 只 commit；push 由父代理执行）。
