# 刀2 bitfield 批次 — 逐例 verdict diff（刀1 基线 71/9 → 本批 75/5）

| 用例 | 类别 | 刀1 | 本批 | 镜像 B | 状态 |
|---|---|---|---|---|---|
| `001-arith-add.c` | - | PASS | PASS | 119 | — |
| `002-arith-sub.c` | - | PASS | PASS | 103 | — |
| `003-arith-mul.c` | - | PASS | PASS | 102 | — |
| `004-arith-div.c` | - | PASS | PASS | 104 | — |
| `005-arith-mod.c` | - | PASS | PASS | 106 | — |
| `006-arith-char-promote.c` | - | PASS | PASS | 102 | — |
| `007-arith-unsigned.c` | - | PASS | PASS | 103 | — |
| `008-bit-and.c` | - | PASS | PASS | 101 | — |
| `009-bit-or.c` | - | PASS | PASS | 101 | — |
| `010-bit-xor.c` | - | PASS | PASS | 101 | — |
| `011-shl.c` | - | PASS | PASS | 85 | — |
| `012-cmp-eq.c` | - | PASS | PASS | 107 | — |
| `013-ternary.c` | - | PASS | PASS | 136 | — |
| `014-logical-and.c` | - | PASS | PASS | 123 | — |
| `015-long-type.c` | - | PASS | PASS | 74 | — |
| `016-long-long.c` | - | FAIL | FAIL | 0 | 仍 FAIL |
| `017-unsigned-long-long.c` | - | FAIL | FAIL | 0 | 仍 FAIL |
| `018-long-arith.c` | - | PASS | PASS | 101 | — |
| `019-int64-typedef.c` | - | PASS | PASS | 165 | — |
| `020-union-decl.c` | - | PASS | PASS | 56 | — |
| `021-union-var.c` | - | PASS | PASS | 78 | — |
| `022-union-typedef.c` | - | PASS | PASS | 56 | — |
| `023-union-global.c` | - | PASS | PASS | 80 | — |
| `024-bitfield-int.c` | - | FAIL | PASS | 56 | FAIL→PASS |
| `025-bitfield-var.c` | - | FAIL | PASS | 59 | FAIL→PASS |
| `026-bitfield-assign.c` | - | FAIL | PASS | 78 | FAIL→PASS |
| `027-bitfield-mixed.c` | - | FAIL | PASS | 56 | FAIL→PASS |
| `028-fptr-decl.c` | - | PASS | PASS | 98 | — |
| `029-fptr-call.c` | - | PASS | PASS | 136 | — |
| `030-fptr-assign.c` | - | PASS | PASS | 116 | — |
| `031-fptr-typedef.c` | - | PASS | PASS | 56 | — |
| `032-fptr-array.c` | - | PASS | PASS | 56 | — |
| `033-va-list.c` | - | PASS | PASS | 116 | — |
| `034-ellipsis-param.c` | - | FAIL | FAIL | 0 | 仍 FAIL |
| `035-va-start.c` | - | FAIL | FAIL | 0 | 仍 FAIL |
| `036-va-arg.c` | - | FAIL | FAIL | 0 | 仍 FAIL |
| `037-brace-global-array.c` | - | PASS | PASS | 91 | — |
| `038-brace-local-array.c` | - | PASS | PASS | 121 | — |
| `039-brace-array-four.c` | - | PASS | PASS | 91 | — |
| `040-brace-scalar.c` | - | PASS | PASS | 74 | — |
| `041-brace-nested-2d.c` | - | PASS | PASS | 153 | — |
| `042-brace-string.c` | - | PASS | PASS | 86 | — |
| `043-global-scalar-init.c` | - | PASS | PASS | 62 | — |
| `044-brace-zero.c` | - | PASS | PASS | 121 | — |
| `045-array-2d-decl.c` | - | PASS | PASS | 56 | — |
| `046-array-2d-index.c` | - | PASS | PASS | 93 | — |
| `047-array-2d-param.c` | - | PASS | PASS | 134 | — |
| `048-array-3d.c` | - | PASS | PASS | 110 | — |
| `049-array-pass.c` | - | PASS | PASS | 221 | — |
| `050-array-index.c` | - | PASS | PASS | 184 | — |
| `051-array-to-pointer.c` | - | PASS | PASS | 130 | — |
| `052-array-sizeof.c` | - | PASS | PASS | 56 | — |
| `053-const-local.c` | - | PASS | PASS | 74 | — |
| `054-const-global.c` | - | PASS | PASS | 62 | — |
| `055-const-pointer.c` | - | PASS | PASS | 56 | — |
| `056-const-mutation.c` | - | PASS | PASS | 0 | — |
| `057-include-float.c` | - | PASS | PASS | 146 | — |
| `058-include-iso646.c` | - | PASS | PASS | 123 | — |
| `059-include-limits.c` | - | PASS | PASS | 100 | — |
| `060-include-stdalign.c` | - | PASS | PASS | 74 | — |
| `061-include-stdarg.c` | - | PASS | PASS | 56 | — |
| `062-include-stdbool.c` | - | PASS | PASS | 75 | — |
| `063-include-stddef.c` | - | PASS | PASS | 78 | — |
| `064-include-stdint.c` | - | PASS | PASS | 110 | — |
| `065-include-stdnoreturn.c` | - | PASS | PASS | 74 | — |
| `066-unsigned-char-load.c` | - | PASS | PASS | 93 | — |
| `067-signed-char-load.c` | - | PASS | PASS | 95 | — |
| `068-int-widths.c` | - | PASS | PASS | 157 | — |
| `069-array-2d-write.c` | - | PASS | PASS | 164 | — |
| `070-fptr-indirect-call.c` | - | PASS | PASS | 154 | — |
| `071-unsigned-char-const.c` | - | PASS | PASS | 103 | — |
| `072-ptr-array-strinit.c` | - | PASS | PASS | 213 | — |
| `073-string-array-index.c` | - | PASS | PASS | 147 | — |
| `074-paren-deref-inc.c` | - | PASS | PASS | 123 | — |
| `075-paren-deref-assign.c` | - | PASS | PASS | 109 | — |
| `076-paren-deref-compound.c` | - | PASS | PASS | 123 | — |
| `077-macro-trail-comment.c` | - | PASS | PASS | 112 | — |
| `078-arith-avg-div.c` | - | PASS | PASS | 113 | — |
| `079-arith-div-neg.c` | - | PASS | PASS | 70 | — |
| `080-arith-mod-neg.c` | - | PASS | PASS | 72 | — |

**PASS→FAIL 回退**: 0 例 — 无回退
**仍 FAIL（5 例）**: 016-long-long.c, 017-unsigned-long-long.c, 034-ellipsis-param.c, 035-va-start.c, 036-va-arg.c
