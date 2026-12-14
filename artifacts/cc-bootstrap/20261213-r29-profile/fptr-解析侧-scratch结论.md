# R29 fptr 解析侧最小补丁 scratch 量 Δ（2026-12-13，宿主链；不落主干、不 commit 半成品）

## 做法

scratch 副本 `cc_scratch.c`（`/tmp/r29fptr/`，transient）在 `parse_struct_def` 成员循环里，`parse_type` 之后识别当前 `(`，按 `(*name)(params)` 解析：吞 `*`、取成员名、吞 `)`、按括号深度跳过形参表，置 `mptr=1 / msz=4`，对齐 `parse_fptr_local` 的签名登记骨架。**未**补成员链间接调用/重赋值 codegen（留给第二刀）。

## 实测（cc_host 编 committed cc.c 对照）

| 量 | 基线 | 解析侧 scratch | Δ |
|---|---:|---:|---:|
| code | 130,437 | 130,437 | **0 B** |
| data | 89,313 | 89,313 | 0 B |
| image | 219,774 | 219,774 | 0 B（md5 `5759f710…` 一致） |

> 注：样本 cc.c 自身不触发新分支，增量落在既有发射序列内；Δ≈0 为解析登记侧读数，不含调用链。

## 探针推进（d22-struct-fptr-member）

- 基线：`cc: member name expected [token: punct (]`（卡在成员声明符）。
- 解析侧 scratch：推进到 `cc: line 6: expected ) [token: punct (]`——`b.fp(1,2)` 调用链位置。说明**声明符解析已打通**，剩余失败在成员链 codegen（间接调用 `push_args → call eax → 清栈`、fptr 重赋值载入/存值），与起手式第二步一致。

## 结论：池子到位后能否一次落 / 需要多少字节

- **不能一次落**。解析侧登记近零成本（Δ≈0），但探针 d22/d44/d49/d50/d51 转绿还缺成员链调用/重赋值 codegen；该部分是 R25 全包 **+911 B** 的主体，未单独量 Δ。
- **建议分两刀**：
  1. **解析登记刀**：成员 `(*name)(params)` 声明符解析 + 签名/元数据登记（scratch 已验证解析推进，Δ≈0 B）；
  2. **调用/重赋值链刀**：gen_lvalue 成员链尾间接调用 + fptr 重赋值路径；落地前 scratch 单独量 Δ，**Δ ≤（新余−400）才整刀落**；全包上界参考 R25 +911 B，当前 235 B 单刀上限内不可落。
- **回归门槛**：d22/d44/d49/d50/d51 转 42；d48/d59/d62/d65 零回归；conformance 双跑不回退；固定点 CC2==CC3；repro P1–P9 GREEN；红线 139/0/5、pa3/pb7 不变。
- **已否决勿重推**：unary `*` 无条件字节加载（回归 d48/d59/d62/d65）。
