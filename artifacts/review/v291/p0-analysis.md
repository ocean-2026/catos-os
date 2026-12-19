# CatOS v2.91.1 P0 静态分析：「崩溃 + 崩溃后持续花屏」

> 范围：只读静态分析（未改任何源码 / 二进制 / 构建产物，未启动 QEMU）。
> 基线：仓库 HEAD `f13daf31`，工作树含未提交的 v2.91.1 收尾改动（`shell.c` `/etc/textboot` 诊断标记等）。
> 复现样本：`artifacts/review/v291/shots/installwiz.serial.log`（`gui installwiz` 约 121 帧后命中）。
> 参照台账：`docs/developer/90-待办/T-2026-12-13-11-审计与复现.md`、`docs/developer/08-debugging.md`。

---

## 0. 结论速览（TL;DR）

1. **两次 `#PF` 是同一签名的 ring0 L2 故障**：`eip == cr2 ≈ 0x2612??0c`、`err=0`、`cs=8`、PDE/PTE 全空。即取指目标本身未映射，属于"野返回地址 / 野间接槽"，不是普通数组越界写穿 `.bss`。
2. **最有把握的根因（H1）**：协作调度帧（`ksp`/保存的 callee-saved 寄存器 + 返回地址）在某次切换中被弹成垃圾，`_cpu_switch_to` 的 `ret` 跳到 `0x2612220c`。证据：两次现场栈字都贴着 `ksp`（`011f8aa0` ≈ `ksp=011f8aa4`），崩后任务槽 `tid=0 / space.dir=0 / tss.esp0=0`（任务上下文已不可信）。该缺陷在 v2.89 之前就存在（T-2026-12-13-11 台账已记录同型），**不是 v2.90 SDF 几何新引入的**。
3. **次级放大器（H2）**：timer IRQ0 的 ISR 路径 `sched_timer_tick() → con_tick() → blink_apply()/paint()` 在中断上下文里做 GUI 绘制；GUI 帧与 ISR 嵌套共用内核栈，栈深/重入放大了帧槽被踩的概率。`con_mouse_poll()` 本身在当前树内**不在** ISR 里（仅键盘读线循环调用，见 §2.1），台账 A8 的旧描述需以现行代码为准。
4. **持久盘撕裂（H3）是次要风险，且大部分子系统已有自愈**：hive 注册表有 CRC32 + `.bak` + 读回校验 + 坏表隔离（`hive.c:505-562, 936-978`）；cfg 层有 `.new` 暂存 + 回读 + `.bak`（`cfg.c:216-322`）。残留缺口：cfg **读取时不回退 `.bak`**，坏行被静默跳过。
5. **v2.90 圆角 SDF / 接触环（H4）静态排除为 OOB 根因**：新循环全部夹到屏幕边界 `[0, disp_w/disp_h)`，未发现越界读写；但 surface 复用不清底、still-skip 存底一致性两个残留会产生残影/花屏观感（§2.3、§4-P3）。
6. **"崩溃后重启仍花屏"更可能是后台缓冲 / 显示残留 + 脏矩形未全覆盖，而不是配置被写坏**：`shadow_seed_from_lfb()`（`be_vbe24.c:761-774`）把 LFB 残留整屏拷进后台缓冲；未被本帧脏矩形覆盖的区域保留旧像素。配置解析路径对非法值均有拒绝/缺省兜底（§3.1），坏配置无法注入几何/颜色野值。

---

## 1. 现场与判读口径

### 1.1 本轮崩溃现场（`installwiz.serial.log` 尾部）

