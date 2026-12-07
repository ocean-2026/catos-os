# R10 门禁裁决

## 1. 改动范围判定（门禁口径）

- 本刀改动文件：`kernel_v25/extapp/cc.c`、`tests/cc_conformance/gen_cases.py`、
  `tests/cc_conformance/results.md`，外加生成物 `cases/077..080`。
- **未动** `paging.h`、**未动** `src/**`。
- 按 R10 口径：只动 `extapp/cc.c` 与用例 → 跑 **宿主全套 + `ce` 门**；
  只有动了 `paging.h`/`src/**` 才跑全量 14 门。本刀不触发全量 14 门。

## 2. 门禁结果

| 门禁 | 结果 | 证据 |
|---|---|---|
| 宿主一致性套件（80 例） | **53 PASS / 27 FAIL**（R9 基线 76/49/27；新增 077–080 四例全 PASS） | `tests/cc_conformance/results.md` |
| `ce` 门（J8 N2/N4 + fsck 回归） | **GREEN**（gate_all 裁决 `GREEN ce`；fsck 10/10 PASS） | `ce.log`、`ce-j8/` |
| strict 链接布局 | **rc=0**（仅既存 arena-window 静态告警） | `../strict.rc`、`../strict.txt` |

- 门禁复用同一次构建：`--no-build`；跑前 `pgrep -af qemu-system-i386` 已确认
  无本任务残留实例（另一并发 GUI 门实例属其他目录，未触碰）。
- 本刀未跑全量 14 门（无 `paging.h`/`src/**` 改动，口径豁免），不冒充全绿。

## 3. 构建指纹（sha256，见 sha.txt）

- kernel.bin: `efbf9066b694bce58988b53472836df08a7679303ecd34bf757eba568074160d`
- kernel.pe : `682e9ebe8faeb8aa92e217690357d4a7d14ba76c3fc7122e1b947b9f3fc61b5b`
- catos.iso : `4ec7aedf3a764fbab4e6bd52dfc8d6daf5e5c3dd04764240353b7a148fa0bbf1`
