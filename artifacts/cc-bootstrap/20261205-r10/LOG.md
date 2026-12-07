# R10 — cc 自举线第六刀（宏注释词法错位修复）

- 时间：2026-12-05（Asia/Shanghai）；时间盒 90 min；收工 14:38 +08。
- Worktree：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap`。
- 基线：R9 提交 `628ef35`；R10 改动见下，未推送（22:00–06:00 禁推，本地提交可）。

## 一行裁决

`cc2==cc3 否 | cc2 MISSING | cc3 MISSING | 门禁 ce 1/1 GREEN（宿主套件另计） | strict N/A（未动内核，rc=0） | 宿主探针 parsed-to-completion（越过 1912）；客人卡在 save_image 落盘 | 套件 80/53/27 | 下一卡点：⑥ 客盘 FAT 新建文件写入，CC2.CE 未落盘`

## 本刀改了什么

### `kernel_v25/extapp/cc.c`
1. **宏体注释剥离（核心修复）**：`#define` 拷贝宏体后、存入替换体前，剥离尾部块注释
   与行注释并裁掉尾部空白；修复注释文本被带入展开、在使用点合并成错位注释导致的
   词法偏移（R9 的 `expression expected [/]` 实为闭合 `*/` 被误切，非除法缺口）。
2. **池扩容**：`REL_MAX`、`CALLMAX` 1024 → **1536**（越过调用/重定位池卡点；
   两池共 +8,192 B，预算 slack 49,376 → 41,184 B，仍 ≥16 KiB）。
3. 同步更新枚举内九项预算注释表；移除 R10 临时宿主调试插桩（词法配对打点、
   postfix DBG dump、`/tmp/cc_pp.c` 导出、stdio 头、call/sym/rel 计数打点）。
   R9 已提交的 `data g_dlen/g_data_cap` 失败打点保留。

### `tests/cc_conformance/gen_cases.py`（落盘唯一入口，`cases/` 为生成物）
新增 4 例，宿主套件全 PASS：
- `077-macro-trail-comment.c`：宏替换体尾部块注释不随展开带入（本刀复现用例）。
- `078-arith-avg-div.c`：`(a+b)/2` 复合表达式除法。
- `079-arith-div-neg.c`：负数除法 `-17/5`（截断向零）。
- `080-arith-mod-neg.c`：负数取模 `-17 % 5`。

## 验证记录

- 宿主 `cc_host` 重建 rc=0；`cc_self_probe.sh` **probe_rc=0**，VERDICT:
  parsed the source to completion；产物 image 205,231 B。
- 一致性套件：**80 例 / 53 PASS / 27 FAIL**（R9 76/49/27；新增 4 例全 PASS，
  未把已通过用例改坏）。
- 单次构建 catos.iso；`check_link_layout.py --strict` **rc=0**。
- 门禁口径：未动 `paging.h`/`src/**`，仅跑 **宿主全套 + `ce` 门**；ce 门 GREEN，
  fsck 回归 10/10 PASS。未冒充全量 14 门。
- 自举复跑两次（stage-wait 14 / 20，第二次 `--keep-stage`）：stage1 解析到完成、
  image 组装成功，但 `save_image` 未把 CC2.CE 落盘；stage2 命令未被接收。
  详见 `evidence/blocker.md`、`stage/bootstrap-screen.txt`。

## 证据目录

- `evidence/self-probe.txt`、`evidence/strict.rc`、`evidence/strict.txt`
- `evidence/budget.md`（九项预算 / 池用量 / VMA）
- `evidence/blocker.md`（根因 + 下一卡点归类）
- `evidence/gate/status.md`、`evidence/gate/ce.log`、`evidence/gate/ce-j8/`、`evidence/gate/sha.txt`
- `stage/bootstrap-screen.txt`（两阶段客人屏幕留档）

## 下一刀建议

1. 定位客人 `api->file_write` 新建文件路径：对比“覆写预置 .ce”与“在 BIN 下新建
   CC2.CE”的目录条目/簇链处理，确认是否在建目录条目或首块写盘时挂起。
2. 落盘打通后重跑 cc→cc2→cc3，比对 cc2/cc3 大小与 md5 是否字节级一致。
3. 关注 `SYM_MAX 1024`（实测 898，余量 126）：再撞 `too many symbols` 时评估预算。

## 收工清理

- 已删本任务保留 stage 盘 `/tmp/catos_qemu_stage_fzjr0nz1`；
  本任务 QEMU 实例已由驱动回收；另一并发 GUI 门实例（catos-os 目录）未触碰。
- 提交仅 add 自有路径；`artifacts/gui-p3a/dmg-evidence.txt` 非本任务产出，未 add/改/删。