```
GUI:frame n=121 us=10405
[intr] exc page fault
int=0000000e err=00000000 eip=2612220c cr2=2612220c cr3=0134c000 cs=00000008 efl=00000206
eax=0132032c ecx=00000001 edx=00000000 ebx=00000016 ebp=00000012 esi=00000008 edi=00000001 esp=011f8a04
PF:CR cr3=0134c000 cs=00000008 eip=2612220c cr2=2612220c E=011f8a28 seg=011f89c8
PF:CR task tid=00000000 ksp=011f8aa4 rf=00000000 space.dir=00000000 tss.esp0=00000000
[pte] CR3=0134c000 VA=2612220c PDE=00000000 - PTE=00000000 -
PANIC: ... draw=00000006 kind=00000004 rnd=00000000 txtph=00000000
```

栈字（BSOD 24 字转储，自 `SP+0x10` 起）：

| 偏移 | 值 | 备注 |
|---|---|---|
| +0x10 | `0132032c` | = eax |
| +0x14 | `0131fb50` | 内核堆/槽地址 |
| +0x18 | `ffffffff` | |
| +0x1c | `01050301` | 内核代码区间 |
| +0x20 | `00000b16` | |
| +0x24 | `00000000` | |
| +0x28 | `011f8aa0` | **贴着 ksp=011f8aa4** |
| +0x2c | `00000b16` | |
| +0x30 | `00000000` | |
| +0x34 | `011f8aa0` | 同上 |
| +0x38 | `00000000` | |
| +0x3c | `010226aa` | = `PF:MC2 ret`（`con_mouse_poll` 的返回槽） |

### 1.2 与 T-2026-12-13-11 样本对照

| 项 | 旧样本 | 本轮 | 一致性 |
|---|---|---|---|
| eip/cr2 | `0x2612520c` / `0x2612260c` / `0x2612020c` | `0x2612220c` | 同型：`0x2612??0c` |
| err / cs | `0` / `8` | `0` / `8` | 一致（ring0 取指） |
| 栈段 | `esp=011e3a14`，`ksp=011e3ab4` | `esp=011f8a04`，`ksp=011f8aa4` | 同段、同贴 ksp 形态 |
| BSOD 打点 | `draw=6 kind=4 rnd=0` | `draw=6 kind=4 rnd=0` | 一致 |
| eax | `0130b2ac`（形似 `&prev->ksp`） | `0132032c` | 同型堆槽指针 |

### 1.3 判读口径（沿用 `08-debugging.md`）

- `rnd=0` → 崩在块 `render` 回调之外，不能把 render 槽当第一嫌疑。
- `draw=6 kind=4(BLK_TEXT)`：第 6 块文本已完整画完、render 槽已复位；崩溃发生在它**之后**（下一节点默认绘制 / 祖先裁剪 / 帧返回链）。
- `eip==cr2` 且 PDE 空：取指目标未映射。`0x2400000–0x2700000` 是 mmap/PIE 懒映射区，落在此区的"地址"多半是数据被当成了函数指针。
- 崩后 `tid=0 / space.dir=0 / tss.esp0=0`：当前任务元数据已不可信，属故障结果而非独立成因。

---

## 2. v2.90 / v2.91 改动逐项审计

> 改动基线：`git diff 38322ed8..HEAD -- kernel_v25/src`（v2.90 圆角阴影 SDF / 静止跳过 / 全局 caret / 默认圆角 + v2.91.1 system 用户 / initstate / bootscan / 直入桌面等）。

### 2.1 `be_vbe24.c`：鼠标纯色块 / 存底还原 / still-skip

