# H12 块（02:10→03:10）收口记录

## ① 第 16 门 install-boot = GREEN（三条路径全绿）

payload sha256 `1b4ed5f6cdee6fd15c19f063e432e18b6f681c14af2e0c25d69022eff1c73f39`。

### 路径 A：取消向导 → 文本 shell（H11 取证，本轮复核仍成立）
串口原文（`artifacts/install-1212/H11-install-boot/cancel-serial.log`）：
```
IB:boot=iso-grub magic=0x2badb002
IB:installed=no
IB:boot-branch=wizard-first
IB:cfg accent=none
IB:desktop-up mode=vbe24
IB:ui-open
IB:ui-step=lang
IB:ui-confirm cancel
IB:ui-cancel to=shell
```
全程无 `IB:install-begin`，取消路径 GREEN。

### 路径 B：装盘（stepA）
`artifacts/install-1212/H12-install-boot/stepA-install.log`：
```
IB:install-begin target=0 sectors=131072
IB:install-seed ok
IB:install-stage1 ok
IB:install-stage2 ok
IB:install-kernel ok bytes=1867704
IB:install-ok
IB:ui-done code=0
```

### 路径 C：单盘启动 + 改 accent（stepB）
`artifacts/install-1212/H12-install-boot/stepB-disk.log`：
```
IB:boot=disk-stage1 magic=0x43415431
IB:installed=yes
IB:boot-branch=installed-shell
IB:cfg accent=none
IB:desktop-up mode=vbe24
CFG:set key=accent val=#f85149
SETTINGS:accent-probe idx=3 rgb=#F85149
```

### 路径 D：重启持久化（stepC，本轮首次补跑）
`artifacts/install-1212/H12-install-boot/stepC-reboot.log`：
```
IB:boot=disk-stage1 magic=0x43415431
IB:installed=yes
IB:boot-branch=installed-shell
IB:cfg accent=#f85149
```
重启后持久 accent 仍为 `#f85149`，"设置留不留得住"真判据成立。

### 本轮脚本口径修正（不是改断言凑绿）
旧标记 `IB:cfg-set accent=` 在源码里不存在（陈旧打点）。实际打点：
- `cfg.c:324` → `CFG:set key=accent val=#f85149`
- `settings.c:1140` → `SETTINGS:accent-probe idx=3 rgb=#F85149`

`t31` `read(serial)` 是子串 `in` 匹配，probe 行里 `accent-probe` 与 `rgb=` 之间插了 `idx=3 `，不连续，故等待串取连续子串 `rgb=#F85149`。

终判（`install-boot.log`）：
```
RESULT = GREEN
install-boot = GREEN
```

---

## ② stack-menu 断言口径随两栏菜单更新（GREEN 复跑）

证据：`artifacts/gate/H12-menu/stack-menu.log`、`menu-open-two-col.png`、`menu-down-two-col.png`。
串口实测：`sel=0 rows=10 first=(16,451,56,28) last=(127,328,252,24)`。

- **① 改前判据原文**（`tests/gui_stack_gate.py` 旧 line 897/904）：
  `order_ok = first[1] <= last[1]`；check 名 `"row order first above last"`——按单列纵向比较首行 y 必须 ≤ 末行 y。
- **② 改后判据原文**：仅当首/末行 x 区间相交（同一列）才断言 `first.y <= last.y`；x 区间不相交（分属左窄栏/右主列）时纵向序 N/A，改由「选中高亮/字形落在选中项锚点矩形内」(`row_ink >= 20`，实测 1406) 守卫。
- **③ 旧判据在新布局下必假的原因**：H7 起开始菜单是左右两栏，`menu_row_ids` 按布局顺序跨栏排列，首行落在左窄栏（x=16,w=56），末行落在右主列（x=127,w=252）；跨列比较 y 本就无意义，故旧单列 `first.y <= last.y` 在两栏下必然判假。

复跑结果：5 项全 PASS，`MENU_SEL_ROW result=GREEN`。

---

## ③ ce 会话侧取证（仍 RED，卡点已收窄）

