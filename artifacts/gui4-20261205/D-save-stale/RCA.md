# 缺陷 4 RCA：记事本“只有第一次保存生效”（第二次保存重开仍旧）

- 仓库：`/home/user/work/catos-os`，HEAD `de0a617`
- 任务性质：**只读代码分析**。未修改任何仓库源码，未跑 QEMU / 门禁 / 构建。
- 起止：2026-12-05 20:10–20:20 CST（广州），用时约 10 分钟。
- 现象：记事本第一次 Ctrl+S 后内容留存；同一文件再编辑、再保存，关闭重开后看到的仍是第一次内容（或看不到新内容）。
- 既有背景：T-2026-12-04-06（待办表 :609）无头两轮循环 + 跨簇变长均**未能复现**；证据见 `artifacts/v283/guibatch-1204/02-notepad-save2/ROOTCAUSE.md`。T-2026-12-05-02（待办表 :619）**已证伪销项**（宿主测试桩回读错副本，非内核块写缺陷），本报告不沿用该结论。

---

## 0. 链路逐行核对（第二次保存 → 重开读回）

保存侧：
1. `notepad.c:584-593` `np_save()`：`np_file->data[i]=np_buf[i]`（:586）→ 补 NUL（:587）→ `np_file->size=(uint16_t)np_len`（:588）→ `fs_save(np_file)`（:589）；仅 `r==0` 才清 dirty（:590）。
2. `fs.c:1008-1014` `fs_save()`：`fs_rcache_invalidate()`（:1010）→ `fat_write_file(f->cluster, f->data, f->size)`（:1011，失败 return -1）→ **`fat_update_entry(...)` 返回值被丢弃，函数仍 `return 0`**（:1012-1013）。
3. `fat.c:1211-1266` `fat_write_file()`：按 `need` 簇循环（:1225-1242），链尾耗尽 `fat_alloc` 追加（:1231-1238），写完截断旧链（:1245-1254），尾簇置 EOC（:1255-1258），`fat_flush()`（:1259）；中途失败走 undo 回滚 FAT（:1262-1265）。
4. `fat.c:1163-1189` `fat_update_entry()`：遍历目录簇按 `name83_eq` 匹配（:1175），写 `clus_lo/clus_hi/size`（:1176-1178）后 `fat_write_cluster(c, buf)` 回写（:1181）；找不到、读到 `0x00` 结尾或读簇失败返回 -1（:1169/:1172/:1188）。
5. `fat.c:303-307` `fat_write_cluster()`：`cc_valid=0`（:305）→ `ata_write(...)`（:306）。
6. `ata.c:238-259` `ata_write()`：写扇区（:251-255）→ `CMD_FLUSH`（:256）→ `ata_wait_ready()`（:257）→ **无条件 `return 0`**（:258）。`ata_wait_ready()`（:50-55）只轮询 BSY(0x80)，**不采样 ERR(0x01)/DF**。

重开侧：
7. `notepad.c:470-481` `np_load()`：`fs_open_file(np_path)`（:472），失败才 `fs_create_file`（:473），按 `np_file->size` 拷回缓冲（:475-478）。
8. `fs.c:894-937` `fs_open_file()`：目录项解析出 `cluster/parent_cluster/name83`（:922-924），`size=e.size`（:929-931），`fat_read_file(e.cluster, sz, tmp)` 读入（:933）。
9. 读缓存：`cc_clus` 单槽簇缓存 `fat.c:99-101`、读路径 :289-300，簇写时 :305 置 `cc_valid=0`；绝对路径→目录项缓存 `rc_clus/rc_size` `fs.c:33-35`，`fs_rcache_invalidate()` `fs.c:36`，`fs_save` 内 :1010 已失效。

---

## 1) `g_ent` 单例覆写排查（Q1）

### 1.1 单例事实
- `fs.c:28`：`static fs_entry_t g_ent;` —— 全系统**唯一**打开句柄槽位。
- `fs_open_file()` `fs.c:919` `memz(&g_ent,...)` 后在 :920-935 填 `cluster/parent_cluster/name83/name/size/data`，:936 `return &g_ent`。
- `np_file` 只是指向 `g_ent` 的指针（`notepad.c:472-473`）。此后若任何代码再调 `fs_open_file`/`fs_create_file`，`g_ent` 字段被另一文件覆盖；`np_file->cluster/parent_cluster/name83` 随之变成**另一个文件**的目录项，而 `np_file->data` 仍会被 `np_save` 覆写成记事本缓冲（:586）。

