# T-2026-12-07-02 收口：ot_regress 随 ISO 漂移（截图抓屏 + 新旧脚本对照）

- 时间：2026-12-07 19:07–19:20（QEMU 窗口 `closeout-1207`，两次持有：11 min + 4 min）
- 被测：`main@3cb54cf`（内核代码 = `9794b8f`），交付 ISO `catos-v2.83.iso` sha256 `052b0815…`，payload `61785292…`（`verify_iso_payload = MATCH`）
- 脚本：`tests/ot_regress.py`（blob `ace0b89`，与 `t04-03-p1a` 上的同名文件**逐字节相同**，`git hash-object` 实测）

## 1. 复跑结果：17/17 ALL PASS

`artifacts/ot-1207/main/run-main.log`（QEMU 窗口内原始输出）+ `artifacts/ot-1207/main/result.json`（每项 `screen` 原文、ppm 大小）+ `artifacts/ot-1207/main/screens/*.png|txt`（17 帧逐项截图与屏幕原文）。

```
PASS help-lists-cat / help-lists-rm / help-lists-cp / help-lists-mv
PASS help-scrollback / format-ok / cat-shows-chart / cat-no-deny
PASS mv-done / rm-done / ot-banner / ot-help-suite / ot-help-no-dupes
PASS ot-exit / adofai-menu / adofai-exit / no-faults
ALL PASS
```

即：**同一个新 ISO 上用现行脚本 0 红**，`T-06-10/-11` 时代那 11 项红不再复现。

## 2. 对照实验：老脚本（`23c311a`）跑同一 ISO

老脚本从 git 取回（`git cat-file -p 23c311a > tests/.ot_old_23c311a.py`，运行后删除，未入库），对**同一**交付 ISO 复跑：

```
FAIL help-lists-cat / help-lists-rm / help-lists-cp / help-lists-mv
FAIL cat-shows-chart
PASS format-ok / cat-no-deny / mv-done / rm-done / ot-banner / ot-help-suite
PASS ot-help-no-dupes / ot-exit / adofai-menu / adofai-exit / no-faults
rc=1（11 PASS / 5 FAIL；老版只有 16 项，无 help-scrollback）
```

原始输出：`artifacts/ot-1207/window-b.log` 第 3–21 行。

## 3. 判定（二选一）

**主因 = 内核/ISO 侧（旧交付 ISO 落后于 P1-a）；另有 5 条属脚本陈旧期望。**

把历史 11 条红按"换什么能转绿"拆开：

| 红项 | 归属 | 证据 |
|---|---|---|
| help-lists-cat / rm / cp / mv | **脚本侧（陈旧期望）** | 老脚本 `23c311a` 第 71–74 行断言 `"cat FILE"`/`"rm FILE"`/`"cp SRC DST"`/`"mv SRC DST"` 出现在 `help` 屏；v2.63 去 pager 后 `help` 只留末 25 行、v2.68 `cat` 退休（改提示 `edit -c`），这四条在任何内核上都必红。新脚本改为裸执行断言 `rm: missing operand` 等（`tests/ot_regress.py:133-141`）+ `help-scrollback`（`:161`）。老脚本换新 ISO 仍红 ⇒ 与内核无关 |
| cat-shows-chart | **脚本侧（陈旧期望）** | 老脚本 `23c311a` 第 99 行找 `angle`/`bpm`；新脚本 `tests/ot_regress.py:196` 找 `tile`。老脚本换新 ISO 仍红 ⇒ 与内核无关 |
| ot-banner / ot-help-suite / ot-exit / adofai-menu / adofai-exit / no-faults | **内核/ISO 侧** | 老脚本在新 ISO 上这 6 条全 PASS；历史 6/17 时它们红。**同一脚本、只换 ISO 即转绿** ⇒ 差异只能来自 ISO 里的内核。旧交付 ISO payload `a42ba264…` 早于 P1-a（`t04-03-p1a@001146e`，payload `446bc0df…`），其 `.bss` 越界特征 `0x0217ba38 > 0x02000000`（`artifacts/gate/P1A-20261207/`）；新 ISO `_bss_end = 0x019e9858`（`artifacts/gate/MERGE2-20261207-184016/build.log:602`）。红项集合正好是文本整片被踩坏时才会红的那些（`ot-banner`/`ot-help-suite` 找 `OCEAN`/`sft`/`cedbg`，`adofai-*` 找 `ADOFAI`/`catos:/`） |

结论：**不是"文案陈旧"单一原因，也不是"内核新回归"** —— 旧交付 ISO 早于 P1-a 是主因，脚本侧另有 5 条过期期望；两者都已在 main 上消失（新 ISO + 现行脚本 17/17）。

## 4. 缺什么（如实）

- **旧交付 ISO（`16a3a106…` / payload `a42ba264…`）已不在盘上**：本轮刷新根目录交付件时被覆盖，且当时未按惯例归档到 `artifacts/delivery/prev/`。因此**无法对旧 ISO 直接复跑**，上述 6 条只能由"同脚本换 ISO"对照 + `.bss` 因果链推断，拿不到旧 ISO 上的逐条屏幕原文。
- 已把"交付件换版必须 archive prev + 记录 sha"登记为流程缺陷 `T-2026-12-07-05`（截止 2026-12-09）。

## 5. 处置

- `T-2026-12-07-02`：**关闭**（判据落地：同一 ISO 上 17/17、逐项屏幕原文入库；脚本侧 5 条已随 `ace0b89` 修正）。
- 遗留观察（非本轮判据）：`result.json` 里屏幕文本对 CJK 仍显示 `?`（`gfx24` 默认下 text dump 的既有降级），不影响 ASCII 断言；若将来断言含中文，需先切 text 后端并接受同一降级。