证据目录：`artifacts/gate/H12-ce-probe/`（`ce_probe.py`、`steps.txt`、`ce-probe-serial.log`、`ce-j8/A11-*.txt`、`summary.json`）。

### guest 内实证（gate 同款 boot：order=d，cdrom ISO + ata 攻击盘）
- 根卷：`df` → `hd0 65388K ... /`；`bootdev` → `iso-grub loader magic=0x2badb002`（引导介质 ISO，根卷 hd0）。
- 裸名 `ATKPIPE.CE`（cwd→`$PATH` 查找）：**跑通**，串口 `[CE] spawn pid=1 /bin/ATKPIPE.CE` → `ATK-DONE`、`exit(0)`。
- 绝对路径 `run /ATKPIPE.CE`（root）：`run: cannot load '/ATKPIPE.CE' (err -2)`——注入文件在 `/BIN/`，根目录本就没有，预期失败。

### 夹具修正
`tests/crash_attack.py` `strip_autostart()`：旧版在 ETC 下找前缀 `AUTOSTAR` 的条目；内核自启目录实为 `/etc/autoexec`（8.3 名 `AUTOEXEC`，`shell.c:9158`）。已改为定位 ETC 下 `AUTOEXEC` 目录并删除其下所有文件条目（跳过子目录），`py_compile` 通过。

### 未闭环卡点（不强行修绿）
gate 流程发送的是 `run /bin/ATKPIPE.CE`（`cmd_run` 逐字解析，不走 cwd/PATH 回退）。本轮 A11 复跑串口仍为 `[CE] spawn fail=-2 /bin/ATKPIPE.CE`，判定 C5（无 ATK-DONE）。
- 可复现差异：**裸名 PATH 查找能解析到 `/bin/ATKPIPE.CE` 并 spawn 成功；`run` 逐字绝对路径在 gate 会话里 resolve 失败 -2**。
- 待查（缺的一步）：`run` 路径与 `run_from_path` 在 `/bin` 目录项解析上是否走了不同的目录项缓存（fs rcache）；以及 gate 会话 `S8 autostart done` 耗时 89.6s（探针 6.0s），说明退向导后的文本 shell 会话状态与手动会话仍有差别。
- 本轮未改 loader/exec/FAT 产品代码；结论维持 H10：产品侧无回归，问题在夹具/起机会话侧。

---

## ④ pixel：dark / dots-hc 定位

### dots-hc（根因假设，本轮未改码）
`titlebar.c:146-148` `tbar_hc_lights()` 用指针相等判 HC：
`gui_active_style() == gui_token_style(TOK_HIGH_CONTRAST)`。
`tokens.c:118-125`：`gui_set_token` 在 `accent_override` 置位时把当前令牌拷进副本 `tok_override`，`active_style` 指向该副本而非静态令牌。持久 accent（`#f85149`）加载后 override 恒置位，于是指针相等恒为假 → 走 `:206` 非 HC 实心分支，空心描边（`:200-204`）不生效。
修法方向：保留当前 token 枚举 id，HC 判定按 id 比较，不按指针比较（`titlebar.c:147`、`paint.c:625` 同口径）。**未改码、未复跑，标 NOT DONE。**

### dark（未定论）
此前帧停在向导未取消，body 左上 `(65,65)` 与任务栏 `(640,1009)`/`(20,1009)` 仍为背景；是否第①步 surface 吃掉根窗直画，本轮未取到新的桌面态帧，**NOT DONE**。

---

## ⑤ T-03 第②③步（玻璃接通）——本轮未动工
`glass.c` 现状：`g_a/g_b/g_c` 为单份全局缓冲，多窗时后窗覆盖前窗；`glass_capture` 在 compose 流中的采样时机待下移到"下层已 blit、本玻璃窗未上屏"。本轮未改码、未跑 `glwhite` 门 1，**NOT DONE**。

## ⑥ review.md 观感清单 —— NOT DONE
## ⑦ --finalize 15/15 —— NOT RUN
