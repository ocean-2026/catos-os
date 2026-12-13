# cc_conformance 宿主基线结果（B5/M1a）

- 运行时间: 2026-12-13 16:50:30
- 宿主 gcc: `gcc (Ubuntu 11.4.0-1ubuntu1~22.04.3) 11.4.0`
- 编译器源码: `kernel_v25/extapp/cc.c`（宿主 shim 跑，不起 QEMU）
- 用例总数: **300**
- 实际 PASS: **281**；实际 FAIL: **19**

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
| 106 | `106-typedef-basic.c` | type-decl | PASS | **PASS** | 74 | - |
| 107 | `107-static-local.c` | type-decl | PASS | **PASS** | 74 | - |
| 108 | `108-static-global.c` | type-decl | PASS | **PASS** | 62 | - |
| 109 | `109-sizeof-int.c` | sizeof | PASS | **PASS** | 56 | - |
| 110 | `110-sizeof-char.c` | sizeof | PASS | **PASS** | 56 | - |
| 111 | `111-sizeof-expr.c` | sizeof | PASS | **PASS** | 71 | - |
| 112 | `112-ptr-eq.c` | pointer | PASS | **PASS** | 139 | - |
| 113 | `113-ptr-lt.c` | pointer | PASS | **PASS** | 124 | - |
| 114 | `114-do-while.c` | control-flow | PASS | **PASS** | 189 | - |
| 115 | `115-while.c` | control-flow | PASS | **PASS** | 194 | - |
| 116 | `116-for.c` | control-flow | PASS | **PASS** | 208 | - |
| 117 | `117-goto.c` | control-flow | PASS | **PASS** | 98 | - |
| 118 | `118-bit-not.c` | bitwise | PASS | **PASS** | 76 | - |
| 119 | `119-shift-right.c` | bitwise | PASS | **PASS** | 67 | - |
| 120 | `120-xor.c` | bitwise | PASS | **PASS** | 65 | - |
| 121 | `121-struct-array.c` | struct-member | PASS | **PASS** | 134 | - |
| 122 | `122-char-literal.c` | string-literal | PASS | **PASS** | 75 | - |
| 123 | `123-switch.c` | control-flow | PASS | **PASS** | 142 | - |
| 124 | `124-2d-param.c` | multi-array | PASS | **PASS** | 135 | - |
| 125 | `125-object-macro.c` | preprocessor | PASS | **PASS** | 56 | - |
| 126 | `126-string-idx.c` | string-literal | PASS | **PASS** | 161 | - |
| 127 | `127-long-long.c` | arith-promotion | PASS | **PASS** | 74 | - |
| 128 | `128-unsigned-long.c` | arith-promotion | PASS | **PASS** | 74 | - |
| 129 | `129-array-init4.c` | init-list | PASS | **PASS** | 136 | - |
| 130 | `130-global-string.c` | string-literal | PASS | **PASS** | 86 | - |
| 131 | `131-bit-or.c` | bitwise | PASS | **PASS** | 65 | - |
| 132 | `132-bit-and.c` | bitwise | PASS | **PASS** | 65 | - |
| 133 | `133-logical-and.c` | arith-promotion | PASS | **PASS** | 123 | - |
| 134 | `134-ternary-nested.c` | arith-promotion | PASS | **PASS** | 112 | - |
| 135 | `135-inc-pre.c` | arith-promotion | PASS | **PASS** | 96 | - |
| 136 | `136-dec-post.c` | arith-promotion | PASS | **PASS** | 99 | - |
| 137 | `137-comp-and.c` | bitwise | PASS | **PASS** | 109 | - |
| 138 | `138-comp-or.c` | bitwise | PASS | **PASS** | 109 | - |
| 139 | `139-neg-unary.c` | arith-promotion | PASS | **PASS** | 76 | - |
| 140 | `140-addr-local.c` | pointer | PASS | **PASS** | 106 | - |
| 141 | `141-3d-decl.c` | multi-array | PASS | **PASS** | 110 | - |
| 142 | `142-const-str-idx.c` | string-literal | PASS | **PASS** | 91 | - |
| 143 | `143-nested-call.c` | func-pointer | PASS | **PASS** | 159 | - |
| 144 | `144-enum-basic.c` | type-decl | FAIL | **FAIL** | 0 | cc: line 7: undeclared name [token: id 'enum'] |
| 145 | `145-nested-struct.c` | struct-member | FAIL | **FAIL** | 0 | cc: line 7: member access on non-struct [token: id 'a'] |
| 146 | `146-fn-macro.c` | preprocessor | FAIL | **FAIL** | 0 | cc: line 6: function-like macro not supported [token: id 'int'] |
| 147 | `147-const-ptr.c` | const-semantics | FAIL | **FAIL** | 0 | cc: line 6: assignment to const object [token: id 'p'] |
| 148 | `148-anon-enum.c` | type-decl | FAIL | **FAIL** | 0 | cc: line 6: undeclared name [token: id 'enum'] |
| 149 | `149-typedef-array.c` | type-decl | FAIL | **FAIL** | 0 | cc: line 6: expected ; [token: punct [] |
| 150 | `150-union.c` | struct-member | PASS | **PASS** | 78 | - |
| 151 | `151-bitfield.c` | struct-member | PASS | **PASS** | 78 | - |
| 152 | `152-comma.c` | arith-promotion | PASS | **PASS** | 84 | - |
| 153 | `153-ge.c` | arith-promotion | PASS | **PASS** | 71 | - |
| 154 | `154-le.c` | arith-promotion | PASS | **PASS** | 71 | - |
| 155 | `155-ne.c` | arith-promotion | PASS | **PASS** | 71 | - |
| 156 | `156-logical-not.c` | arith-promotion | PASS | **PASS** | 64 | - |
| 157 | `157-ptr-sub.c` | pointer | PASS | **PASS** | 128 | - |
| 158 | `158-addr-array.c` | pointer | PASS | **PASS** | 73 | - |
| 159 | `159-func-retptr.c` | pointer | PASS | **PASS** | 116 | - |
| 160 | `160-void-func.c` | func-pointer | PASS | **PASS** | 79 | - |
| 161 | `161-const-global.c` | const-semantics | PASS | **PASS** | 62 | - |
| 162 | `162-struct-array-global.c` | struct-member | PASS | **PASS** | 118 | - |
| 163 | `163-global-array-init.c` | init-list | PASS | **PASS** | 87 | - |
| 164 | `164-div.c` | arith-promotion | PASS | **PASS** | 68 | - |
| 165 | `165-mod.c` | arith-promotion | PASS | **PASS** | 70 | - |
| 166 | `166-add-assign.c` | arith-promotion | PASS | **PASS** | 107 | - |
| 167 | `167-sub-assign.c` | arith-promotion | PASS | **PASS** | 109 | - |
| 168 | `168-mul-assign.c` | arith-promotion | PASS | **PASS** | 108 | - |
| 169 | `169-div-assign.c` | arith-promotion | PASS | **PASS** | 110 | - |
| 170 | `170-char-escape.c` | string-literal | PASS | **PASS** | 75 | - |
| 171 | `171-str-concat.c` | string-literal | FAIL | **FAIL** | 0 | cc: line 6: expected ; [token: kind 3] |
| 172 | `172-multi-decl.c` | arith-promotion | PASS | **PASS** | 128 | - |
| 173 | `173-nested-block.c` | control-flow | PASS | **PASS** | 125 | - |
| 174 | `174-recursion.c` | control-flow | PASS | **PASS** | 161 | - |
| 175 | `175-short.c` | arith-promotion | PASS | **PASS** | 76 | - |
| 176 | `176-uchar.c` | char-signedness | PASS | **PASS** | 75 | - |
| 177 | `177-schar.c` | char-signedness | PASS | **PASS** | 77 | - |
| 178 | `178-array-param-1d.c` | array-decay | PASS | **PASS** | 176 | - |
| 179 | `179-double-ptr.c` | pointer | PASS | **PASS** | 110 | - |
| 180 | `180-neg-const.c` | arith-promotion | PASS | **PASS** | 76 | - |
| 181 | `181-nested-ternary.c` | arith-promotion | PASS | **PASS** | 153 | - |
| 182 | `182-array-size1.c` | array-decay | PASS | **PASS** | 112 | - |
| 183 | `183-global-scalar2.c` | init-list | PASS | **PASS** | 71 | - |
| 184 | `184-static-local-counter.c` | type-decl | PASS | **PASS** | 107 | - |
| 185 | `185-char-array-str.c` | string-literal | PASS | **PASS** | 131 | - |
| 186 | `186-long.c` | arith-promotion | PASS | **PASS** | 74 | - |
| 187 | `187-shift-left.c` | bitwise | PASS | **PASS** | 67 | - |
| 188 | `188-compare-chain.c` | arith-promotion | PASS | **PASS** | 174 | - |
| 189 | `189-struct-pass.c` | struct-member | PASS | **PASS** | 120 | - |
| 190 | `190-for-if.c` | control-flow | PASS | **PASS** | 274 | - |
| 191 | `191-char-sub.c` | char-signedness | PASS | **PASS** | 105 | - |
| 192 | `192-uint.c` | arith-promotion | PASS | **PASS** | 85 | - |
| 193 | `193-array-of-ptr.c` | array-decay | PASS | **PASS** | 124 | - |
| 194 | `194-global-two.c` | init-list | PASS | **PASS** | 77 | - |
| 195 | `195-str-char-assign.c` | string-literal | PASS | **PASS** | 191 | - |
| 196 | `196-local-block-fn.c` | func-pointer | PASS | **PASS** | 94 | - |
| 197 | `197-global-char-array.c` | string-literal | PASS | **PASS** | 86 | - |
| 198 | `198-ptr-local-init.c` | pointer | PASS | **PASS** | 92 | - |
| 199 | `199-array-mul-init.c` | init-list | PASS | **PASS** | 136 | - |
| 200 | `200-comp-mod.c` | arith-promotion | PASS | **PASS** | 112 | - |
| 201 | `201-short-array.c` | arith-promotion | PASS | **PASS** | 106 | - |
| 202 | `202-char-eq.c` | string-literal | PASS | **PASS** | 71 | - |
| 203 | `203-static-global-array.c` | type-decl | PASS | **PASS** | 83 | - |
| 204 | `204-comp-xor.c` | bitwise | PASS | **PASS** | 109 | - |
| 205 | `205-for-while-nest.c` | control-flow | PASS | **PASS** | 293 | - |
| 206 | `206-do-while-nest.c` | control-flow | PASS | **PASS** | 270 | - |
| 207 | `207-if-else-chain.c` | control-flow | PASS | **PASS** | 161 | - |
| 208 | `208-multi-return.c` | func-pointer | PASS | **PASS** | 135 | - |
| 209 | `209-goto-backward.c` | control-flow | PASS | **PASS** | 194 | - |
| 210 | `210-ptr-minus-assign.c` | pointer | PASS | **PASS** | 151 | - |
| 211 | `211-ptr-sub-compare.c` | pointer | PASS | **PASS** | 139 | - |
| 212 | `212-addr-star-combo.c` | pointer | PASS | **PASS** | 90 | - |
| 213 | `213-sizeof-struct.c` | sizeof | PASS | **PASS** | 56 | - |
| 214 | `214-sizeof-long.c` | sizeof | PASS | **PASS** | 56 | - |
| 215 | `215-shift-chain.c` | bitwise | PASS | **PASS** | 78 | - |
| 216 | `216-bit-chain.c` | bitwise | PASS | **PASS** | 83 | - |
| 217 | `217-enum-arith.c` | type-decl | PASS | **PASS** | 65 | - |
| 218 | `218-include-ifcond.c` | preprocessor | PASS | **PASS** | 82 | - |
| 219 | `219-include-ifdef.c` | preprocessor | PASS | **PASS** | 71 | - |
| 220 | `220-static-local-multi.c` | init-list | PASS | **PASS** | 111 | - |
| 221 | `221-escape-tab.c` | string-literal | PASS | **PASS** | 75 | - |
| 222 | `222-escape-null.c` | string-literal | FAIL | **FAIL** | 0 | cc: line 4: no ce_main [token: kind 0] |
| 223 | `223-escape-backslash.c` | string-literal | PASS | **PASS** | 75 | - |
| 224 | `224-string-escape.c` | string-literal | PASS | **PASS** | 131 | - |
| 225 | `225-ptr-deref-chain.c` | pointer | PASS | **PASS** | 137 | - |
| 226 | `226-array-index-expr.c` | array-decay | PASS | **PASS** | 163 | - |
| 227 | `227-two-dim-wr.c` | multi-array | PASS | **PASS** | 245 | - |
| 228 | `228-func-two-ptr.c` | func-pointer | PASS | **PASS** | 168 | - |
| 229 | `229-static-local-var.c` | type-decl | PASS | **PASS** | 71 | - |
| 230 | `230-global-array-mul.c` | init-list | PASS | **PASS** | 112 | - |
| 231 | `231-char-array-initlist.c` | char-signedness | PASS | **PASS** | 74 | - |
| 232 | `232-char-array-write.c` | array-decay | PASS | **PASS** | 101 | - |
| 233 | `233-unsigned-array.c` | init-list | PASS | **PASS** | 83 | - |
| 234 | `234-short-global-array.c` | arith-promotion | PASS | **PASS** | 79 | - |
| 235 | `235-nested-ternary-2.c` | arith-promotion | PASS | **PASS** | 153 | - |
| 236 | `236-compound-chain.c` | arith-promotion | PASS | **PASS** | 141 | - |
| 237 | `237-compare-ne.c` | arith-promotion | PASS | **PASS** | 71 | - |
| 238 | `238-compare-le.c` | arith-promotion | PASS | **PASS** | 107 | - |
| 239 | `239-logical-not-2.c` | arith-promotion | PASS | **PASS** | 64 | - |
| 240 | `240-bit-xor-assign.c` | bitwise | PASS | **PASS** | 109 | - |
| 241 | `241-shift-right-var.c` | bitwise | PASS | **PASS** | 85 | - |
| 242 | `242-ptr-init-mid.c` | pointer | PASS | **PASS** | 112 | - |
| 243 | `243-struct-two-member.c` | struct-member | PASS | **PASS** | 123 | - |
| 244 | `244-void-call-chain.c` | func-pointer | PASS | **PASS** | 102 | - |
| 245 | `245-array-pass-back.c` | array-decay | PASS | **PASS** | 163 | - |
| 246 | `246-nested-block-2.c` | control-flow | PASS | **PASS** | 138 | - |
| 247 | `247-typedef-int-alias.c` | type-decl | PASS | **PASS** | 74 | - |
| 248 | `248-typedef-fptr.c` | type-decl | PASS | **PASS** | 56 | - |
| 249 | `249-struct-array-global.c` | struct-member | PASS | **PASS** | 118 | - |
| 250 | `250-struct-array-travel.c` | struct-member | FAIL | **FAIL** | 0 | cc: line 6: unsupported type or qualifier a [token: id 'a'] |
| 251 | `251-struct-ptr-arrow.c` | struct-member | FAIL | **FAIL** | 0 | cc: line 6: bad constant expression [token: punct &] |
| 252 | `252-sizeof-ptr.c` | sizeof | FAIL | **FAIL** | 0 | cc: line 6: sizeof expects type [token: punct &] |
| 253 | `253-sizeof-array-elem.c` | sizeof | FAIL | **FAIL** | 0 | cc: line 6: expected ) [token: punct [] |
| 254 | `254-global-struct-init.c` | struct-member | FAIL | **FAIL** | 0 | cc: line 6: brace init on scalar [token: punct ;] |
| 255 | `255-const-array-ptr.c` | const-semantics | FAIL | **FAIL** | 0 | cc: line 6: constant expression: unknown identifier [token: id 'a'] |
| 256 | `256-ptr-to-struct-array.c` | pointer | FAIL | **FAIL** | 0 | cc: line 6: constant expression: unknown identifier [token: id 'a'] |
| 257 | `257-sizeof-double.c` | arith-promotion | FAIL | **FAIL** | 0 | cc: line 6: sizeof expects type [token: id 'double'] |
| 258 | `258-two-dim-global-brace.c` | multi-array | FAIL | **FAIL** | 0 | cc: line 6: bad array initialiser [token: punct {] |
| 259 | `259-ptr-eq-2.c` | pointer | PASS | **PASS** | 109 | - |
| 260 | `260-ptr-add-step.c` | pointer | PASS | **PASS** | 134 | - |
| 261 | `261-star-addr.c` | pointer | PASS | **PASS** | 74 | - |
| 262 | `262-sizeof-char-arr.c` | sizeof | PASS | **PASS** | 116 | - |
| 263 | `263-sizeof-uchar.c` | sizeof | PASS | **PASS** | 56 | - |
| 264 | `264-multi-bit.c` | bitwise | PASS | **PASS** | 98 | - |
| 265 | `265-shift-left-var.c` | bitwise | PASS | **PASS** | 85 | - |
| 266 | `266-enum-gap-2.c` | type-decl | PASS | **PASS** | 56 | - |
| 267 | `267-preproc-object-arith.c` | preprocessor | PASS | **PASS** | 65 | - |
| 268 | `268-include-guard.c` | preprocessor | PASS | **PASS** | 60 | - |
| 269 | `269-static-global-2.c` | type-decl | PASS | **PASS** | 87 | - |
| 270 | `270-global-char-init.c` | string-literal | PASS | **PASS** | 86 | - |
| 271 | `271-string-char-write.c` | string-literal | PASS | **PASS** | 161 | - |
| 272 | `272-const-read.c` | const-semantics | PASS | **PASS** | 71 | - |
| 273 | `273-int-array-global.c` | init-list | PASS | **PASS** | 115 | - |
| 274 | `274-func-return-void.c` | func-pointer | PASS | **PASS** | 79 | - |
| 275 | `275-local-array-two.c` | init-list | PASS | **PASS** | 135 | - |
| 276 | `276-char-subscript.c` | string-literal | PASS | **PASS** | 161 | - |
| 277 | `277-unsigned-compare.c` | arith-promotion | PASS | **PASS** | 83 | - |
| 278 | `278-long-arith.c` | arith-promotion | PASS | **PASS** | 71 | - |
| 279 | `279-long-long-2.c` | arith-promotion | PASS | **PASS** | 66 | - |
| 280 | `280-nested-call-2.c` | func-pointer | PASS | **PASS** | 151 | - |
| 281 | `281-array-ptr-decay.c` | array-decay | PASS | **PASS** | 139 | - |
| 282 | `282-struct-copy-arg.c` | struct-member | PASS | **PASS** | 120 | - |
| 283 | `283-if-nested.c` | control-flow | PASS | **PASS** | 142 | - |
| 284 | `284-for-two-var.c` | control-flow | PASS | **PASS** | 208 | - |
| 285 | `285-do-while-expr.c` | control-flow | PASS | **PASS** | 189 | - |
| 286 | `286-goto-label-end.c` | control-flow | PASS | **PASS** | 114 | - |
| 287 | `287-compound-or.c` | bitwise | PASS | **PASS** | 109 | - |
| 288 | `288-compound-and.c` | bitwise | PASS | **PASS** | 109 | - |
| 289 | `289-neg-array.c` | init-list | PASS | **PASS** | 83 | - |
| 290 | `290-char-const-neg.c` | char-signedness | PASS | **PASS** | 77 | - |
| 291 | `291-ptr-local-2.c` | pointer | PASS | **PASS** | 101 | - |
| 292 | `292-array-size2.c` | array-decay | PASS | **PASS** | 112 | - |
| 293 | `293-global-scalar-mut.c` | init-list | PASS | **PASS** | 80 | - |
| 294 | `294-const-ptr-read.c` | pointer | PASS | **PASS** | 92 | - |
| 295 | `295-str-idx.c` | string-literal | PASS | **PASS** | 81 | - |
| 296 | `296-int-const-array.c` | init-list | PASS | **PASS** | 112 | - |
| 297 | `297-union-read.c` | struct-member | PASS | **PASS** | 80 | - |
| 298 | `298-union-char.c` | struct-member | PASS | **PASS** | 81 | - |
| 299 | `299-bitfield-2.c` | struct-member | PASS | **PASS** | 96 | - |
| 300 | `300-array-of-ptr-2.c` | array-decay | PASS | **PASS** | 103 | - |