| 位置 | 现状 | 评估 |
|---|---|---|
| `mc_restore()` `be_vbe24.c:347-375` | 按目标缓冲实际尺寸 `g_shadow_w/h`（降级档）或 `GFX24_W/H` 裁剪；逐像素回写 `mc_save` | 台账 A2/A3 的 shadow 尺寸裁剪**已在树内修复**；LFB 直写分支仍以 `GFX24_W/H` 为界，与当前 1280×1024 全尺寸分配一致，未触发 |
| `mc_save_and_draw()` `:380-407` | 先采底再 `fill(x,y,MC_W,MC_H,MC_COLOR)`；`fill` 自身裁到目标尺寸 | 无 OOB；`mc_save` 定长 `10×10×4` |
| `v24_mouse_cursor()` `:420-439` | 坐标夹到 `GFX24_W/H - MC_*`；shadow 态双矩形回拷 | 夹取以全尺寸为准；若 shadow 降级 640×480 而坐标 >640，`mc_save` 采底被 `wlim/hlim` 跳过，恢复时只回写已采部分——**残留边界条件**，低概率 |
| `v24_mouse_cursor_still()` `:481-496` | 静止查询：`mc_suppressed/mc_visible/mc_valid` 全满足 + 鼠标坐标未动才返回 1 | 供 compose 跳过 hide/show；见 §2.3 一致性问题 |
| `vbe24_shadow_init()` `:599-638` | 全尺寸 `W×H×3` 分配；失败回退 640×480；shadow pitch 只按 3B/px 算 | 台账 P0（shadow pitch 错用 4B/px 写穿）**已修复** |
| `vbe24_shadow_blit_rect()` `:648-676` | 双界裁剪：shadow 实际尺寸 ∩ `GFX24_W/H` | 已修台账 A2 |
| `vbe24_surf_blit_to_back()` `:688-711` | 源夹 `g_surf_w/h`，目标夹 `g_shadow_w/h` | 台账 A4 **已在树内加防御** |

**`con_mouse_poll()` 调用链澄清（纠正台账 A8 旧表述）**：
- 定义：`render.c:1683`；调用点仅 `keyboard.c:191, 205, 635`（读线 / 等待按键循环，任务上下文）。
- 当前树内 **`con_tick()`（`render.c:480-496`）不调用 `con_mouse_poll()`**；ISR 路径只做轮询排水（wheel）、blink 相位翻转与 `blink_apply()` 重绘。
- GUI 态 `con_gui_owned=1` 时 `con_mouse_poll()` 在 `render.c:1706` 早退；`PF:MC2` 每 10ms 重复打印来自读线循环的周期性唤醒，不是 ISR 内嵌套绘制。

### 2.2 `shadows.c` / `paint.c`：圆角 SDF 与接触环

**`shadows.c`**
- `gui_round_sdf2()` `:41-62`：2× 像素坐标圆角矩形 SDF；四角半径独立；`sh_isqrt` `:28` 整数平方根。半径分支内 `dx/dy` 已夹非负；无除零、无整数溢出路径（`w2/h2 = w/h*2`，块尺寸经 `sh_paint :79` 的 `w<=0||h<=0` 拒绝）。
- `sh_paint()` `:79-140`：外框 `[x0,y0,x1,y1]` 先夹到 `dw=disp_w()/dh=disp_h()`；逐像素 `d = gui_round_sdf2(...)`，`d>=pad2` 跳过，覆盖率线性衰减到 0。**循环边界闭合，未发现越界读写**。

**`paint.c`**
- `auto_corner_radius()` `:940`：排除根块 / 全出血 / 顶层浮层 / HC 强制 / 显式直角；只取 `st.corner_radius`。
- `gui_block_radii()` `:1212`：与 `body_fill/body_border` 同一判定（声明角 / calm 自动角 / 方角），供阴影与接触环复用。
- `halo_ring()` `:1279`：同心圆角外/内轮廓覆盖率相减得 1px 接触环；内外 SDF 矩形 `w-2/h-2`；循环同样夹到屏幕。内半径 `ir2 = (r-1)*2` 为启发式近似，**不构成内存安全问题**。
- `paint_halo()` `:1326`：有圆角走 `halo_ring`；方角走旧直角混合路径（像素等价）。

**静态结论**：SDF/接触环路径未见 OOB 或未初始化读；`sh_blend`（`shadows.c:70-76`）经 `gfx24_getpx/putpx` 读写，后者按目标缓冲裁剪。H4（SDF 越界）排除为本次 #PF 根因。

### 2.3 `compose.c`：脏矩形 / 双缓冲 / 静止跳过

