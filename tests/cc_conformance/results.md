# cc_conformance 宿主基线结果（B5/M1a）

- 运行时间: 2026-12-05 14:26:13
- 宿主 gcc: `gcc (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0`
- 编译器源码: `kernel_v25/extapp/cc.c`（宿主 shim 跑，不起 QEMU）
- 用例总数: **80**
- 实际 PASS: **53**；实际 FAIL: **27**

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
| 16 | `016-long-long.c` | int64 | FAIL | **FAIL** | 0 | cc: line 7: long long (64-bit) not supported yet [token: punct =] |
| 17 | `017-unsigned-long-long.c` | int64 | FAIL | **FAIL** | 0 | cc: line 7: long long (64-bit) not supported yet [token: punct =] |
| 18 | `018-long-arith.c` | int64 | PASS | **PASS** | 101 | - |
| 19 | `019-int64-typedef.c` | int64 | FAIL | **FAIL** | 0 | cc: line 7: undeclared name [token: id 'x'] |
| 20 | `020-union-decl.c` | union | FAIL | **FAIL** | 0 | cc: line 6: unsupported type or qualifierunion [token: id 'u'] |
| 21 | `021-union-var.c` | union | FAIL | **FAIL** | 0 | cc: line 7: undeclared name [token: id 'u'] |
| 22 | `022-union-typedef.c` | union | FAIL | **FAIL** | 0 | cc: line 6: typedef type expected [token: id 'union'] |
| 23 | `023-union-global.c` | union | FAIL | **FAIL** | 0 | cc: line 6: unsupported type or qualifierunion [token: id 'u'] |
| 24 | `024-bitfield-int.c` | bitfield | FAIL | **FAIL** | 0 | cc: line 6: expected ; in struct [token: punct :] |
| 25 | `025-bitfield-var.c` | bitfield | FAIL | **FAIL** | 0 | cc: line 7: undefined struct [token: punct {] |
| 26 | `026-bitfield-assign.c` | bitfield | FAIL | **FAIL** | 0 | cc: line 7: undefined struct [token: punct {] |
| 27 | `027-bitfield-mixed.c` | bitfield | FAIL | **FAIL** | 0 | cc: line 6: expected ; in struct [token: punct :] |
| 28 | `028-fptr-decl.c` | func-pointer | PASS | **PASS** | 98 | - |
| 29 | `029-fptr-call.c` | func-pointer | FAIL | **FAIL** | 0 | cc: line 9: expected ; [token: kind 2] |
| 30 | `030-fptr-assign.c` | func-pointer | PASS | **PASS** | 116 | - |
| 31 | `031-fptr-typedef.c` | func-pointer | FAIL | **FAIL** | 0 | cc: line 6: typedef name expected [token: punct (] |
| 32 | `032-fptr-array.c` | func-pointer | FAIL | **FAIL** | 0 | cc: line 7: function pointer: expected ) [token: kind 2] |
| 33 | `033-va-list.c` | variadic | FAIL | **FAIL** | 0 | cc: line 7: undeclared name [token: id 'ap'] |
| 34 | `034-ellipsis-param.c` | variadic | FAIL | **FAIL** | 0 | cc: line 6: unsupported parameter type [token: punct .] |
| 35 | `035-va-start.c` | variadic | FAIL | **FAIL** | 0 | cc: line 6: unsupported parameter type [token: punct .] |
| 36 | `036-va-arg.c` | variadic | FAIL | **FAIL** | 0 | cc: line 6: unsupported parameter type [token: punct .] |
| 37 | `037-brace-global-array.c` | init-list | PASS | **PASS** | 91 | - |
| 38 | `038-brace-local-array.c` | init-list | PASS | **PASS** | 121 | - |
| 39 | `039-brace-array-four.c` | init-list | PASS | **PASS** | 91 | - |
| 40 | `040-brace-scalar.c` | init-list | FAIL | **FAIL** | 0 | cc: line 8: brace init on scalar [token: id 'x'] |
| 41 | `041-brace-nested-2d.c` | init-list | FAIL | **FAIL** | 0 | cc: line 7: bad local array initialiser [token: kind 2] |
| 42 | `042-brace-string.c` | init-list | PASS | **PASS** | 86 | - |
| 43 | `043-global-scalar-init.c` | init-list | PASS | **PASS** | 62 | - |
| 44 | `044-brace-zero.c` | init-list | PASS | **PASS** | 121 | - |
| 45 | `045-array-2d-decl.c` | multi-array | PASS | **PASS** | 56 | - |
| 46 | `046-array-2d-index.c` | multi-array | PASS | **PASS** | 93 | - |
| 47 | `047-array-2d-param.c` | multi-array | FAIL | **FAIL** | 0 | cc: line 6: expected ) [token: punct [] |
| 48 | `048-array-3d.c` | multi-array | FAIL | **FAIL** | 0 | cc: line 7: expected ; [token: kind 2] |
| 49 | `049-array-pass.c` | array-decay | PASS | **PASS** | 221 | - |
| 50 | `050-array-index.c` | array-decay | PASS | **PASS** | 184 | - |
| 51 | `051-array-to-pointer.c` | array-decay | PASS | **PASS** | 130 | - |
| 52 | `052-array-sizeof.c` | array-decay | PASS | **PASS** | 56 | - |
| 53 | `053-const-local.c` | const-semantics | PASS | **PASS** | 74 | - |
| 54 | `054-const-global.c` | const-semantics | PASS | **PASS** | 62 | - |
| 55 | `055-const-pointer.c` | const-semantics | PASS | **PASS** | 56 | - |
| 56 | `056-const-mutation.c` | const-semantics | FAIL | **FAIL** | 0 | cc: line 8: assignment to const object [token: punct =] |
| 57 | `057-include-float.c` | headers | FAIL | **FAIL** | 0 | cc: line 32: unsupported type or qualifierfloat [token: id 'FLT_MAX'] |
| 58 | `058-include-iso646.c` | headers | FAIL | **FAIL** | 0 | cc: line 30: expected ; [token: id 'b'] |
| 59 | `059-include-limits.c` | headers | FAIL | **PASS** | 100 | - |
| 60 | `060-include-stdalign.c` | headers | FAIL | **FAIL** | 0 | cc: line 21: undeclared name [token: punct (] |
| 61 | `061-include-stdarg.c` | headers | FAIL | **PASS** | 56 | - |
| 62 | `062-include-stdbool.c` | headers | FAIL | **PASS** | 75 | - |
| 63 | `063-include-stddef.c` | headers | FAIL | **PASS** | 78 | - |
| 64 | `064-include-stdint.c` | headers | FAIL | **PASS** | 110 | - |
| 65 | `065-include-stdnoreturn.c` | headers | FAIL | **FAIL** | 0 | cc: line 19: unsupported type or qualifiernoreturn [token: id 'void'] |
| 66 | `066-unsigned-char-load.c` | char-signedness | PASS | **PASS** | 93 | - |
| 67 | `067-signed-char-load.c` | char-signedness | PASS | **PASS** | 95 | - |
| 68 | `068-int-widths.c` | int-width | PASS | **PASS** | 157 | - |
| 69 | `069-array-2d-write.c` | multi-array | PASS | **PASS** | 164 | - |
| 70 | `070-fptr-indirect-call.c` | func-pointer | PASS | **PASS** | 154 | - |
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
