# R36 C 段 15 门 GREEN + install-boot 第 16 门 RED（2026-12-13，`p58/1212`）

> 结论：C 段主门禁 **15/15 GREEN**，`--finalize` `RESULT=GREEN`；pool `9a1ce664` 由 PROVISIONAL 满足转正条件。install-boot 第 16 门 **RED（stepA）**，单列不计入 15/15，登记主线排查安装/引导链，不掩盖。

## 一、载荷事实链

- 目录：`artifacts/gate/20261213-r36-c2/`
- `ISO_BLOB_SHA256=1f7e3de2e5a6e8aa…88d89f8ce`，kernel.bin 1,924,216 B，catos.iso 12,691,456 B；`verify_iso_payload.py` **RESULT=MATCH**。
- 构建可复现：重跑 `build.sh iso` 产出 kernel.bin sha256 与 `sha.txt` 首行一致（`1f7e3de2…`），已补 `build.log`（581 行）。

## 二、15 门结果（分片累积，同一 `--out`）

| 隙 | 门 | 结果 |
|---|---|---|
| 1 | ce | GREEN 11/11；fsck `second-pass-is-later` PASS（uptime 24390→43570ms） |
| 2 | e3、locktest | GREEN；e3 badptr/conc 2/2；locktest 5 条 LK: 全 PASS |
| 3 | vprobe | GREEN 10/10 |
| 4 | drag、dedup、kinds | GREEN 3/3 |
| 5 | pixel | GREEN 9/9（dark/dots/dots-hc/dots-term/tbar-keys/dlg/corner/st-grow/im-grow/br-grow），0 FAIL |
| 6 | stack-stack、stack-region | GREEN |
| 7 | stack-flip、stack-ztwo | GREEN |
| 8 | stack-window、stack-menu | GREEN（WINDOW_INK / MENU_SEL_ROW=GREEN，余组 SKIP；无 #PF/ERROR/eip/cr2 签名） |
| 9 | link | GREEN；`_bss_end 0x01a2dbe8 < arena [0x02000000,0x02800000)`，layout OK |

- `--finalize`：`logs verified = 15/15`，`log content = OK`，`pixel groups = all groups PASS`，`work tree = CLEAN`，**RESULT = GREEN**。
- 旧目录 `20261213-r36-c-stale`（载荷 `bfdc029c…`）绿证不计入本轮。

## 三、install-boot 第 16 门（单列，RED）

- 命令：`gate_install_boot.sh --no-build --out …/install-boot`；两次复现一致。
- 判据：stepA `IB:boot=iso-grub` 命中后，向导/install 未推进；串口停在 `[btime] 10ms K3 intr+tasks+sti`，未到 `IB:install-stage1 ok`，`FAIL rc=3`，`install-boot = RED`。
- 归类：安装/内核引导链问题，非 cc 编译器/池路径；不计入 15/15，留主线排雷。
- 产物：`install-boot/install-boot.log`、`stepA-install.log`、`install-boot-retry/` 同签名。

## 四、白名单连带债（续 R35）

- R35 已回补 allocprobe/heaptest（`952b45fc`）；本轮 C 段复核发现 `hw.ce` 同样被瘦身白名单移出，fsck uptime 时间戳取不到致 ce N5 误红；回补 hw（752 B，commit `363d4d7d`）后 ce 转绿。
- 待主线复核：门禁依赖探针是否应常驻 `apps.list` 白名单。

## 五、推送

- `18347666..267c0429` 普通推 `p58/1212`（含 pool `9a1ce664`）；远端 tip `267c0429`；未碰 main、未强推、askpass 用完即删、输出脱敏。

## 六、下一步刀序（C 主门已绿，待启动）

va_arg（035/036，真取参禁占位 0，历史 +749）→ fptr 链尾四段（实测替换 +911 上界）→ sizeof（252/253/257，≈+426）→ typedef 数组（149，先 scratch 实测 Δ）。每刀一提交、Δ 实测回填、四门 + 客态固定点 CC2==CC3 + 差分缺一不可；落完余量 ≥400（现有 code slack 8,618 B，单刀上限 8,218 B）。