- 全局 caret 相位：`gui_caret_poll()` `:538` 一带，帧前快照/损伤收集前翻转；`gui_caret_targets_mark()` 给带光标控件打脏位。
- 帧前 hide：`:604` 一带；静止跳过判定 `cur_skip` `:634` 一带：
  - `be->mouse_cursor_still()` 返回 1，且本帧所有 damage 矩形都不与箭头矩形相交，才跳过 hide/show；
  - 跳过分支 `:813` 一带不再 `show`。
- 圆角顶层浮层（开始菜单等）**不走离屏 surface**：`:711` 一带 `rounded_root` 判定后 `buf=0`，降级 legacy 直画；`:740` 一带仅在非圆角根时记 `surf_note_deg()`。

**残留问题（观感/残影，非崩溃）**：
1. **surface 复用不清底**：`render_surf.c:148-181` `surf_acquire()` 复用同槽缓冲，**不 memset 面板色**；窗口尺寸收缩 / 内容缩窄后，旧帧像素残留在缓冲边缘，随 blit 上屏。
2. **still-skip 存底一致性**：跳过时 `mc_save` 仍是上一帧采底；若本帧新内容覆盖了箭头矩形，下一帧非跳过 `mc_restore()` 会把旧存底盖到新内容上（残影）。当前 damage 相交判定只挡"损伤碰箭头"，不挡"新内容画进箭头矩形"。
3. 圆角根直画路径依赖 `body_fill` 全覆盖；圆角外弧区本应透明透出底层，若某叶子块自带底色矩形外溢到弧外，会留下方形色块（台账 §15 已知类别）。

### 2.4 `chrome.c`：全局 caret / 任务栏重绘

- `menu_search_render()` `:2057` 一带：空搜索词按全局 caret 相位画 2px 光标；占位文本带前导空格让位。
- `gui_caret_targets_mark()` `:5689` 一带：菜单搜索 / 登录口令 / inputbox / 记事本 / 终端 / 文件管理统一标脏。
- 任务栏重建 `tb_rebuild()` `:1466-1518`：固定项段 `:1468` 与运行实例段 `:1499` **均已补 `tb_n < TB_MAX` 守卫**（台账 A7 已在树内修复）。
- 菜单分组头字符串：`menu_grp_buf[32][2]` 常驻缓冲，修掉旧栈缓冲悬空（`b_text` 只存指针不拷贝）。

### 2.5 `input.c`：块生命周期

- 槽位：`hover_block / pressed_block / armed_block / drag_block`（`input.c:39-49`）。
- 帧末 presence sweep `:550-557`：每个槽用 `btable_get(id) != ptr` 对账，失效即清零——台账 A5 的悬垂读**已有对账兜底**。
- `on_click` 回调返回后继续用 `b->owner/x/y`（台账 A6）：现回调统一走 `leaving` + 帧末 sweep，未证实同步销毁；保留为潜在 UAF，静态未闭合。
- 块释放路径 `btable.c:58-80`：`anim_cancel` 撤动画槽、`id=0` 并清父/子/兄弟指针；input 槽不被主动通知，依赖 sweep 对账。

### 2.6 设置持久化与 FAT 写入原子性

**cfg 层（`/etc/style`、`/etc/cde.conf`、`/etc/desk.cfg`）**
- 写入 `cfg_set()` `cfg.c:216-322`：校验 key/value（长度、换行、字符集）→ 读旧文件 → 暂存 `<path>.new` → **回读逐字节校验** → 旧内容落 `<path>.bak` → 提交覆盖 `<path>` → 清理 `.new`。
- 残留缺口：**读取路径 `cfg_get()` `:166-189` 不回退 `.bak`**；主文件被撕裂时坏行静默跳过、缺键走缺省，不会用 `.bak` 顶替。
- 解析兜底：`cdeconf.c:80-149` 数值/颜色/方案名逐项校验，非法值拒绝并打串口；`fontsize` 限 8–32；`/etc/lang` 仅 3 字符（`install.c:191`、`lang.c:106`）。坏配置无法注入几何/颜色野值。