### 1.2 存活代码全量调用点（`kernel_v25/src`，已排除 `artifacts/docs`）

| 调用 | 位置 | 是否覆写 `g_ent` | 说明 |
|---|---|---|---|
| `fs_open_file` | `fs.c:894`（定义）、`fs.c:941`（被 `fs_create_file` 包） | 是 | 单例槽 |
| `fs_open_file` | `notepad.c:472` | 是 | 记事本 `np_load` |
| `fs_open_file` | `chrome.c:932` `desk_layout_load()` | 是 | 桌面布局加载；启动 `chrome.c:1179`，复核路径 `chrome.c:4125` |
| `fs_create_file` | `fs.c:939-942`（touch+open） | 是 | 包一层 `fs_open_file` |
| `fs_create_file` | `notepad.c:473` | 是 | 记事本新建分支 |
| `fs_create_file` | `chrome.c:959` `desk_layout_save()` | 是 | **图标拖拽结束**持久布局时触发；`:981` 再 `fs_save(f)` |
| `fs_create_file` | `shell.c:4208` `edit` 命令 | 是 | GUI 模式已在 :4203-4207 降级为只读 `cmd_cat`，不进此分支 |
| `fs_create_file` | `fs.c:1108`（`fs_write_text` 内部） | 是 | 经 `fs_create_file → fs_open_file` |
| `fs_save` | `fs.c:1008`（定义）、`fs.c:1114`（`fs_write_text` 内部） | 否（不打开槽位） | 直接写当前句柄 |
| `fs_save` | `notepad.c:589` | 否 | 记事本保存 |
| `fs_save` | `shell.c:3990` `ed_save` | 否 | nano 编辑器保存 |
| `fs_save` | `chrome.c:981` | 否 | 桌面布局保存 |
| `fs_touch` | `fs.c:498-509`、`fs.c:940` | **否** | 只 `resolve_path` + `create_path`，不触碰 `g_ent` |
| `fs_touch` | `shell.c:2354` `cmd_touch` | 否 | 同上 |
| `fs_touch` | `task.c:1534` `sys_touch_uid` | 否 | 同上 |
| `fs_write_text` | `task.c:1560` `sys_save_uid`（CE app `file_write`） | **是（间接）** | → `fs.c:1108` → `fs_create_file` |
| `fs_write_text` | `cfg.c:286 / :303 / :311` `cfg_set()` 四段式 | **是（间接）** | `.new`/`.bak`/commit 各写一次，三次经过 `fs_create_file` |
| `fs_write_text` | `cdeconf.c:229` `cdeconf_save_shape()` | **是（间接）** | 走 `fs_write_text` |
| `fs_write_text` | `lang.c:106` | **是（间接）** | 语言切换写 `/etc/lang` |
| `fs_write_text` | `shell.c:910/:933/:1123/:4498-4506/:5788/:6838/:7067` | **是（间接）** | 包管理/env/panicmode/size 等命令 |
| `fs_write_text` | `chrome.c:4710-5247` 探针函数群 | **是（间接）** | 仅探针入口触发 |
| `fs_write_text` | `bench_light.c:296-398` | **是（间接）** | 基准，非日常路径 |
| `fs_write_raw_mode` | `fs.c:1225-1270` | **否** | 直接 `resolve_path`/`fat_lookup_name`，不开句柄槽 |
| 只读路径 | `fs_read_text` `fs.c:1086-1098`、`fs_read_at` `:1158-1222`、`fs_resolve_file` `:1018-1058` | **否** | 用 `rc_clus/rc_size` 目录项缓存，不经 `g_ent` |

GUI 内打开文本的入口：`filemgr.c:271`、`lnk.c:97`、`chrome.c:1027/:1633/:2451/:2799/:3460/:3670/:3719/:5310/:5421/:5462/:5816` → 最终都汇到 `gui_notepad_open`；文件管理器列举/读图标走 `fs_enum*`/`fs_read_at`，不覆写 `g_ent`。`settings.c:96`、`lnk.c:36`、`images.c`、`svg.c`、`decl.c`、`browser.c` 均为只读路径。

