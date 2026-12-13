# cc_conformance 宿主基线结果（B5/M1a）

- 运行时间: 2026-12-13 16:31:21
- 宿主 gcc: `gcc (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0`
- 编译器源码: `kernel_v25/extapp/cc.c`（宿主 shim 跑，不起 QEMU）
- 用例总数: **105**
- 实际 PASS: **103**；实际 FAIL: **2**

> 判定口径：编译级。PASS = cc 退出 0 且产出非空镜像；FAIL = 退出非零/无镜像/空镜像。运行时值与内存布局不在本轮校验范围（需门禁/QEMU 环境）。基线大量 FAIL 是当前语言面缺口的真实反映，未做美化。

| # | 用例 | 类别 | 基线 | 实际 | 镜像 B | 诊断 |
|---|------|------|------|------|--------|------|
| 1 | `001-arith-add.c` | arith-promotion | PASS | **PASS** | 119 | - |
| 2 | `002-arith-sub.c` | arith-promotion | PASS | **PASS** | 103 | - |
| 3 | `003-arith-mul.c` | arith-promotion | PASS | **PASS** | 102 | - |
| 4 | `004-arith-div.c` | arith-promotion | PASS | **PASS** | 104 | - |
| 5 | `005-arith-mod.c` | arith-promotion | PASS | **PASS** | 106 | - |
| 6 | `006-arith-char-promote.c` | arith-promotion | PASS | **PASS** | 102 | - |
| 7 | `007-arith-unsigned.c` | arith-promotion | PASS | **PASS** | 103 | - |
| 8 | `008-bit-and.c` | arith-promotion | PASS | **PASS** | 101 | - |
| 9 | `009-bit-or.c` | arith-promotion | PASS | **PASS** | 101 | - |
| 10 | `010-bit-xor.c` | arith-promotion | PASS | **PASS** | 101 | - |
| 11 | `011-shl.c` | arith-promotion | PASS | **PASS** | 85 | - |
| 12 | `012-cmp-eq.c` | arith-promotion | PASS | **PASS** | 107 | - |
| 13 | `013-ternary.c` | arith-promotion | PASS | **PASS** | 136 | - |
| 14 | `014-logical-and.c` | arith-promotion | PASS | **PASS** | 123 | - |
| 15 | `015-long-type.c` | int64 | PASS | **PASS** | 74 | - |
| 16 | `016-long-long.c` | int64 | FAIL | **PASS** | 74 | - |
| 17 | `017-unsigned-long-long.c` | int64 | FAIL | **PASS** | 74 | - |
| 18 | `018-long-arith.c` | int64 | PASS | **PASS** | 101 | - |
| 19 | `019-int64-typedef.c` | int64 | PASS | **PASS** | 165 | - |
| 20 | `020-union-decl.c` | union | FAIL | **PASS** | 56 | - |
| 21 | `021-union-var.c` | union | FAIL | **PASS** | 78 | - |
| 22 | `022-union-typedef.c` | union | FAIL | **PASS** | 56 | - |
| 23 | `023-union-global.c` | union | FAIL | **PASS** | 80 | - |
| 24 | `024-bitfield-int.c` | bitfield | FAIL | **PASS** | 56 | - |
| 25 | `025-bitfield-var.c` | bitfield | FAIL | **PASS** | 59 | - |
| 26 | `026-bitfield-assign.c` | bitfield | FAIL | **PASS** | 78 | - |
| 27 | `027-bitfield-mixed.c` | bitfield | FAIL | **PASS** | 56 | - |
| 28 | `028-fptr-decl.c` | func-pointer | PASS | **PASS** | 98 | - |
| 29 | `029-fptr-call.c` | func-pointer | FAIL | **PASS** | 137 | - |
| 30 | `030-fptr-assign.c` | func-pointer | PASS | **PASS** | 117 | - |
| 31 | `031-fptr-typedef.c` | func-pointer | FAIL | **PASS** | 56 | - |
| 32 | `032-fptr-array.c` | func-pointer | FAIL | **PASS** | 56 | - |
| 33 | `033-va-list.c` | variadic | PASS | **PASS** | 116 | - |
| 34 | `034-ellipsis-param.c` | variadic | FAIL | **PASS** | 98 | - |
| 35 | `035-va-start.c` | variadic | FAIL | **FAIL** | 0 | cc: line 7: undeclared name [token: id 'va_list'] |
| 36 | `036-va-arg.c` | variadic | FAIL | **FAIL** | 0 | cc: line 7: undeclared name [token: id 'va_list'] |
| 37 | `037-brace-global-array.c` | init-list | PASS | **PASS** | 91 | - |
| 38 | `038-brace-local-array.c` | init-list | PASS | **PASS** | 121 | - |
| 39 | `039-brace-array-four.c` | init-list | PASS | **PASS** | 91 | - |
| 40 | `040-brace-scalar.c` | init-list | FAIL | **PASS** | 74 | - |
| 41 | `041-brace-nested-2d.c` | init-list | FAIL | **PASS** | 153 | - |
| 42 | `042-brace-string.c` | init-list | PASS | **PASS** | 86 | - |
| 43 | `043-global-scalar-init.c` | init-list | PASS | **PASS** | 62 | - |
| 44 | `044-brace-zero.c` | init-list | PASS | **PASS** | 121 | - |
| 45 | `045-array-2d-decl.c` | multi-array | PASS | **PASS** | 56 | - |
| 46 | `046-array-2d-index.c` | multi-array | PASS | **PASS** | 93 | - |
| 47 | `047-array-2d-param.c` | multi-array | FAIL | **PASS** | 134 | - |
| 48 | `048-array-3d.c` | multi-array | FAIL | **PASS** | 110 | - |
| 49 | `049-array-pass.c` | array-decay | PASS | **PASS** | 221 | - |
| 50 | `050-array-index.c` | array-decay | PASS | **PASS** | 184 | - |
| 51 | `051-array-to-pointer.c` | array-decay | PASS | **PASS** | 130 | - |
| 52 | `052-array-sizeof.c` | array-decay | PASS | **PASS** | 56 | - |
| 53 | `053-const-local.c` | const-semantics | PASS | **PASS** | 74 | - |
| 54 | `054-const-global.c` | const-semantics | PASS | **PASS** | 62 | - |
| 55 | `055-const-pointer.c` | const-semantics | PASS | **PASS** | 56 | - |
| 56 | `056-const-mutation.c` | const-semantics | PASS | **PASS** | 0 | cc: line 9: assignment to const object [token: id 'z'] |
| 57 | `057-include-float.c` | headers | FAIL | **PASS** | 146 | - |
| 58 | `058-include-iso646.c` | headers | FAIL | **PASS** | 123 | - |
| 59 | `059-include-limits.c` | headers | FAIL | **PASS** | 100 | - |
| 60 | `060-include-stdalign.c` | headers | FAIL | **PASS** | 74 | - |
| 61 | `061-include-stdarg.c` | headers | FAIL | **PASS** | 56 | - |
| 62 | `062-include-stdbool.c` | headers | FAIL | **PASS** | 75 | - |
| 63 | `063-include-stddef.c` | headers | FAIL | **PASS** | 78 | - |
| 64 | `064-include-stdint.c` | headers | FAIL | **PASS** | 110 | - |
| 65 | `065-include-stdnoreturn.c` | headers | FAIL | **PASS** | 74 | - |
| 66 | `066-unsigned-char-load.c` | char-signedness | PASS | **PASS** | 93 | - |
| 67 | `067-signed-char-load.c` | char-signedness | PASS | **PASS** | 95 | - |
| 68 | `068-int-widths.c` | int-width | PASS | **PASS** | 157 | - |
| 69 | `069-array-2d-write.c` | multi-array | PASS | **PASS** | 164 | - |
| 70 | `070-fptr-indirect-call.c` | func-pointer | PASS | **PASS** | 156 | - |
| 71 | `071-unsigned-char-const.c` | char-signedness | PASS | **PASS** | 103 | - |
| 72 | `072-ptr-array-strinit.c` | init-list | PASS | **PASS** | 213 | - |
| 73 | `073-string-array-index.c` | init-list | PASS | **PASS** | 147 | - |
| 74 | `074-paren-deref-inc.c` | paren-deref-lvalue | PASS | **PASS** | 123 | - |
| 75 | `075-paren-deref-assign.c` | paren-deref-lvalue | PASS | **PASS** | 109 | - |
| 76 | `076-paren-deref-compound.c` | paren-deref-lvalue | PASS | **PASS** | 123 | - |
| 77 | `077-macro-trail-comment.c` | pp-macro-comment | PASS | **PASS** | 112 | - |
| 78 | `078-arith-avg-div.c` | arith-promotion | PASS | **PASS** | 113 | - |
| 79 | `079-arith-div-neg.c` | arith-promotion | PASS | **PASS** | 70 | - |
| 80 | `080-arith-mod-neg.c` | arith-promotion | PASS | **PASS** | 72 | - |
| 81 | `081-arith-chain.c` | arith-promotion | PASS | **PASS** | 129 | - |
| 82 | `082-cmp-lt.c` | arith-promotion | PASS | **PASS** | 107 | - |
| 83 | `083-cmp-gt.c` | arith-promotion | PASS | **PASS** | 107 | - |
| 84 | `084-cmp-eq.c` | arith-promotion | PASS | **PASS** | 107 | - |
| 85 | `085-bit-combo.c` | arith-promotion | PASS | **PASS** | 125 | - |
| 86 | `086-logical-or.c` | arith-promotion | PASS | **PASS** | 123 | - |
| 87 | `087-char-local-arith.c` | char-signedness | PASS | **PASS** | 84 | - |
| 88 | `088-array-local-write.c` | array-decay | PASS | **PASS** | 112 | - |
| 89 | `089-array-global-write.c` | array-decay | PASS | **PASS** | 122 | - |
| 90 | `090-array-2d-rw.c` | multi-array | PASS | **PASS** | 146 | - |
| 91 | `091-pointer-step-int.c` | array-decay | PASS | **PASS** | 239 | - |
| 92 | `092-pointer-deref.c` | array-decay | PASS | **PASS** | 92 | - |
| 93 | `093-paren-deref-minus.c` | paren-deref-lvalue | PASS | **PASS** | 125 | - |
| 94 | `094-struct-member.c` | struct-member | PASS | **PASS** | 78 | - |
| 95 | `095-struct-member-two.c` | struct-member | PASS | **PASS** | 121 | - |
| 96 | `096-fptr-call-mul.c` | func-pointer | PASS | **PASS** | 157 | - |
| 97 | `097-fptr-arg-array.c` | array-decay | PASS | **PASS** | 154 | - |
| 98 | `098-global-scalar-mut.c` | init-list | PASS | **PASS** | 80 | - |
| 99 | `099-local-multi-decl.c` | arith-promotion | PASS | **PASS** | 128 | - |
| 100 | `100-ternary-2.c` | arith-promotion | PASS | **PASS** | 118 | - |
| 101 | `101-shift-left.c` | arith-promotion | PASS | **PASS** | 67 | - |
| 102 | `102-char-array-index.c` | char-signedness | PASS | **PASS** | 101 | - |
| 103 | `103-unsigned-int-arith.c` | arith-promotion | PASS | **PASS** | 85 | - |
| 104 | `104-nested-call.c` | func-pointer | PASS | **PASS** | 149 | - |
| 105 | `105-pointer-array-param.c` | array-decay | PASS | **PASS** | 176 | - |