**hive 注册表（`hive.c`）**
- `hive_save()` `:505-562`：`hive_verify` → 序列化 + CRC32 → 先落 `.bak` → 整包写主文件 → **读回长度/槽数/CRC/逐字节比对**；校验失败回滚 `.bak`。
- `hive_init()` `:936-978`：主表损坏 → 隔离到 `HIVE_BAD` → 走默认种子 → 迁移 legacy `/etc/reg` 后再保存。**自愈闭环完整**。

**user 库（`/etc/passwd` 等）**
- 加载 `user.c:543-557`：`split_fields(...,8) >= 7` 才接受；第 8 列 `hidden` 缺省 0；口令字段解析失败按既有规则清零。字段数不足的撕裂行被跳过。

**FAT 写入原子性（`fs.c` / `fat.c`）**
- `fs_write_text()` `fs.c:1133-1153`：`fs_create_file` → 拷数据 → `fs_save()`（数据簇链 + 目录项分两次 I/O 落盘）。
- FAT 无 rename；提交是原位覆盖。崩溃窗口：数据簇写完、目录项未更新 → 新数据孤儿化、旧目录项保留；目录项写完、FAT 链未收尾 → 链尾不一致。**该层无暂存/回滚**；cfg/hive 在其上做了软件事务化，裸写路径（`/etc/lang`、`/etc/env`、壁纸/桌布等）没有。
- 本轮序列中 Settings 关闭已持久化、Notepad/Image/Browser 为只读打开；崩溃前的写操作集中在设置/向导/登录态，属 cfg/hive/user 已事务化面。

---

## 3. "崩溃后重启仍花屏"机制分析

### 3.1 假说 A：持久盘被写坏

**可能被写坏的文件与加载路径**：

| 文件 | 写入方 | 加载路径 | 撕裂后果（静态判断） |
|---|---|---|---|
| `/etc/style` | 设置 `st_save_kv`（style/iconsize/tint） | `gui_style_load()` `settings.c:217-222` → `cfg_get` | 坏行跳过 → 缺省样式；**不会产生彩色噪声块** |
| `/etc/cde.conf` | 主题/强调色/字号/动画 | `cdeconf_load()` `cdeconf.c:153-170` | 逐项校验拒绝；非法值回落默认 |
| `/etc/desk.cfg` | 圆角/吸附开关 | `desk_cfg_load()` `:174-208` | 同上去抖 |
| `/etc/lang` | 向导 / 语言切换 | `hive.c:889` 迁移 + `lang.c:106` | 3 字符小文件，撕裂概率低 |
| `/etc/passwd` | `user_save()` `user.c:479-486` | `user_db_init()` `:543` | 字段不足行跳过；隐藏标志缺省 0 |
| hive 主表 / `.bak` | `hive_save()` | `hive_init()` | CRC 失败隔离 + 默认种子，自愈 |
| `/etc/init.state` | `initstate.c:34-41` | `initstate_init()` | 先 staging `.tmp` 再提交；pending/done 标记 |
| `/etc/env`、`/etc/install.ok`、`/etc/panicmode`、autostart/桌布项 | shell/安装路径 | 环境/启动加载 | 裸写无事务；一般影响启动态，不直接绘制像素 |

**判断**：配置面均有类型校验/缺省兜底，撕裂最多导致"回默认外观"，**不能解释"左上角密集彩色噪声"**。除非：损坏的是某个被当位图/图标尺寸读的记录（本轮审计未发现该类数值直喂几何的路径），或 FAT 簇链撕裂使图标/字体资源读出脏数据。后者需 QEMU 取盘镜像核对（§5）。

### 3.2 假说 B：VRAM / 显示模式 / 后台缓冲残留（最贴合观感）