### 1.3 覆写发生的条件（H-B 机制）
`np_load` 把 `g_ent` 绑到记事本文件之后、`np_save` 之前，若下列任一存活路径跑过，`np_file` 别名即指向别的文件：
- 桌面图标拖拽结束 → `desk_layout_save` `chrome.c:959`；
- 设置/主题/外形切换 → `cfg_set` `cfg.c:286/:303/:311` 或 `cdeconf.c:229`；
- 后台 CE app 调 `file_write` → `task.c:1560`；
- shell 内 `edit`/env/配置类写命令（GUI 下 `edit` 已降级）。

被覆写后，第二次 `np_save` 把记事本字节写进**对方文件**的簇、更新**对方**目录项；记事本原文件目录项/簇保持第一次保存状态，重开读到旧内容。

---

## 2) 簇链自洽性复核：变长 / 变短（Q2）

`fat_write_file` `fat.c:1211-1266`：

**变长（need 增加）**：
- 循环到旧链尾 `c=EOC` 或越界时 `fat_alloc()` 取新簇（:1231-1233）；`prev` 链到新簇（:1235 `fat_set(prev,nc)`），新簇写数据（:1239），`prev=nc`（:1240）。
- 追加簇首簇不变，目录项 `cluster` 仍指向首簇，正确。
- `fat_alloc` 会读盘核对候选簇是否真空闲（:257-270），避免复用宿主侧已占用簇。

**变短（旧链剩余簇）**：
- 写完 `need` 簇后，`c` 停在旧链下一簇；截断循环 `:1245-1250`：`fat_get(c)!=EOC` 才继续走链，逐簇 `fat_set(c,0)`；循环出口后 :1251-1254 把最后这一簇也释放；:1255-1258 `fat_set(prev, FAT_EOC)` 收口。
- 静态复核：未发现把已链好的尾簇误释放、或 `prev` 写成 EOC 后仍留悬挂链的路径。单簇文件缩短时 `c=EOC`，两个释放分支都被 `c>=2 && c<clus_hi()` 挡掉，`prev` 重置 EOC 为同值 no-op。

**失败回滚**：`undo[]` 记录每条 `fat_set` 旧值（:1221/:1234/:1236/:1247/:1252/:1256），`fail:` :1264 逐条还原，内存 FAT 不留半成品链。

**遗留观察（非链逻辑缺陷）**：
- 截断只释放 FAT 链项，**不清零旧簇数据**；簇内旧字节由目录项 `size` 掩盖。一旦目录项 `size` 没更新成功（见 H-A 元数据路径），重开按旧 size 读，旧尾字节外露。
- 截断依据的是内存 FAT 缓存；`fat_alloc` 对新簇做了盘面对拍，但截断释放不做盘面二次核对。
- 既有无头证据：704B 跨簇变长保存/重开摘要一致（`ROOTCAUSE.md` 表 grow-save/grow-reopen），本卷簇分配路径工作正常。

---

## 3) 目录项 size 字段宽度 / 截断（Q3）

- 盘上目录项 `struct dent` `fat.c:32-45`：`size` 为 **`uint32_t`**（:44，偏移 28），`clus_hi` :40、`clus_lo` :43。
- 句柄 `fs_entry_t.size` 为 **`uint16_t`** `fs.h:28`；`FS_DATA_MAX=4096` `fs.h:13`；记事本输入上限 `FS_DATA_MAX-1` `notepad.c:561`。
- 上限核算：`np_len ≤ 4095 < 65535`，`np_file->size=(uint16_t)np_len`（`notepad.c:588`）与 `g_ent.size=(uint16_t)sz`（`fs.c:931`）**不存在 16 位回绕/截断**；`fat_update_entry` 形参 `size` 为 `uint32_t`（`fat.c:1164`），写 `e->size=size`（:1178）与盘上 32 位字段匹配。
- 结论：**Q3 排除字段截断**。唯一相关的边界行为：`fs_open_file` 若读到盘上 `size ≥ FS_DATA_MAX`，会夹到 `FS_DATA_MAX-1`（`fs.c:930`），这是读侧截断，与第二次保存写陈旧无关。

---

## 4) 写持久化：FAT 落盘 / FAT#2 / 错误吞噬（Q4）

