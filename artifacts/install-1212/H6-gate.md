# H6 门禁收口（二）：e3 / vprobe 分片 + finalize —— 状态：PARTIAL RED（6/15，未凑绿）

时间：2026-12-12 22:56→23:22（本地，未 push / 未合 main）
工作树：`feat/shell-1212b`；payload sha256 `f5b3bb57ab202ebfd81d74dfaca3ae87e263b90f660124a537747cc0d1a6a349`（H5 基线，--no-build）。

## 一、本片跑出的门（当前 payload 日志）

| 门 | 结果 | 证据 |
|---|---|---|
| e3 | **GREEN**（本片 rc=0；badptr/conc verdict PASS） | `artifacts/gate/H6-e3-2259/e3.log` |
| vprobe | **GREEN**（10 例 PASS：fr/cat/hw/str/strcpy/wr/fw/pw…） | `artifacts/gate/H6-vprobe-2305/vprobe.log` |
| link | **GREEN**（layout OK，arena `[0x02000000,0x02800000)`，`_bss_end=0x01a2dca8`） | `artifacts/gate/H6-link-2319/link.log` |
| locktest | **GREEN**（LK mutex/reentry/wq-one/wq-all/isr 五条 PASS） | `artifacts/gate/H6-locktest-2320/locktest.log` |

> e3/vprobe 自带 `reach_text_shell`（Esc+Enter 退向导），在 H2 wizard-first 判据下仍正常到 shell，
> 与 H5 结论一致：卡点在缺退出序列的 ce/pixel 桩，不在 e3/vprobe 路径。

## 二、finalize 实测（`artifacts/gate/H6-finalize-2316/SUMMARY.txt`）

```
logs verified   = 6/15
log content     = pixel:dark pixel:dots pixel:dots-hc pixel:dots-term pixel:tbar-keys
pixel groups    = RED（点名见 logcontent）
install-boot    = NOT_RUN
RESULT = RED: missing:drag missing:dedup missing:kinds
       missing:stack-stack missing:stack-region missing:stack-flip
       missing:stack-ztwo missing:stack-window missing:stack-menu
       missing-log(6/15) logcontent:[pixel 5 组]
```

- 6 份当前 payload 日志：ce / e3 / vprobe / pixel / link / locktest。
- 9 门**未在当前 payload 上复跑**（drag/dedup/kinds/stack×6），记 MISSING / NOT_RUN，不计通过。
- ce：A11 SETUP-FAIL（见 H5-gate.md），本门 RED；logcheck 内容扫描未点名 ce，但事实以 H5 记录为准。
- pixel：5 组 RED（dark/dots/dots-hc/dots-term/tbar-keys），dlg/corner/st-grow/im-grow/br-grow PASS。

## 三、install-boot 第 16 门：NOT_RUN

- 本轮 H6 窗口未实跑 stepA→B→C；状态 **NOT_RUN**，不混入 15 门计数。
- 运行方式、三段判据、反例自测见 `artifacts/install-1212/install-boot-run.md`。
- 下轮按该文档手工驱动一次，结果回填本文件与 SUMMARY 的 `install-boot =` 行。

## 四、NOT DONE / 下轮接续

- [ ] ce 桩退出序列补齐后复跑 A11/A16/N5。
- [ ] pixel 11 组复跑，区分「向导未退」与 H3/H4 surface/clip 回归。
- [ ] 9 门（drag/dedup/kinds/stack×6）在当前 payload 上分片复跑，使 finalize 日志份数补齐。
- [ ] install-boot 手工驱动一轮；全绿连续两轮后再议并入总数。
- 本轮未出交付 ISO；未 push、未合 main、未同步 D:\CatOs；无残留 guest。
