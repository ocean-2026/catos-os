# R11 — cc 自举线第七刀（CC2.CE 落盘定位）

- 时间：2026-12-05 14:40–14:52 +08；时间盒 60 min（短平快定位刀）。
- Worktree：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap`；基线 `76f7bbd`（R10）。
- 本刀**零源码改动**：未改 `extapp/cc.c`、未改 `kernel_v25/src/**`、未改 `paging.h`。

## 一行裁决

`cc2==cc3 否 | cc2 MISSING | cc3 MISSING | 门禁 N/A（零代码改动，未构建/未跑门） | 探针：宿主 parsed-to-completion 不变；客人写盘不落盘 | 套件 80/53/27（沿用 R10，未重跑） | 落盘根因：目录项仅入内存、数据簇不可读且不提交到镜像，块写持久化落在 kernel fs/ATA 侧，非 cc 建文件标志缺失`

## 任务与结论

R11 目标：判定 CC2.CE 不落盘是哪一侧（cc 调用参数 vs 内核 fs/ATA 新建/写盘），
能修则最小修，打通后跑 cc→cc2→cc3 固定点。

**三组对照结果**（详见 `evidence/bug-T-2026-12-05-02.md`）：

- **C 新建**：shell `echo x > /TMP/P.TXT` —— 客人 `ls` 见新条目，但 `cat` 读不出；主机回读 missing。
- **A 覆写**：shell `echo abc > /BIN/HELLO.CE` —— 主机回读仍是原 312 B `CE01…`，覆写未生效。
- **B cc 产物**：`/bin/cc.ce /SRC/CC.C /BIN/CC2.CE` —— 编译到 image 205,231 B 后无 `OK ->`；CC2.CE/CC3.CE 均 missing。
- 读路径正常：注入的 `/SRC/CC.C` 132,695 B，客人读出 131,071 B / 27,457 tokens。

**排除 cc 侧**：cc `save_image` 首块 `mode=0` 截断、后续块 `mode=1` 追加；内核
`fs_write_raw_mode` 缺失即新建、存在即覆写/追加，调用契约一致。权限上 cc 继承 root，
`fs_perm_check` 放行。fcache 不拦截 legacy 写。

**定位**：缺陷在 kernel 块写持久化侧——客人态目录项只进内存，数据簇不可读，目录项/簇
均未提交到磁盘镜像；覆写同样不持久。两条待确认子路径：① `ata_write` 写命令/FLUSH
未被数据盘接受且错误被上层放过；② 脏块写回缓存未在镜像捕获前刷盘（关机 flush 缺失）。

## 处置

- 本刀不改内核源码：根因尚未在 kernel 侧打点确认，且触碰 `src/**` 需 `--strict` + 全量
  14 门，60 min 时间盒内不具备安全修复+复验条件。
- 已按 bug 登记草稿 **T-2026-12-05-02**（2 天 SLA）：观察现象、复现步骤、已排除方向、
  待确认清单、证据指针见 `evidence/bug-T-2026-12-05-02.md`。请主代理据此开单。
- 未跑构建/门禁/固定点复跑（无代码变更，口径豁免；宿主套件沿用 R10 的 80/53/27）。

## 证据

- `evidence/probe-screen.txt`、`evidence/probe2-screen.txt`（两轮客人屏幕 + 主机回读）
- `evidence/bug-T-2026-12-05-02.md`（bug 草稿与根因分析）

## 改动文件

- 源码：**无**。
- 产物：本目录证据文件（未提交源码；`tests/cc_conformance/results.md` 的时间戳残留不属于本刀，未 add）。

## 下一刀建议

1. 内核 owner 在 `ata_write`/`fat_write_cluster`/`fat_update_entry` 加打点，实测数据盘
   写状态（BSY/DRQ/ERR）与返回值是否被检查；确认关机/unmount 是否刷脏块到 IDE。
2. 打通“客人写文件 → 主机镜像可回读”后，重跑 cc→cc2→cc3，比对 cc2/cc3 大小 + md5 是否一致（B1 判据）。
3. 复测：新建 `/TMP/T.TXT` 客人 `cat` 可读、主机 `fat32_list` 回读尺寸/内容一致。

## 收工清理

- 已删本任务 stage 盘 `/tmp/catos_qemu_stage_r11_*`；本任务 QEMU 已回收；
  另一并发 GUI 门实例（catos-os 目录）未触碰。
- 未推送远程（本地提交可，22:00–06:00 禁推）。