- `fat_flush()` `fat.c:227-244`：journal 非空时按脏扇区读-改-写，**FAT#1**（:236 `part_start+RESERVED`）与 **FAT#2**（:237 `part_start+RESERVED+fat_sz`）各写一遍；journal 溢出才整区双写（:231-232）。FAT#2 镜像有写。
- `fat_flush_sector()` `:212-225`：`ata_read` 失败返回 -1；`fat_flush` :236-237 收到非 0 直接 `return`，journal 保留待重试，但 **`fat_flush` 是 void，`fs_save` 拿不到这个失败**。
- `fsinfo_update()` `:189-208` 内 `ata_write(... sec)`（:207）返回值未检查。
- `fat_write_cluster()` `:303-307` 走 `ata_write`，返回值透传；但 `ata_write` 本身**恒返回 0**：
  - `ata.c:251-255` 数据扇区写出；
  - `ata.c:256` 发 `CMD_FLUSH`；
  - `ata.c:257` `ata_wait_ready()`；
  - `ata.c:258` `return 0` —— **不读状态端口 ERR(0x01)/DF，不检查 FLUSH 结果**。
  - `ata_wait_ready()` `:50-55` 循环只清 BSY(0x80) 即退出，ERR 位从不采样。对照 `ata_wait_drq()` `:58-66` 在读路径里是查 ERR 的（:62），写路径没有对等检查。
- 即：数据簇回写、目录项簇回写、FAT 扇区回写任一被驱动器拒绝/出错，上层都可能记成功。

---

## 5) 读回路径：是否可能“写成功但读回旧数据”（Q5）

- 簇缓存 `cc_clus/cc_buf` `fat.c:99-101`：`fat_write_cluster` 一进来就 `cc_valid=0`（:305），写后不会回读旧快照。
- 目录项缓存 `rc_clus/rc_size` `fs.c:33-35`：`fs_save` :1010 失效；`fs_write_text` :1107、`fs_write_raw` :1121、删除 :1300/:1343、挂载切换 :1431/:1451、格式化 :432/:456 均失效。
- `fs_open_file` 重开时重新 `fat_lookup_name` 解析目录项（:916），再按目录项 `cluster/size` 读链（:933），不走任何旧句柄快照。
- 结论：**缓存失效链路齐备，“写成功却读回旧缓存”不构成独立路径**。重开读到旧内容只可能来自：(a) 盘面簇内容根本没写下去（写被吞，H-A 数据路径）；(b) 目录项 `size/cluster` 没更新，按旧元数据读（H-A 元数据路径或 H-B 写到了别的文件）。

---

## 6) 结论：主根因 / 备选 / 判别实验

### 6.1 主根因（推断，需现场探针坐实）—— H-B：`g_ent` 单例被中途覆写，第二次保存写错文件
**机制链（每条有 file:line）**：
1. `fs.c:28` 全系统单一句柄槽 `g_ent`；`fs.c:919-927` 每次 `fs_open_file` 全量覆写 `cluster/parent_cluster/name83`。
2. 记事本 `np_load` 绑定后（`notepad.c:472-473`），保存前若有桌面布局保存（`chrome.c:959`）、设置/主题/外形持久化（`cfg.c:286/:303/:311`、`cdeconf.c:229`，经 `fs.c:1108→fs_create_file`）、后台 CE app `file_write`（`task.c:1560`）或 shell 写命令介入，`np_file` 别名指向另一文件。
3. 第二次 `np_save`（`notepad.c:586-589`）把记事本缓冲拷进被覆写的 `g_ent.data`，再按**对方**的 `cluster/parent_cluster/name83` 走 `fs_save`（`fs.c:1011-1012`）：内容落进对方簇、更新对方目录项；记事本文件目录项与簇维持第一次保存状态。
4. 重开 `np_load`（`notepad.c:472`）按记事本旧目录项读回 → 看到第一次内容。

**与现象的吻合点**：首次保存前无介入者，故首次正常；第二轮“关闭→重开”之间桌面/设置/后台活动先动过单例，故第二轮失效。无头干净循环无介入者，因此两轮 + 跨簇均复现不出（与既有证据一致）。

