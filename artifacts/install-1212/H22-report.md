# H22 报告（2026-12-13 06:02–06:15）

承接 H21（commit `569da32`）。本轮两步：① corner 边线扫描按纯统计口径剔除标题字形/AA；
② ce 600s 门照 runbook 跑一次。**未重建 ISO、未改产品；未 push、未拷 delivery、未合 main；
不碰 `/home/user/work/catos-merge` 自举线。**

## 1. corner 边线残差：剔除字形/AA后复跑 —— **FAIL**

### 剔除规则（`tests/gui_pixel_assert.py`，纯统计口径）
- 新增 `_is_glyph(px, fill, tol, fg=DARK_FG)`：命中即判为"子控件文字"，在边线占比与
  段数/缺口统计里**整体剔除**（既不计墨也不计缺口，不进分母）：
  1. fg 白本身（`(232,232,236)`，容差内）；
  2. fill→fg 之间的字形 AA 过渡：逐通道落在 `fill..fg` 区间、且明显亮于 fill（>8），
     又不到 fg 实心。
- `_edge_profile` 增加 `neutral_of` 谓词；中性点从扫描序列里摘除后再算 ratio / runs / holes。
- **阈值一行未动**：`cut=8`、`穿模=4`、`min_ratio=0.98`、颜色容差 6 全部保持原值。
  面板/父窗边界的深色 AA（亮度低于 fill）不在剔除范围，仍按缺口如实上报。

### 实测占比（fresh guest `gui np-dlg`，1280×1024，tol=6）
| 边 | 占比 | 段数 | 最长缺口 | 判定 |
|---|---|---|---|---|
| top | 1.000 | 1 | 0 | PASS |
| lft | 1.000 | 1 | 0 | PASS（2 颗 fg 标题字形已剔除） |
| rgt | 1.000 | 1 | 0 | PASS |
| bot | **0.974** | 2 | 1 | **FAIL** |

### 剔除后剩余缺口（未达标，如实贴坐标）
- 规则外剩余缺口 1 个：`(267, 169) = (51, 51, 64)`，面板底边扫描线 `y=169`、
  x=267（b0 右缘 265 与 b1 左缘 282 之间的间隙列）。
- 同列 x=268 `(55,55,68)` 在容差 6 内贴近 fill，未计缺口；y=170 下行对应
  `(37,37,46)/(39,39,49)`，是面板底与下层 notepad 本体 `0x2A2A34` 的边界 AA 缝。
- 该点亮度低于 fill 58，不是 fill→fg 字形 AA，按规则保留为缺口 → **bot 0.974 < 0.98，
  判 FAIL**。未降 `min_ratio`、未放宽容差。下一轮若继续收口，方向是识别"面板/父窗边界
  AA 缝"单列处理，而不是把白字缺口算进边线连续率。

证据：`artifacts/render-1212/corner-regression/H22-corner.ppm/.png`、
`H22-corner-serial.log`。

## 2. ce 600s 门：**NOT RUN(夹具)**（攻击载荷未装上，非真红）

### 实跑经过（`python3 tests/ce_gate.py kernel_v25/catos.iso <OUT>/ce-j8`）
1. **单源静态检查** `ce_single_source_gate.py`：**PASS**（8 个结构类型各 1 处定义）。
2. **crash_attack `--only A11,A16`**（种子盘 `kernel_v25/catos_disk.img`，端口 4492）：
   - A11 `pipe-abuse`：驱动侧记 **C5**，但根因是
     `run: cannot load '/bin/ATKPIPE.CE' (err -2)` / 串口 `[CE] spawn fail=-2 /bin/ATKPIPE.CE`。
     攻击 CE **根本没被装载**，C5 是驱动把"装载失败、无 ATK-DONE"误判成"attacker wedged"，
     不是真实崩溃/DoS 结论。
   - A16 `ce-loader`：驱动侧记 **OK（10 crafted headers rejected）**，但串口 10/10 全是
     `[CE] spawn fail=-2 /bin/BAD*.CE`——文件压根没找到（-2），并非加载器按 malformed 头
     拒绝（期望 -5/-3）。这个 OK 不构成装载路径被验证的证据。
3. **N5 fsck 全卷回归**：**未运行**。crash_attack 返回 rc=1（A11 not-OK），ce_gate 在
   crash 阶段即 `return`，按设计跳过 N5（`fsck_volume_regress.py --port 4571`）。

### 卡点定位（哪一行起不来）
- 起 guest → 退向导到 shell（`IB:ui-cancel to=shell` → `S9 shell prompt ready`）→
  `cd /` → `ls /bin`（新鲜度留证）→ `run /bin/...`，**就在 spawn 这一步 `-2`**。
- 根因：ce 种子盘 `catos_disk.img` 的 ETC 目录项**没有 `/etc/install.ok`**。内核安装分支
  判定（`shell.c:8390` 起，读 `/etc/install.ok`，n>0 才 `installed-shell`）：读不到即
  `wizard-first`，本盘每次起客都**重放安装向导**，`ce_install_builtins()` 在装盘/种子阶段
  重建 `/bin`，把 `inject_any.py` 刚注入的攻击 CE（ATKPIPE.CE / BAD*.CE）抹掉 → 后续
  `run` 找不到文件，`spawn fail=-2`。
- 对照：H21 install-boot 的 `readback-disk.img` / `disk.img` 含 `ETC/INSTALL.OK`，走
  `installed-shell`，不会重放向导、不会重建 /bin。

### 下次怎么一次过（夹具侧，本轮未改）
1. ce `DISK_SRC` 换成**已安装盘**（含 `/etc/install.ok` 的镜像，如 install-boot 产出的
   readback-disk），或在 `prepare_disk()` 注入攻击 CE 后往副本补写一个 `/etc/install.ok`
   目录项，使 guest 直接进 `installed-shell`、不重放向导种子。
2. 起手序列保持 `cd /` → `ls /bin`（已在 `run_one` 落日志做新鲜度留证）→ 确认
   `/bin` 内能列出注入的 CE，再 `run /bin/<ce>`。
3. 若换已安装盘后仍 `-2`，再查内核 FS 目录项缓存是否需显式 rescan / 重挂卷（当前 shell
   未见该命令，待补）。
4. N5 fsck 与 A11/A16 同盘流程，crash 阶段 GREEN 后才会跑到；本轮 NOT RUN 不记 FAIL、
   不当绿。

### 证据
- 门日志 `artifacts/gate/H22-ce/ce-gate.log`；
- 攻击证据 `artifacts/gate/H22-ce/ce-j8/A11-pipe-abuse.txt`、`A16-ce-loader.txt`、
  `A11-serial.txt`、`A16-serial.txt`、`summary.json`。

## 3. 口径汇总
- 15 门：沿用 H21 的 **13/15**。corner 仍 FAIL（bot 边线 AA 缝 1px）；dlg 口径后 PASS；
  dark NOT RUN(夹具)；ce NOT RUN(夹具，本轮)。
- 产品改动：无（仅测试断言 `gui_pixel_assert.py` 统计口径 + 夹具 `crash_attack.py` 加
  `ls /bin` 新鲜度留证）。
- 本轮未起新 ISO；scratch/交付 ISO 仍为 `.24`（12,691,456 B，sha256
  `c04024653110c0f46a20919cdecb506345fe1dfb6f1bb78cc1e6a496d0cbd4dc`）。