- **后台缓冲种子拷贝 LFB**：`vbe24_shadow_init() → shadow_seed_from_lfb()`（`be_vbe24.c:599, 761-774`）把 LFB 整屏读回 shadow。若 LFB 残留上一帧/上一启动的旧像素（含未被覆盖的左上角），shadow 一并继承。
- **脏矩形不全覆盖**：GUI 帧只重绘本帧 damage 涉及的子树包围盒；未覆盖区域沿用 shadow 旧值。若旧值是崩溃前半幅画面 / 旧 surface 残影，就表现为"操作即花屏、局部彩色噪点"。
- **surface 复用不清底**（§2.3-1）：离屏缓冲跨帧复用，旧像素不被面板色清掉；圆角根又绕开 surface 直画，两层叠加时旧底容易漏出来。
- **VRAM/寄存器残留**：软重启后 VBE 模式重入、LFB 内容在 QEMU/VMware 设备模型里不一定被清零；bootloader/前序会话残留可被 `shadow_seed_from_lfb` 带入。静态无法区分"LFB 残留"与"shadow 未刷"，需 QEMU 对比重启前后 LFB 转储（§5）。

### 3.3 假说 C：v2.90 SDF 越界 / 未初始化读

§2.2 已逐项核对：SDF 与接触环循环全部夹到屏幕边界，半径/距离计算无除零与溢出；`sh_blend` 经裁剪后的后端读写。**未发现** SDF 路径读未初始化缓冲或越界写。该假说静态排除。

### 3.4 假说强弱排序

| 假说 | 证据强度 | 说明 |
|---|---|---|
| B 后台缓冲/显示残留 + 脏矩形未全覆盖 | **强** | 直接解释"重启后局部噪声、操作后扩散"；代码路径明确（seed 拷贝、surface 不清底） |
| A 持久盘撕裂 | 中（限定范围） | 配置面自愈；仅当簇链撕裂损坏资源文件才参与，需取证 |
| C SDF 越界/未初始化读 | 弱（静态排除） | 边界闭合，未见 OOB |
| H1 协作帧/ksp 损坏（#PF 本体） | **强** | 两次栈贴 ksp、任务槽失可信；与花屏是两条独立故障链：#PF 导致崩溃，残留导致重启后花屏 |

---

## 4. 最小可落地补丁（按把握程度排序）

> 原则：低风险、可独立验证；不改调度核心语义。每条给改动位置、思路、风险、验证方法。当前**未落任何补丁**。

### P1（最高优先）：协作帧 / ksp 边界加固 + 最小现场探针

**针对 H1**：#PF 取指野值最可能来自协作帧恢复弹垃圾。

- **位置**：`task.c:309-391`（`schedule_to` / `cpu_switch_to` / `cpu_switch_park_and_resume` 前后）、`cpu.s:179-185`（`_cpu_switch_to`）。
- **改动思路**：
  1. 切换前对 `next->ksp` 做区间校验：落在该任务 kstack 区间 `[kstack_top-STACK_SIZE, kstack_top)` 内才允许 `cpu_switch_to`；越界则打 `PF:KS bad-ksp` 并停在当前任务（或回 idle），不执行野 `ret`。
  2. 校验保存帧五字：`[edi][esi][ebx][ebp][retaddr]` 中 `retaddr` 必须落在内核代码区间 `[0x01000000, _bss_end)`；非法则记录槽地址/原值并拒绝切换。
  3. 最小探针（不改控制流）：切换两侧按**绝对槽地址**读 `ksp` 五字，`PF:SWAP slot= before= after= tid= esp=`（台账 §探针纪律：不依赖 ebp 回溯，跨切换前后对照）。