### 6.2 备选根因（代码缺陷已证实，是否触发取决于介质）—— H-A：写盘静默失败链，失败仍报成功
两个已坐实的缺陷叠加：
- **元数据路径**：`fs.c:1012` 丢弃 `fat_update_entry` 返回值，`fs_save` 仍 `return 0`。对照同树 `fs_write_raw` `fs.c:1153` `return fat_update_entry(...)`、`fs_write_raw_mode` `fs.c:1267-1269` `int ur=...; return ur;` —— 只有 `fs_save` 不传播元数据写结果。目录项 `size/cluster` 回写失败时，重开按旧元数据读回旧长度/旧链。
- **数据路径**：`ata.c:256-258` FLUSH 后不采样 ERR/DF、无条件 `return 0`；`ata.c:50-55` `wait_ready` 只等 BSY。数据簇/目录项簇/FAT 扇区被驱动器拒绝时，内核记成功、`np_save` 清 dirty（`notepad.c:590`），盘面却是旧内容。
- 叠加效应：`fat_flush` 内部 RMW 失败只留 journal、不上抛（`fat.c:236-237`，void 返回）；`fsinfo_update` 的 `ata_write` 也未检查（`fat.c:207`）。

**与现象的吻合点**：写失败被完全静默，无 `save failed` 反馈；QEMU 软盘不置 ERR/DF，无头环境不会触发，故未复现。真实介质（或特定镜像/控制器）上才可能出现。

### 6.3 不改代码即可判别的实验

**探针打点位置（串口）**：
- `notepad.c:586` 前 / `:589` 后：打印 `np_file->cluster`、`parent_cluster`、`name83[11]`、`size`、`np_len`。两次保存各打一轮。
- `fs.c:1011` 后：打 `fat_write_file` 的 rc；`:1012` 后：打 `fat_update_entry` 的 rc（当前被丢弃，需临时打点，不改生产逻辑）。
- `ata.c:257` 后：读状态端口 `base+7`，打印 ERR(0x01)/DF/BSY 位；记录每次写命令的 LBA 与状态。

**命令对比（两轮保存后回到外壳）**：
- `cat /notes.txt`（或对应记事本路径）看正文；
- `ls --raw /`（或 `fs` 探针）看该文件 **size 与首簇号**；同时列出桌面布局/`/etc/style`/`/etc/shape`/后台 CE 写出文件的 size 与簇号。

**判别矩阵**：

| 观测结果 | 结论 |
|---|---|
| notes.txt 的 size/簇仍是第一次值；另一个被介入路径写过的文件 size 变成第二轮记事本长度 | **H-B 坐实**：单例覆写，保存写错文件 |
| notes.txt 目录项 size 已是第二轮长度，但簇内正文仍旧 | **H-A 数据路径**：数据簇写被吞（`ata_write` 静默失败） |
| notes.txt 目录项 size/簇仍旧，`fat_update_entry` rc=-1 | **H-A 元数据路径**：目录项回写失败且 `fs.c:1012` 吞掉 |
| 打点显示第二次保存时 `np_file->cluster/name83` 已不等于记事本文件 | **H-B** |
| `ata_write` 出口状态端口 ERR/DF 置位 | **H-A** 介质/驱动侧失败 |

**会话序列对照**：
- A 组：记事本打开后不碰桌面、不切设置、不跑后台 app，直接两轮保存→重开；
- B 组：第二轮打开后拖拽一次桌面图标（触发 `chrome.c:959`）或切换一次主题/外形（触发 `cfg_set`/`cdeconf_save_shape`），再保存→重开。
- 仅 B 组复现 → H-B；A、B 组都可能复现且伴随 ERR 状态 → H-A。

**现场核对项**：第二次保存时是否有 CE app / 开机自启脚本在跑 `sys_save`（`task.c:1560`）；用户打开记事本的入口是桌面快捷方式、文件管理器还是菜单（影响中间是否经过布局/设置持久化）。

---

## 7) 最小修复方案草案（仅草案，本次未落地）

1. **`fs_save` 检查元数据回写结果**（`fs.c:1012`）：
   `int ur = fat_update_entry(...); if (ur != 0) return -1;` 与 `fs_write_raw_mode` `fs.c:1267-1269` 对齐；`np_save` 已按 rc 决定是否清 dirty（`notepad.c:590`），元数据失败不再被记成功。
