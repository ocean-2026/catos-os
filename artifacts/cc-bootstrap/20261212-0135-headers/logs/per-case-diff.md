# 刀1 headers 批次 — 逐例 verdict diff（R18 基线 67/13 → 本批 71/9）

判定口径：编译级。PASS = cc 退出 0 且产出非空镜像；FAIL = 退出非零/无镜像/空镜像。运行时值与布局不在本窗校验。

| 用例 | 类别 | 基线 | 本批 | 镜像 B | 状态 |
|---|---|---|---|---|---|
| `001-arith-add.c` | arith-promotion | PASS | PASS | 119 | — |
| `002-arith-sub.c` | arith-promotion | PASS | PASS | 103 | — |
| `003-arith-mul.c` | arith-promotion | PASS | PASS | 102 | — |
| `004-arith-div.c` | arith-promotion | PASS | PASS | 104 | — |
| `005-arith-mod.c` | arith-promotion | PASS | PASS | 106 | — |
| `006-arith-char-promote.c` | arith-promotion | PASS | PASS | 102 | — |
| `007-arith-unsigned.c` | arith-promotion | PASS | PASS | 103 | — |
| `008-bit-and.c` | arith-promotion | PASS | PASS | 101 | — |
| `009-bit-or.c` | arith-promotion | PASS | PASS | 101 | — |
| `010-bit-xor.c` | arith-promotion | PASS | PASS | 101 | — |
| `011-shl.c` | arith-promotion | PASS | PASS | 85 | — |
| `012-cmp-eq.c` | arith-promotion | PASS | PASS | 107 | — |
| `013-ternary.c` | arith-promotion | PASS | PASS | 136 | — |
| `014-logical-and.c` | arith-promotion | PASS | PASS | 123 | — |
| `015-long-type.c` | int64 | PASS | PASS | 74 | — |
| `016-long-long.c` | int64 | FAIL | FAIL | 0 | 仍 FAIL |
| `017-unsigned-long-long.c` | int64 | FAIL | FAIL | 0 | 仍 FAIL |
| `018-long-arith.c` | int64 | PASS | PASS | 101 | — |
| `019-int64-typedef.c` | int64 | PASS | PASS | 165 | — |
| `020-union-decl.c` | union | PASS | PASS | 56 | — |
| `021-union-var.c` | union | PASS | PASS | 78 | — |
| `022-union-typedef.c` | union | PASS | PASS | 56 | — |
| `023-union-global.c` | union | PASS | PASS | 80 | — |
| `024-bitfield-int.c` | bitfield | FAIL | FAIL | 0 | 仍 FAIL |
| `025-bitfield-var.c` | bitfield | FAIL | FAIL | 0 | 仍 FAIL |
| `026-bitfield-assign.c` | bitfield | FAIL | FAIL | 0 | 仍 FAIL |
| `027-bitfield-mixed.c` | bitfield | FAIL | FAIL | 0 | 仍 FAIL |
| `028-fptr-decl.c` | func-pointer | PASS | PASS | 98 | — |
| `029-fptr-call.c` | func-pointer | PASS | PASS | 136 | — |
| `030-fptr-assign.c` | func-pointer | PASS | PASS | 116 | — |
| `031-fptr-typedef.c` | func-pointer | PASS | PASS | 56 | — |
| `032-fptr-array.c` | func-pointer | PASS | PASS | 56 | — |
| `033-va-list.c` | variadic | PASS | PASS | 116 | — |
| `034-ellipsis-param.c` | variadic | FAIL | FAIL | 0 | 仍 FAIL |
| `035-va-start.c` | variadic | FAIL | FAIL | 0 | 仍 FAIL |
| `036-va-arg.c` | variadic | FAIL | FAIL | 0 | 仍 FAIL |
| `037-brace-global-array.c` | init-list | PASS | PASS | 91 | — |
| `038-brace-local-array.c` | init-list | PASS | PASS | 121 | — |
| `039-brace-array-four.c` | init-list | PASS | PASS | 91 | — |
| `040-brace-scalar.c` | init-list | PASS | PASS | 74 | — |
| `041-brace-nested-2d.c` | init-list | PASS | PASS | 153 | — |
| `042-brace-string.c` | init-list | PASS | PASS | 86 | — |
| `043-global-scalar-init.c` | init-list | PASS | PASS | 62 | — |
| `044-brace-zero.c` | init-list | PASS | PASS | 121 | — |
| `045-array-2d-decl.c` | multi-array | PASS | PASS | 56 | — |
| `046-array-2d-index.c` | multi-array | PASS | PASS | 93 | — |
| `047-array-2d-param.c` | multi-array | PASS | PASS | 134 | — |
| `048-array-3d.c` | multi-array | PASS | PASS | 110 | — |
| `049-array-pass.c` | array-decay | PASS | PASS | 221 | — |
| `050-array-index.c` | array-decay | PASS | PASS | 184 | — |
| `051-array-to-pointer.c` | array-decay | PASS | PASS | 130 | — |
| `052-array-sizeof.c` | array-decay | PASS | PASS | 56 | — |
| `053-const-local.c` | const-semantics | PASS | PASS | 74 | — |
| `054-const-global.c` | const-semantics | PASS | PASS | 62 | — |
| `055-const-pointer.c` | const-semantics | PASS | PASS | 56 | — |
| `056-const-mutation.c` | const-semantics | PASS | PASS | 0 | — |
| `057-include-float.c` | headers | FAIL | PASS | 146 | FAIL→PASS |
| `058-include-iso646.c` | headers | FAIL | PASS | 123 | FAIL→PASS |
| `059-include-limits.c` | headers | PASS | PASS | 100 | — |
| `060-include-stdalign.c` | headers | FAIL | PASS | 74 | FAIL→PASS |
| `061-include-stdarg.c` | headers | PASS | PASS | 56 | — |
| `062-include-stdbool.c` | headers | PASS | PASS | 75 | — |
| `063-include-stddef.c` | headers | PASS | PASS | 78 | — |
| `064-include-stdint.c` | headers | PASS | PASS | 110 | — |
| `065-include-stdnoreturn.c` | headers | FAIL | PASS | 74 | FAIL→PASS |
| `066-unsigned-char-load.c` | char-signedness | PASS | PASS | 93 | — |
| `067-signed-char-load.c` | char-signedness | PASS | PASS | 95 | — |
| `068-int-widths.c` | int-width | PASS | PASS | 157 | — |
| `069-array-2d-write.c` | multi-array | PASS | PASS | 164 | — |
| `070-fptr-indirect-call.c` | func-pointer | PASS | PASS | 154 | — |
| `071-unsigned-char-const.c` | char-signedness | PASS | PASS | 103 | — |
| `072-ptr-array-strinit.c` | init-list | PASS | PASS | 213 | — |
| `073-string-array-index.c` | init-list | PASS | PASS | 147 | — |
| `074-paren-deref-inc.c` | paren-deref-lvalue | PASS | PASS | 123 | — |
| `075-paren-deref-assign.c` | paren-deref-lvalue | PASS | PASS | 109 | — |
| `076-paren-deref-compound.c` | paren-deref-lvalue | PASS | PASS | 123 | — |
| `077-macro-trail-comment.c` | pp-macro-comment | PASS | PASS | 112 | — |
| `078-arith-avg-div.c` | arith-promotion | PASS | PASS | 113 | — |
| `079-arith-div-neg.c` | arith-promotion | PASS | PASS | 70 | — |
| `080-arith-mod-neg.c` | arith-promotion | PASS | PASS | 72 | — |

**FAIL→PASS（本批目标，4 例）**: 057-include-float.c, 058-include-iso646.c, 060-include-stdalign.c, 065-include-stdnoreturn.c
**PASS→FAIL 回退**: 0 例 — 无回退
**仍 FAIL（9 例）**: 016-long-long.c, 017-unsigned-long-long.c, 024-bitfield-int.c, 025-bitfield-var.c, 026-bitfield-assign.c, 027-bitfield-mixed.c, 034-ellipsis-param.c, 035-va-start.c, 036-va-arg.c
