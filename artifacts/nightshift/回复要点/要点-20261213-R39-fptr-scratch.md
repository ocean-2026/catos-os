# R39 fptr 四段要点（2026-12-13 22:5x，①②③④ 宿主绿，B 固定点绿，C 段待补）

## 一句话
①②③ 成员/箭头 fptr 调用+重赋值宿主转 42；④ d44 双指针下标留档；客态 B/C 门待 QEMU 隙，未判 PASS。

## 分段 native32 rc（gcc 对照）
- ① d22=**42**、d49=**42**（成员 fptr 调用）
- ② d50=**42**（`b.fp=add; b.fp=mul;` 重赋值，复用既有成员存值路径）
- ③ d51=**42**（`bp->fp(...)` 箭头调用）
- ④ d44=**42**（`(*pp)[1]=8` 尾随下标已接线）
- 差分 72 yes / 0 NO；d48/d59/d62/d65 零回归。

## 改动
- A 声明符：`parse_struct_def` 识别 `int (*fp)(int,int)`，吞 `*`/名/`)`，按深度跳形参表，登记 4-B 指针槽。
- B 尾调用：`gen_postfix` lookahead 确认 `(.m|->m) (`；走成员链到槽地址，**edx 跨实参保存**，push_args 后弹回→取 fptr→`call eax`，清实参。

## 踩坑（勿重推）
- 栈保存槽地址版 rc=139 段错误（栈槽/实参偏移配平错）；edx 寄存器版才 42。push_args clobber eax/ecx，edx 空闲。
- 尾调用判断须先 lookahead，不能放 gen_lvalue 之后（cur=DOT 漏判）。

## 码量 / 预算
- 基线 133,150/89,477；d44 落地后 code **135,060** Δcode **+574**（对 R39 落地版），data 89,551 Δdata +11；固定点 PASS md5 `d24b3789…`、sha256 `c41ee330…8825c26`；code 余 **4,204 B**。sizeof ≈426、typedef 250–450 预留。

## 宿主门（绿）
固定点 CC2==CC3；repro P1–P9 GREEN（P3 自复现）；conformance 285/15 零新增 FAIL；layout strict OK；035 rc=1、036 rc=2 未变。

## 客态固定点（B 绿，三件齐）
- judge rc=0 PASS；CC2==CC3 sha256 `0a3808bda2b306b7ec415d6b60a8f4a73f99ed5c978b59c0665f77177b511406`（size 224,050）；payload MATCH `976fa572b894074bb133e704c5b15d7672bfa83638a007f980878b5b22402d8c`。
- 客态两阶段 exit(0)，code 134,486/data 89,540/image 224,050；产物 `artifacts/cc-bootstrap/20261213-r39-guest/`。仅判固定点 PASS，B5 不写 PASS。

## 待办（下隙）
- C 15 门 + 红线 ENV-NOTRUN：ce/e3/vprobe、pixel/drag/dedup/kinds/stack-*/link、install-boot、allocprobe/heaptest 4/4、029/030/070、pa3/pb7 复跑。
- ④ d44 已落地并客态复判绿：差分 **72 yes / 0 NO**；d44 rc=42（gcc 42）。code 135,060 Δcode +574，data 89,551；code 余 4,204 B。客态三件：judge rc=0、CC2==CC3 sha256 `c41ee330…8825c26`、payload MATCH `2d817b61…76bab12`。宿主原始件 `20261213-r39-d44/host-fixedpoint.txt`，客态产物 `20261213-r39-d44-guest/`。
- 下一刀：sizeof 超 +600 停线已整刀回退（全变体 Δcode +1,089 / 瘦变体 +970，均超）；主树 135,060 未改。复盘先拆段量 Δ，最便宜候选仅落 257（double/float 类型关键字）。其后 typedef 数组（250–450，留 800 B）→ 剩 4 红头。