2. **`ata_write` 采样错误状态**（`ata.c:256-258`）：FLUSH 后读状态端口，ERR(0x01) 或 DF 位置位返回 -1；`ata_wait_ready`（`:50-55`）增加 ERR 退出分支，与读路径 `ata_wait_drq` `:62` 对等。
3. **`fat_write_file` 链长与目录项 size 对齐**：当前静态复核链逻辑自洽（见 §2），主要补错误传播——`fat_flush` 的 RMW 失败应上抛，`fs_save` 能感知；缩短后旧簇残留字节由正确的目录项 size 掩盖，size 更新失败时不应落“成功”。
4. **记事本句柄防御**：
   - `fs_save` 后**不需要**重新 `fs_open_file` 刷新 `g_ent`（句柄字段在保存路径内未被重定位）。
   - 若要防单例覆写，`np_save` 前可凭 `np_path` 重新解析一次校验 `cluster/name83` 是否仍属本文件；但这只是止血。**本质修法**是 FS 层把单例 `g_ent` 改为每调用方独立句柄（或句柄携带路径/族号校验），并隔离 `fs_write_text/cfg_set` 等间接创建路径与编辑器共享槽位——否则在 `np_save` 内二次 `fs_open_file` 本身仍是覆写同一槽，不解决并发/重入问题。
5. 附带：`fsinfo_update`（`fat.c:207`）与 `fat_flush` 内部 `ata_write` 的返回值应纳入失败上报。

---

## 8) 证据分级：已证实 / 仅推断 / 需实机确认

### 8.1 已证实（本次代码直读，行号可复核）
- `g_ent` 为单例槽：`fs.c:28`；覆写点 `fs.c:919-927`；`np_file` 为别名：`notepad.c:472-473`。
- §1.2 全部 `fs_open_file/fs_create_file/fs_save/fs_touch/fs_write_text/fs_write_raw_mode` 调用点清单与是否覆写单例。
- `fs.c:1012` 丢弃 `fat_update_entry` 返回值；对照 `fs.c:1153`、`fs.c:1267-1269` 均传播 rc。
- `ata.c:256-258` 写后无条件 `return 0`；`ata_wait_ready` `:50-55` 仅轮询 BSY，ERR/DF 未采样；读路径 `ata_wait_drq` `:62` 有 ERR 检查。
- 目录项 `size` 为 32 位（`fat.c:44`），句柄 `size` 为 16 位（`fs.h:28`），上限 4096（`fs.h:13`），**无字段截断**（§3）。
- `fat_flush` 同写 FAT#1/FAT#2：`fat.c:236-237`；簇缓存写时失效：`fat.c:305`；目录项缓存写前失效：`fs.c:36/:1010`。
- `fat_write_file` 簇链/undo 结构：`fat.c:1211-1266`；静态复核未见误释放/悬挂链（§2）。
- 既有无头实测：两轮保存、704B 跨簇变长保存/重开摘要一致（`artifacts/v283/guibatch-1204/02-notepad-save2/ROOTCAUSE.md`）。

### 8.2 仅推断（代码有路径，现场行为未抓到）
- H-B：第二轮保存前存在某个介入路径覆写了 `g_ent`。介入候选已列（§1.3），但本次静态分析无法确定现场会话实际跑了哪一个。
- H-A：真实介质/控制器在写时置 ERR/DF；QEMU 软盘不置位，因此无头不复现属于预期，不等于驱动缺陷不存在。
- “首次正常、第二次失效”的时间相关性更像状态依赖（H-B）而非介质概率性失败（H-A），但需探针数据确认。

### 8.3 需实机 / 现场确认
- 第二次保存瞬间 `np_file->cluster/parent_cluster/name83` 实际指向哪个文件（串口打点，§6.3）。
- 驱动器 FLUSH 后状态端口 ERR/DF 实测值；`fat_update_entry`/`fat_write_file`/`ata_write` 各步 rc。
- 复现序列中是否存在后台 CE app、自启脚本、桌面拖拽、设置/主题切换等介入动作。
- 用户实际编辑的文件路径（是否 `/notes.txt`、是否位于 `/Desktop`、是否为内置只读条目）。
- 1024×768 模式与本树 800×600 VBE24 构建之外的环境差异（沿既有 `ROOTCAUSE.md` 未闭环项）。

### 8.4 已排除 / 不沿用
- 目录项 size 16 位截断：排除（§3）。
- 簇链误释放 / 悬挂链：静态复核未发现（§2）。
- 缓存未失效导致读回旧快照：排除（§5）。
- T-2026-12-05-02 “客体侧 file_write 不落盘”：已销项为宿主测试桩回读错副本（待办表 :619），不作为本缺陷根因引用。
