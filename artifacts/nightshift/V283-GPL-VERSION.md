# v2.83 版本号与 GRUB 窄例外交付

- 时间：2026-12-03 13:33 Asia/Shanghai
- 决策：用户批准**仅引导层**的 GPL 例外；`CATOS_VERSION` 升 `2.83`
- 提交：`899448b feat(v2.83): GRUB 窄例外交付与版本号切换`

## 1. 改了什么

| 文件 | 改动 |
|---|---|
| `kernel_v25/include/catos_version.h` | `CATOS_VERSION` `2.82` → `2.83` |
| `kernel_v25/src/lang.c` | 命令列表标题改用 `CATOS_VERSION` 宏，消除硬编码 `v2.82` |
| `tests/theme_sync_probe.py` | 版本探针改查 `v2.83` |
| `legal/GRUB-GPLv3-NOTICE.txt` | 版权、GPLv3、无担保、独立程序说明 |
| `legal/GRUB-SOURCE-OFFER.txt` | SG2D 2.06s4 / GRUB 2.06 源码 URL、模板 SHA-256、Issues 索取通道 |
| `legal/GPL-3.0.txt` | GPLv3 全文 |
| `kernel_v25/build/patch_work_iso.py` | 把三件许可文件写进 ISO 根目录；缺失/空文件/根目录溢出直接构建失败 |
| `AGENTS.md`、`09-conventions.md`、`11-roadmap.md`、决策记录、总表 | 记录窄例外边界与 v2.83 版本 |

## 2. 模板事实

- 模板：`kernel_v25/build/catos_work.iso`
- SHA-256：`b73dfc2446d1c39ecd314f69b1dd4d7556f86eba6eb008abc09d4c2d19aa4c66`
- 版本：**Super Grub2 Disk 2.06s4**（`/boot/grub/sgd/version.cfg`），内含 GNU GRUB 2.06
- 模板内已有 `/boot/grub/sgd/COPYING`、`AUTHORS`，未删除

## 3. ISO 验证

- 文件：`kernel_v25/catos.iso`
- 大小：12,455,936 B
- SHA-256：`5b47d13e4e7635b6f173709eb4ecd4d6836f48b8f35b1aa159ca49fee13ac9d1`
- 根目录：
  - `kernel.bin;1` LBA 5237，1,689,080 B
  - `GRUB-GPLv3-NOTICE.TXT;1` LBA 6062，1,291 B
  - `GRUB-SOURCE-OFFER.TXT;1` LBA 6063，1,657 B
  - `GPL-3.0.TXT;1` LBA 6064，35,147 B
- 载荷校验：`ISO_BLOB_SHA256=f0a0bd15a23128310242100bdc237ceb00621130916e9a0b91106e076ae055a7`，`RESULT=MATCH`
- 版本字符串：`Version : CatOS v2.83`、`CatOS v2.83 (five-pillar kernel)`、`CatOS i386 v2.83`

## 4. 门禁

- 目录：`artifacts/gate/20261203-131652/`
- `SUMMARY.txt`：`logs verified = 14/14`，`RESULT = GREEN`
- booted payload：`f0a0bd15…`
- 14 门：`ce e3 vprobe pixel drag dedup kinds stack-stack stack-region stack-flip stack-ztwo stack-window stack-menu link`
- `ce` 子门同时包含 J8 A16 坏 PE 负例，A16 通过

## 5. 边界

- 根目录 `D:\CatOs\catos-v2.82.iso` 未移动、未改名、未删除。
- 本报告只证明 VM 内 `kernel_v25/catos.iso` 已按 v2.83 构建并通过 14 门；尚未把 `catos-v2.83.iso` 复制到 `D:\CatOs` 根目录。
- GPL 例外不扩展到任何其他组件；内核、CE、GUI 仍按原红线。
