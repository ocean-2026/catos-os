# R39 fptr 四段要点（2026-12-13 22:2x，宿主绿，客态待 QEMU）

## 一句话
①②③ 成员/箭头 fptr 调用+重赋值宿主转 42；④ d44 双指针下标留档；客态 B/C 门待 QEMU 隙，未判 PASS。

## 分段 native32 rc（gcc 对照）
- ① d22=**42**、d49=**42**（成员 fptr 调用）
- ② d50=**42**（`b.fp=add; b.fp=mul;` 重赋值，复用既有成员存值路径）
- ③ d51=**42**（`bp->fp(...)` 箭头调用）
- ④ d44=**rc=1**（`(*pp)[1]` 尾随下标未接线，下一轮）
- 差分 71 yes / 1 NO（仅 d44）；d48/d59/d62/d65 零回归。

## 改动
- A 声明符：`parse_struct_def` 识别 `int (*fp)(int,int)`，吞 `*`/名/`)`，按深度跳形参表，登记 4-B 指针槽。
- B 尾调用：`gen_postfix` lookahead 确认 `(.m|->m) (`；走成员链到槽地址，**edx 跨实参保存**，push_args 后弹回→取 fptr→`call eax`，清实参。

## 踩坑（勿重推）
- 栈保存槽地址版 rc=139 段错误（栈槽/实参偏移配平错）；edx 寄存器版才 42。push_args clobber eax/ecx，edx 空闲。
- 尾调用判断须先 lookahead，不能放 gen_lvalue 之后（cur=DOT 漏判）。

## 码量 / 预算
- 基线 133,150/89,477；落地 code **134,486** Δcode **+1,336**，data 89,540 Δdata +63；固定点 PASS md5 `90a05062…`；code 余 **4,778 B**（≥400）；<3,000 闸。sizeof ≈426、typedef 250–450 预留。

## 宿主门（绿）
固定点 CC2==CC3；repro P1–P9 GREEN（P3 自复现）；conformance 285/15 零新增 FAIL；layout strict OK；035 rc=1、036 rc=2 未变。

## 客态固定点（B 绿，三件齐）
- judge rc=0 PASS；CC2==CC3 sha256 `0a3808bda2b306b7ec415d6b60a8f4a73f99ed5c978b59c0665f77177b511406`（size 224,050）；payload MATCH `976fa572b894074bb133e704c5b15d7672bfa83638a007f980878b5b22402d8c`。
- 客态两阶段 exit(0)，code 134,486/data 89,540/image 224,050；产物 `artifacts/cc-bootstrap/20261213-r39-guest/`。仅判固定点 PASS，B5 不写 PASS。

## 待办（下隙）
- C 15 门 + 红线 ENV-NOTRUN：ce/e3/vprobe、pixel/drag/dedup/kinds/stack-*/link、install-boot、allocprobe/heaptest 4/4、029/030/070、pa3/pb7 复跑。
- ④ d44：解引用块把未消费 `[i]` 交还 LSB 下标链（参考 d19），单独一刀单独 commit，目标差分 71→72 yes。
- 纪律：单隙 ≤15 min 跑完即 RELEASED；22:00–06:00 只本地 commit 不推；未碰 float 057、main。