- **风险**：低。只加校验与只读打点；不误判正常 idle  parked 帧。
- **验证**：
  - QEMU 命令（门禁同款）：
    ```
    qemu-system-i386 -smp 1 -cpu qemu32 -vga vmware -m 256 \
      -cdrom kernel_v25/catos.iso -serial file:artifacts/review/v291/p0/sw.log
    ```
  - 判据：复现 `gui installwiz` 121 帧同型 #PF 时，`PF:KS`/`PF:SWAP` 落档给出坏槽绝对地址与原值；校验生效后崩溃应转为受控拒绝切换，而非野 `eip=0x2612xxxx`。
  - 对照义务：探针开/关各跑一轮，确认不是插桩掩蔽 heisenbug（`08-debugging.md` 第 149-155 行）。

### P2：把 GUI 绘制移出 timer ISR，收敛 ISR 栈深

**针对 H2**：ISR 内嵌套绘制是帧槽被踩的放大器。

- **位置**：`task.c:496-518`（`sched_timer_tick`）、`render.c:480-496`（`con_tick`）、`render.c:469-478`（`blink_apply`）。
- **改动思路**：
  1. `con_tick()` 在 ISR 里只做相位翻转与置标志（`blink_pending=1` / wheel 排水），**不直接调 `blink_apply()`/`paint()`**。
  2. 真正的 blink 重绘下沉到任务上下文：GUI 空闲循环 / shell 读线循环在取事件前检查 `blink_pending`，非 ISR 态执行 `blink_apply()`。
  3. 复核 `svga_tick()`、`usb_poll()`、`locktest_tick_hook()` 是否也在 ISR 里做绘制/重活；同类下沉。
- **风险**：低-中。blink 相位由 10ms 节拍驱动，下沉到任务上下文最坏延迟一个调度片；需确认无 ISR 独占的绘制时序依赖。
- **验证**：QEMU 复现菜单/桌面长时间挂起（参照 `tests/pf_repro_mouse.py` `--trajectory hscan`）；对比补丁前后 10 次运行 #PF 触发率；串口确认 ISR 路径不再出现 `paint/putpx` 栈帧。

### P3：surface 复用清底 + still-skip 存底一致性

**针对 H3-残留 / 花屏观感**。

- **位置**：`render_surf.c:148-181`（`surf_acquire`）、`be_vbe24.c:481-496`（`still`）、`compose.c:634-660`（skip 判定）。
- **改动思路**：
  1. `surf_acquire()` 新建/复用缓冲时，按面板底色（父块/根背景色）整缓冲 memset 清底，再画叶子；尺寸变化重建时同样清底。
  2. still-skip 判定补一条：本帧 damage 之外，若新内容绘制矩形与箭头矩形相交，也不允许跳过 hide/show（当前只判 damage 相交）。
  3. 或更稳：跳过时不沿用旧 `mc_save`，下一帧 show 前强制重新采底；保证存底与当前后台一致。
- **风险**：低。清底增加一帧一次整缓冲写；不改几何契约。
- **验证**：QEMU 打开开始菜单 / 多开 Notepad/终端，观察圆角外弧区与窗口边缘有无旧帧残影；截 PPM 对比补丁前后左上角 100×100 区域像素一致性。

### P4：cfg 撕裂自愈（读时回退 `.bak` / 坏行隔离）

**针对 H3-配置面残留缺口**。

- **位置**：`cfg.c:166-189`（`cfg_get`）、`cfg.c:216-322`（`cfg_set`）。
- **改动思路**：
  1. `cfg_get` 解析主文件前先做轻量完整性校验（行数/换行/键字符集）；主文件坏 → 尝试读 `<path>.bak` 顶替。
  2. 坏行隔离：无法解析的行跳过并打串口 `CFG:bad-line`，不影响其余键。
  3. 与 hive 对齐：提交前 `.bak` 必须可读；`.bak` 缺失时在串口告警。
- **风险**：低。纯读取路径加固；注意 `.bak` 与主文件同盘，撕裂同时影响两者的窗口仍在。
- **验证**：手工构造撕裂 `/etc/cde.conf`（截断半行/坏字符）注入盘镜像，重启确认回默认外观、无花屏、串口有 `CFG:bad-line` 记录。

### P5：保留并复核已在树内的防御项（不新增行为改动）

