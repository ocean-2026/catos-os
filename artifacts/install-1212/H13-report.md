# H13 块（02:30→03:10）记录

构建：`kernel_v25/build.sh iso` OK；strict `check_link_layout.py --strict` RC=0；
`_bss_end=0x01a2dd88`（基线 0x01a2dca8，+224B，未越 arena 窗口）。

## ① T-03 玻璃第②③步：槽位分窗已改，影子仍读不到下层窗 —— NOT DONE

### 改动
- `glass.c`：`g_a/g_b/g_c` 单缓冲改为按窗槽位（`GLASS_SLOTS=8`，每窗一份 a/b/c，
  按 `block_id` 归属）；`glass_capture` 写本窗槽，`glass_apply` 取本窗槽，
  探针访问器读最近 capture 槽；`glass_session_reset` 释放全部槽。
- `compose.c`：玻璃采样时机从"所有窗合成前"下移到合成循环内、本窗上屏之前
  （前序窗已 blit 进后台，本窗面板尚未写入）。

### 门1 `gui glwhite` 串口原文（`artifacts/render-1212/glwhite/glwhite-serial.log`）
```
GL:scope root=2 w=180 h=140 keep_center=0 cap=360x260
GL:sample x=90 y=70 c0=0xD2D2D3 c1=0xD2D2D3 lum0=210 lum1=210 diff=0
GL:blur  x=90 y=70 raw0=0xD2D2D3 blur0=0xD2D2D3 raw1=0xD2D2D3 blur1=0xD2D2D3
GL:hl-in  bg=0xD9D9DA ndotl=64 band=1 base=0xD9D9DA
GL:hl-in2 bg=0xD2D2D3 ndotl=64 band=1 base=0x808080
GL:final x=90 y=70 f0=0x909090 f1=0x909090
```
判据对照：
- `GL:sample diff≥20`：**未过**，diff=0（c0=c1=0xD2D2D3，既非白底 0xFFFFFF 也非深底）。
- `GL:blur blur!=raw`：**未过**，blur0==raw0、blur1==raw1。
- `GL:hl-in bg 随白/深底翻转`：**未过**，bg0=0xD9D9DA、bg1=0xD2D2D3 未随 W 移开翻转。

### 结论（如实）
影子仍读到自身/兜底面板，**槽位虽已分窗但未采到下层窗**：
- 探针目标 root=2（B，180×140），但 `cap=360x260`（W 尺寸）——探针槽落在后捕获窗，
  多窗 roots 顺序与探针目标窗不一致；
- 后台缓冲在 capture 时点未含下层窗内容（窗口画进各自 surface 再 blit，capture 读到的
  是面板兜底 0xD2D2D3，不是 W 白底）。
- 本帧串口无 `RENDER:` 计数行（glwhite 探针未开 surf/deg 打点）。
- 帧：`artifacts/render-1212/glwhite/glwhite.png`（frame1 W 浅灰+B 灰叠压；frame2 W 移右下）。
后续：capture 需在"下层窗 surface 已合成进后台、本窗未上屏"的真实点读取，探针槽需按
目标 root id 定位而非最近捕获窗；模糊链 blur==raw 随采样错误一并遗留。

## ② dots-hc：指针相等改 token-id 比较，复验仍 FAIL —— 部分改动，NOT DONE

### 改动（产品 bug，已改码）
- `tokens.c`：保留 `active_token` 枚举 id，`gui_set_token` 同步；新增 `gui_active_token()`。
- `titlebar.c:147`：`gui_active_style() == gui_token_style(TOK_HIGH_CONTRAST)`
  → `gui_active_token() == TOK_HIGH_CONTRAST`。
- `paint.c:625`：calm_on 同口径改为按 token id 比较。

### 复验（`tests/gui_pixel_regress.py --group dots-hc`，端口 4712）
改前：HC 下实心黄、空心描边不生效。改后本构建：
```
frame=1280x1024 group=dots-hc bg=(0, 0, 0)
FAIL[0] dots_hc bar=(144, 68, 512, 24) dot0 中心不空（仍是实心填充）px=(255, 255, 0);
  dot0 square：(c-5,c-5) 应在形外/孔内;
  dot1 diamond：外角应为底（现为墨）...;
  dot2 circle：外角应为底（现为墨）
== 0/1 checks passed ==  RESULT=FAIL
```
仍实心黄 (255,255,0)、中心未挖空。token-id 比较是必要修复但**不充分**：
HC 主题已生效（bg 黑、黄 accent），空心描边仍没画上——疑圆点持久 surface 中心未被
清空、或空心分支描边后未擦除内芯。下轮查 `tbar_dot_spans` 内芯是否需要先填底色再描环。

## ③ ce：`run /bin/X` 绝对路径 resolve —— 产品路径正常，卡点在 gate 会话侧

### 取证（等价准备盘会话，`artifacts/gate/H12-ce-probe/`）
`df` 根卷 `hd0 65388K /`；`bootdev` = iso-grub。两条命令均跑通：
```
[CE] spawn pid=1 /bin/ATKPIPE.CE   (run /bin/ATKPIPE.CE)
[CE] exited pid=1 code=0 name=ATKPIPE
[CE] spawn pid=1 /bin/ATKPIPE.CE   (裸名 ATKPIPE.CE)
[CE] exited pid=1 code=0 name=ATKPIPE
```
代码路径：`shell.c:3572 cmd_run → spawn_ce_redirect → task.c:3837 fs_resolve_file`；
绝对 `/bin/ATKPIPE.CE` 在等价会话 resolve 成功、exit0。**产品 loader/exec/FAT 无回归。**

### 仍未闭环的差异
gate A11 复跑串口：`S8 autostart done` 耗时 89.6s（探针等价会话 6.0s），随后
`[CE] spawn fail=-2 /bin/ATKPIPE.CE`。89.6s 说明 gate 会话进入了 GUI 自启（AUTOEXEC
未被剥除或 fs/目录项状态在退向导后陈旧），此时根卷/cwd 与会话状态与文本 shell 不同。
可复现判据：**对比 gate 会话 autostart 耗时与 spawn 时点 fs 就绪态**；下一步在 gate
`run_one` 起手补一次 `cd /` + 目录项刷新，或核对 strip 在 gate 盘上是否真删掉 AUTOEXEC
条目（夹具侧，产品不动）。

## ④ pixel dark：未补帧 —— NOT DONE
## ⑤ review.md：NOT DONE
## ⑥ --finalize 15/15：NOT RUN