- `render.c:741-746` `con_clamp_grid()`：cols/rows 夹 `CON_MAX_COLS/ROWS`（台账 A1）——**保留**。
- `be_vbe24.c:353-354, 383-384, 654-657, 691-698`：shadow/surf 实际尺寸裁剪（台账 A2/A3/A4）——**保留**。
- `input.c:550-557`：hover/pressed/armed/drag 槽 sweep 对账（台账 A5）——**保留**。
- `chrome.c:1468, 1499`：`tb_n < TB_MAX` 双段守卫（台账 A7）——**保留**。
- 待补（低优先）：台账 A6 `on_click` 回调内同步销毁块的 UAF 复核；`btable_free` 主动通知 input 槽清零，缩短 sweep 窗口。

---

## 5. 无法静态确认、需 QEMU 验证的清单

1. **#PF 坏槽写者**：静态无法确定谁踩了协作帧 `ksp` 槽（定时器 ISR 嵌套绘制 / 块回调 UAF / 栈缓冲越界写）。需 P1 探针在绝对槽地址上切换前后对照，结合崩后 `PF:CR` 栈字与 `PF:NODE/MC2/BTF/BTA` 环形留档定位写者。
2. **重启后花屏的数据源**：需对比重启前后 LFB / shadow / surface 转储，区分"VRAM 残留"、"shadow 未刷"、"surface 旧底"；并核对盘镜像 FAT 簇链/目录项是否撕裂、图标/字体资源是否读出脏数据。
3. **ISR 栈深实测**：`con_tick→blink_apply→paint` 在 ISR 内的实际栈占用与嵌套层数，需 QEMU 打点（栈水位线）确认是否逼近 kstack 边界；静态只有调用链，无栈帧大小实测。
4. **still-skip 残影触发条件**：需复现"静止指针 + 新内容画进箭头矩形"的具体窗口组合，确认残影是否可见、方向（旧存底盖新内容）。
5. **簇链撕裂概率**：`fs_write_text` 数据簇与目录项分两次 I/O，崩溃窗口内的实际撕裂形态需 QEMU 断电/强杀注入后取盘镜像核对；静态只能判断时序。
6. **cdeconf/cfg 坏值到达面**：除已审计的 theme/accent/fontsize/shape/snap 外，是否还有未枚举的键被解析后直喂绘制几何，需全量走读 `settings.c` 与各组件加载路径确认。
7. **hive `.bak` 双写同时撕裂**：CRC 自愈假设 `.bak` 可读；同盘同时撕裂 `.bak` 的残余窗口静态无法排除，需故障注入验证。

---

## 附：本轮审计引用的关键文件:行号

- 调度/帧：`kernel_v25/src/task.c:309-391, 496-518`；`kernel_v25/src/cpu.s:179-185`
- 终端渲染：`kernel_v25/src/render.c:469-496, 741-746, 1683-1770`
- 后端/鼠标/影子：`kernel_v25/src/be_vbe24.c:347-407, 420-496, 599-638, 648-711, 761-774`
- 阴影/接触环：`kernel_v25/src/gui/shadows.c:28-76, 79-140`；`kernel_v25/src/gui/paint.c:940, 1212, 1279, 1326`
- 合成/双缓冲：`kernel_v25/src/gui/compose.c:538, 571, 604, 634, 711, 740, 813`；`kernel_v25/src/gui/render_surf.c:148-181`
- 任务栏/caret：`kernel_v25/src/gui/chrome.c:2057, 5689, 1466-1518`
- 输入生命周期：`kernel_v25/src/gui/input.c:39-49, 550-557`；`kernel_v25/src/gui/btable.c:58-80`
- 持久化：`kernel_v25/src/cfg.c:166-322`；`kernel_v25/src/hive.c:505-562, 936-978`；`kernel_v25/src/user.c:479-486, 543-557`；`kernel_v25/src/fs.c:1133-1153`；`kernel_v25/src/initstate.c:34-41`
