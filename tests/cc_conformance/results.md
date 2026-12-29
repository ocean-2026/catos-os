# cc_conformance 宿主基线结果（B5/M1a）

- 运行时间: 2026-12-29 13:53:07
- 宿主 gcc: `gcc (Ubuntu 11.4.0-1ubuntu1~22.04.5) 11.4.0`
- 编译器源码: `kernel_v25/extapp/cc.c`（宿主 shim 跑，不起 QEMU）
- 用例总数: **445**
- 实际 PASS: **445**；实际 FAIL: **0**

> 判定口径：编译级 + M1b 起带 `* exit: N` 的用例经 `tests/ce_sim.py`（宿主 CE/x87 模拟器）运行并校验 ce_main 返回值。PASS = 编译成功且（有 exit 时）运行返回期望值；reject 用例要求编译拒绝。基线 FAIL 数保留为历史对照，不美化。

| # | 用例 | 类别 | 基线 | 实际 | 镜像 B | 运行 | 诊断 |
|---|------|------|------|------|--------|------|------|
| 1 | `001-arith-add.c` | arith-promotion | PASS | **PASS** | 119 | - | - |
| 2 | `002-arith-sub.c` | arith-promotion | PASS | **PASS** | 103 | - | - |
| 3 | `003-arith-mul.c` | arith-promotion | PASS | **PASS** | 102 | - | - |
| 4 | `004-arith-div.c` | arith-promotion | PASS | **PASS** | 104 | - | - |
| 5 | `005-arith-mod.c` | arith-promotion | PASS | **PASS** | 106 | - | - |
| 6 | `006-arith-char-promote.c` | arith-promotion | PASS | **PASS** | 102 | - | - |
| 7 | `007-arith-unsigned.c` | arith-promotion | PASS | **PASS** | 103 | - | - |
| 8 | `008-bit-and.c` | arith-promotion | PASS | **PASS** | 101 | - | - |
| 9 | `009-bit-or.c` | arith-promotion | PASS | **PASS** | 101 | - | - |
| 10 | `010-bit-xor.c` | arith-promotion | PASS | **PASS** | 101 | - | - |
| 11 | `011-shl.c` | arith-promotion | PASS | **PASS** | 85 | - | - |
| 12 | `012-cmp-eq.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 13 | `013-ternary.c` | arith-promotion | PASS | **PASS** | 136 | - | - |
| 14 | `014-logical-and.c` | arith-promotion | PASS | **PASS** | 123 | - | - |
| 15 | `015-long-type.c` | int64 | PASS | **PASS** | 74 | - | - |
| 16 | `016-long-long.c` | int64 | FAIL | **PASS** | 74 | - | - |
| 17 | `017-unsigned-long-long.c` | int64 | FAIL | **PASS** | 74 | - | - |
| 18 | `018-long-arith.c` | int64 | PASS | **PASS** | 101 | - | - |
| 19 | `019-int64-typedef.c` | int64 | PASS | **PASS** | 166 | - | - |
| 20 | `020-union-decl.c` | union | FAIL | **PASS** | 56 | - | - |
| 21 | `021-union-var.c` | union | FAIL | **PASS** | 74 | - | - |
| 22 | `022-union-typedef.c` | union | FAIL | **PASS** | 56 | - | - |
| 23 | `023-union-global.c` | union | FAIL | **PASS** | 76 | - | - |
| 24 | `024-bitfield-int.c` | bitfield | FAIL | **PASS** | 56 | - | - |
| 25 | `025-bitfield-var.c` | bitfield | FAIL | **PASS** | 59 | - | - |
| 26 | `026-bitfield-assign.c` | bitfield | FAIL | **PASS** | 74 | - | - |
| 27 | `027-bitfield-mixed.c` | bitfield | FAIL | **PASS** | 56 | - | - |
| 28 | `028-fptr-decl.c` | func-pointer | PASS | **PASS** | 98 | - | - |
| 29 | `029-fptr-call.c` | func-pointer | FAIL | **PASS** | 121 | - | - |
| 30 | `030-fptr-assign.c` | func-pointer | PASS | **PASS** | 113 | - | - |
| 31 | `031-fptr-typedef.c` | func-pointer | FAIL | **PASS** | 56 | - | - |
| 32 | `032-fptr-array.c` | func-pointer | FAIL | **PASS** | 56 | - | - |
| 33 | `033-va-list.c` | variadic | PASS | **PASS** | 112 | - | - |
| 34 | `034-ellipsis-param.c` | variadic | FAIL | **PASS** | 98 | - | - |
| 35 | `035-va-start.c` | variadic | FAIL | **PASS** | 118 | - | - |
| 36 | `036-va-arg.c` | variadic | FAIL | **PASS** | 157 | - | - |
| 37 | `037-brace-global-array.c` | init-list | PASS | **PASS** | 91 | - | - |
| 38 | `038-brace-local-array.c` | init-list | PASS | **PASS** | 121 | - | - |
| 39 | `039-brace-array-four.c` | init-list | PASS | **PASS** | 91 | - | - |
| 40 | `040-brace-scalar.c` | init-list | FAIL | **PASS** | 74 | - | - |
| 41 | `041-brace-nested-2d.c` | init-list | FAIL | **PASS** | 153 | - | - |
| 42 | `042-brace-string.c` | init-list | PASS | **PASS** | 86 | - | - |
| 43 | `043-global-scalar-init.c` | init-list | PASS | **PASS** | 62 | - | - |
| 44 | `044-brace-zero.c` | init-list | PASS | **PASS** | 121 | - | - |
| 45 | `045-array-2d-decl.c` | multi-array | PASS | **PASS** | 56 | - | - |
| 46 | `046-array-2d-index.c` | multi-array | PASS | **PASS** | 93 | - | - |
| 47 | `047-array-2d-param.c` | multi-array | FAIL | **PASS** | 134 | - | - |
| 48 | `048-array-3d.c` | multi-array | FAIL | **PASS** | 110 | - | - |
| 49 | `049-array-pass.c` | array-decay | PASS | **PASS** | 213 | - | - |
| 50 | `050-array-index.c` | array-decay | PASS | **PASS** | 172 | - | - |
| 51 | `051-array-to-pointer.c` | array-decay | PASS | **PASS** | 126 | - | - |
| 52 | `052-array-sizeof.c` | array-decay | PASS | **PASS** | 56 | - | - |
| 53 | `053-const-local.c` | const-semantics | PASS | **PASS** | 74 | - | - |
| 54 | `054-const-global.c` | const-semantics | PASS | **PASS** | 62 | - | - |
| 55 | `055-const-pointer.c` | const-semantics | PASS | **PASS** | 56 | - | - |
| 56 | `056-const-mutation.c` | const-semantics | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/056-const-mutation.c:9: assi |
| 57 | `057-include-float.c` | headers | FAIL | **PASS** | 209 | - | - |
| 58 | `058-include-iso646.c` | headers | PASS | **PASS** | 212 | rc=42 expect=42 | - |
| 59 | `059-include-limits.c` | headers | FAIL | **PASS** | 112 | - | - |
| 60 | `060-include-stdalign.c` | headers | PASS | **PASS** | 148 | rc=1 expect=1 | - |
| 61 | `061-include-stdarg.c` | headers | FAIL | **PASS** | 56 | - | - |
| 62 | `062-include-stdbool.c` | headers | FAIL | **PASS** | 75 | - | - |
| 63 | `063-include-stddef.c` | headers | FAIL | **PASS** | 78 | - | - |
| 64 | `064-include-stdint.c` | headers | FAIL | **PASS** | 110 | - | - |
| 65 | `065-include-stdnoreturn.c` | headers | FAIL | **PASS** | 74 | - | - |
| 66 | `066-unsigned-char-load.c` | char-signedness | PASS | **PASS** | 93 | - | - |
| 67 | `067-signed-char-load.c` | char-signedness | PASS | **PASS** | 95 | - | - |
| 68 | `068-int-widths.c` | int-width | PASS | **PASS** | 158 | - | - |
| 69 | `069-array-2d-write.c` | multi-array | PASS | **PASS** | 160 | - | - |
| 70 | `070-fptr-indirect-call.c` | func-pointer | PASS | **PASS** | 136 | - | - |
| 71 | `071-unsigned-char-const.c` | char-signedness | PASS | **PASS** | 103 | - | - |
| 72 | `072-ptr-array-strinit.c` | init-list | PASS | **PASS** | 209 | - | - |
| 73 | `073-string-array-index.c` | init-list | PASS | **PASS** | 147 | - | - |
| 74 | `074-paren-deref-inc.c` | paren-deref-lvalue | PASS | **PASS** | 123 | - | - |
| 75 | `075-paren-deref-assign.c` | paren-deref-lvalue | PASS | **PASS** | 105 | - | - |
| 76 | `076-paren-deref-compound.c` | paren-deref-lvalue | PASS | **PASS** | 123 | - | - |
| 77 | `077-macro-trail-comment.c` | pp-macro-comment | PASS | **PASS** | 108 | - | - |
| 78 | `078-arith-avg-div.c` | arith-promotion | PASS | **PASS** | 113 | - | - |
| 79 | `079-arith-div-neg.c` | arith-promotion | PASS | **PASS** | 70 | - | - |
| 80 | `080-arith-mod-neg.c` | arith-promotion | PASS | **PASS** | 72 | - | - |
| 81 | `081-arith-chain.c` | arith-promotion | PASS | **PASS** | 129 | - | - |
| 82 | `082-cmp-lt.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 83 | `083-cmp-gt.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 84 | `084-cmp-eq.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 85 | `085-bit-combo.c` | arith-promotion | PASS | **PASS** | 125 | - | - |
| 86 | `086-logical-or.c` | arith-promotion | PASS | **PASS** | 123 | - | - |
| 87 | `087-char-local-arith.c` | char-signedness | PASS | **PASS** | 84 | - | - |
| 88 | `088-array-local-write.c` | array-decay | PASS | **PASS** | 108 | - | - |
| 89 | `089-array-global-write.c` | array-decay | PASS | **PASS** | 118 | - | - |
| 90 | `090-array-2d-rw.c` | multi-array | PASS | **PASS** | 142 | - | - |
| 91 | `091-pointer-step-int.c` | array-decay | PASS | **PASS** | 223 | - | - |
| 92 | `092-pointer-deref.c` | array-decay | PASS | **PASS** | 92 | - | - |
| 93 | `093-paren-deref-minus.c` | paren-deref-lvalue | PASS | **PASS** | 125 | - | - |
| 94 | `094-struct-member.c` | struct-member | PASS | **PASS** | 74 | - | - |
| 95 | `095-struct-member-two.c` | struct-member | PASS | **PASS** | 113 | - | - |
| 96 | `096-fptr-call-mul.c` | func-pointer | PASS | **PASS** | 137 | - | - |
| 97 | `097-fptr-arg-array.c` | array-decay | PASS | **PASS** | 150 | - | - |
| 98 | `098-global-scalar-mut.c` | init-list | PASS | **PASS** | 76 | - | - |
| 99 | `099-local-multi-decl.c` | arith-promotion | PASS | **PASS** | 128 | - | - |
| 100 | `100-ternary-2.c` | arith-promotion | PASS | **PASS** | 118 | - | - |
| 101 | `101-shift-left.c` | arith-promotion | PASS | **PASS** | 67 | - | - |
| 102 | `102-char-array-index.c` | char-signedness | PASS | **PASS** | 97 | - | - |
| 103 | `103-unsigned-int-arith.c` | arith-promotion | PASS | **PASS** | 85 | - | - |
| 104 | `104-nested-call.c` | func-pointer | PASS | **PASS** | 149 | - | - |
| 105 | `105-pointer-array-param.c` | array-decay | PASS | **PASS** | 156 | - | - |
| 106 | `106-typedef-basic.c` | type-decl | PASS | **PASS** | 74 | - | - |
| 107 | `107-static-local.c` | type-decl | PASS | **PASS** | 74 | - | - |
| 108 | `108-static-global.c` | type-decl | PASS | **PASS** | 62 | - | - |
| 109 | `109-sizeof-int.c` | sizeof | PASS | **PASS** | 56 | - | - |
| 110 | `110-sizeof-char.c` | sizeof | PASS | **PASS** | 56 | - | - |
| 111 | `111-sizeof-expr.c` | sizeof | PASS | **PASS** | 71 | - | - |
| 112 | `112-ptr-eq.c` | pointer | PASS | **PASS** | 139 | - | - |
| 113 | `113-ptr-lt.c` | pointer | PASS | **PASS** | 124 | - | - |
| 114 | `114-do-while.c` | control-flow | PASS | **PASS** | 189 | - | - |
| 115 | `115-while.c` | control-flow | PASS | **PASS** | 194 | - | - |
| 116 | `116-for.c` | control-flow | PASS | **PASS** | 204 | - | - |
| 117 | `117-goto.c` | control-flow | PASS | **PASS** | 94 | - | - |
| 118 | `118-bit-not.c` | bitwise | PASS | **PASS** | 76 | - | - |
| 119 | `119-shift-right.c` | bitwise | PASS | **PASS** | 67 | - | - |
| 120 | `120-xor.c` | bitwise | PASS | **PASS** | 65 | - | - |
| 121 | `121-struct-array.c` | struct-member | PASS | **PASS** | 130 | - | - |
| 122 | `122-char-literal.c` | string-literal | PASS | **PASS** | 75 | - | - |
| 123 | `123-switch.c` | control-flow | PASS | **PASS** | 142 | - | - |
| 124 | `124-2d-param.c` | multi-array | PASS | **PASS** | 135 | - | - |
| 125 | `125-object-macro.c` | preprocessor | PASS | **PASS** | 56 | - | - |
| 126 | `126-string-idx.c` | string-literal | PASS | **PASS** | 161 | - | - |
| 127 | `127-long-long.c` | arith-promotion | PASS | **PASS** | 74 | - | - |
| 128 | `128-unsigned-long.c` | arith-promotion | PASS | **PASS** | 74 | - | - |
| 129 | `129-array-init4.c` | init-list | PASS | **PASS** | 136 | - | - |
| 130 | `130-global-string.c` | string-literal | PASS | **PASS** | 86 | - | - |
| 131 | `131-bit-or.c` | bitwise | PASS | **PASS** | 65 | - | - |
| 132 | `132-bit-and.c` | bitwise | PASS | **PASS** | 65 | - | - |
| 133 | `133-logical-and.c` | arith-promotion | PASS | **PASS** | 123 | - | - |
| 134 | `134-ternary-nested.c` | arith-promotion | PASS | **PASS** | 112 | - | - |
| 135 | `135-inc-pre.c` | arith-promotion | PASS | **PASS** | 96 | - | - |
| 136 | `136-dec-post.c` | arith-promotion | PASS | **PASS** | 99 | - | - |
| 137 | `137-comp-and.c` | bitwise | PASS | **PASS** | 109 | - | - |
| 138 | `138-comp-or.c` | bitwise | PASS | **PASS** | 109 | - | - |
| 139 | `139-neg-unary.c` | arith-promotion | PASS | **PASS** | 76 | - | - |
| 140 | `140-addr-local.c` | pointer | PASS | **PASS** | 106 | - | - |
| 141 | `141-3d-decl.c` | multi-array | PASS | **PASS** | 110 | - | - |
| 142 | `142-const-str-idx.c` | string-literal | PASS | **PASS** | 91 | - | - |
| 143 | `143-nested-call.c` | func-pointer | PASS | **PASS** | 159 | - | - |
| 144 | `144-enum-basic.c` | type-decl | FAIL | **PASS** | 74 | - | - |
| 145 | `145-nested-struct.c` | struct-member | FAIL | **PASS** | 113 | - | - |
| 146 | `146-fn-macro.c` | preprocessor | PASS | **PASS** | 65 | rc=3 expect=3 | - |
| 147 | `147-const-ptr.c` | const-semantics | FAIL | **PASS** | 92 | - | - |
| 148 | `148-anon-enum.c` | type-decl | FAIL | **PASS** | 74 | - | - |
| 149 | `149-typedef-array.c` | type-decl | FAIL | **PASS** | 121 | - | - |
| 150 | `150-union.c` | struct-member | PASS | **PASS** | 74 | - | - |
| 151 | `151-bitfield.c` | struct-member | PASS | **PASS** | 74 | - | - |
| 152 | `152-comma.c` | arith-promotion | PASS | **PASS** | 84 | - | - |
| 153 | `153-ge.c` | arith-promotion | PASS | **PASS** | 71 | - | - |
| 154 | `154-le.c` | arith-promotion | PASS | **PASS** | 71 | - | - |
| 155 | `155-ne.c` | arith-promotion | PASS | **PASS** | 71 | - | - |
| 156 | `156-logical-not.c` | arith-promotion | PASS | **PASS** | 64 | - | - |
| 157 | `157-ptr-sub.c` | pointer | PASS | **PASS** | 128 | - | - |
| 158 | `158-addr-array.c` | pointer | PASS | **PASS** | 73 | - | - |
| 159 | `159-func-retptr.c` | pointer | PASS | **PASS** | 116 | - | - |
| 160 | `160-void-func.c` | func-pointer | PASS | **PASS** | 79 | - | - |
| 161 | `161-const-global.c` | const-semantics | PASS | **PASS** | 62 | - | - |
| 162 | `162-struct-array-global.c` | struct-member | PASS | **PASS** | 114 | - | - |
| 163 | `163-global-array-init.c` | init-list | PASS | **PASS** | 87 | - | - |
| 164 | `164-div.c` | arith-promotion | PASS | **PASS** | 68 | - | - |
| 165 | `165-mod.c` | arith-promotion | PASS | **PASS** | 70 | - | - |
| 166 | `166-add-assign.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 167 | `167-sub-assign.c` | arith-promotion | PASS | **PASS** | 109 | - | - |
| 168 | `168-mul-assign.c` | arith-promotion | PASS | **PASS** | 108 | - | - |
| 169 | `169-div-assign.c` | arith-promotion | PASS | **PASS** | 110 | - | - |
| 170 | `170-char-escape.c` | string-literal | PASS | **PASS** | 75 | - | - |
| 171 | `171-str-concat.c` | string-literal | FAIL | **PASS** | 146 | - | - |
| 172 | `172-multi-decl.c` | arith-promotion | PASS | **PASS** | 128 | - | - |
| 173 | `173-nested-block.c` | control-flow | PASS | **PASS** | 125 | - | - |
| 174 | `174-recursion.c` | control-flow | PASS | **PASS** | 161 | - | - |
| 175 | `175-short.c` | arith-promotion | PASS | **PASS** | 77 | - | - |
| 176 | `176-uchar.c` | char-signedness | PASS | **PASS** | 75 | - | - |
| 177 | `177-schar.c` | char-signedness | PASS | **PASS** | 77 | - | - |
| 178 | `178-array-param-1d.c` | array-decay | PASS | **PASS** | 156 | - | - |
| 179 | `179-double-ptr.c` | pointer | PASS | **PASS** | 110 | - | - |
| 180 | `180-neg-const.c` | arith-promotion | PASS | **PASS** | 76 | - | - |
| 181 | `181-nested-ternary.c` | arith-promotion | PASS | **PASS** | 153 | - | - |
| 182 | `182-array-size1.c` | array-decay | PASS | **PASS** | 108 | - | - |
| 183 | `183-global-scalar2.c` | init-list | PASS | **PASS** | 71 | - | - |
| 184 | `184-static-local-counter.c` | type-decl | PASS | **PASS** | 107 | - | - |
| 185 | `185-char-array-str.c` | string-literal | PASS | **PASS** | 131 | - | - |
| 186 | `186-long.c` | arith-promotion | PASS | **PASS** | 74 | - | - |
| 187 | `187-shift-left.c` | bitwise | PASS | **PASS** | 67 | - | - |
| 188 | `188-compare-chain.c` | arith-promotion | PASS | **PASS** | 174 | - | - |
| 189 | `189-struct-pass.c` | struct-member | PASS | **PASS** | 123 | - | - |
| 190 | `190-for-if.c` | control-flow | PASS | **PASS** | 270 | - | - |
| 191 | `191-char-sub.c` | char-signedness | PASS | **PASS** | 105 | - | - |
| 192 | `192-uint.c` | arith-promotion | PASS | **PASS** | 85 | - | - |
| 193 | `193-array-of-ptr.c` | array-decay | PASS | **PASS** | 124 | - | - |
| 194 | `194-global-two.c` | init-list | PASS | **PASS** | 77 | - | - |
| 195 | `195-str-char-assign.c` | string-literal | PASS | **PASS** | 187 | - | - |
| 196 | `196-local-block-fn.c` | func-pointer | PASS | **PASS** | 94 | - | - |
| 197 | `197-global-char-array.c` | string-literal | PASS | **PASS** | 86 | - | - |
| 198 | `198-ptr-local-init.c` | pointer | PASS | **PASS** | 92 | - | - |
| 199 | `199-array-mul-init.c` | init-list | PASS | **PASS** | 136 | - | - |
| 200 | `200-comp-mod.c` | arith-promotion | PASS | **PASS** | 112 | - | - |
| 201 | `201-short-array.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 202 | `202-char-eq.c` | string-literal | PASS | **PASS** | 71 | - | - |
| 203 | `203-static-global-array.c` | type-decl | PASS | **PASS** | 83 | - | - |
| 204 | `204-comp-xor.c` | bitwise | PASS | **PASS** | 109 | - | - |
| 205 | `205-for-while-nest.c` | control-flow | PASS | **PASS** | 285 | - | - |
| 206 | `206-do-while-nest.c` | control-flow | PASS | **PASS** | 270 | - | - |
| 207 | `207-if-else-chain.c` | control-flow | PASS | **PASS** | 161 | - | - |
| 208 | `208-multi-return.c` | func-pointer | PASS | **PASS** | 135 | - | - |
| 209 | `209-goto-backward.c` | control-flow | PASS | **PASS** | 194 | - | - |
| 210 | `210-ptr-minus-assign.c` | pointer | PASS | **PASS** | 151 | - | - |
| 211 | `211-ptr-sub-compare.c` | pointer | PASS | **PASS** | 139 | - | - |
| 212 | `212-addr-star-combo.c` | pointer | PASS | **PASS** | 90 | - | - |
| 213 | `213-sizeof-struct.c` | sizeof | PASS | **PASS** | 56 | - | - |
| 214 | `214-sizeof-long.c` | sizeof | PASS | **PASS** | 56 | - | - |
| 215 | `215-shift-chain.c` | bitwise | PASS | **PASS** | 78 | - | - |
| 216 | `216-bit-chain.c` | bitwise | PASS | **PASS** | 83 | - | - |
| 217 | `217-enum-arith.c` | type-decl | PASS | **PASS** | 65 | - | - |
| 218 | `218-include-ifcond.c` | preprocessor | PASS | **PASS** | 94 | - | - |
| 219 | `219-include-ifdef.c` | preprocessor | PASS | **PASS** | 83 | - | - |
| 220 | `220-static-local-multi.c` | init-list | PASS | **PASS** | 111 | - | - |
| 221 | `221-escape-tab.c` | string-literal | PASS | **PASS** | 75 | - | - |
| 222 | `222-escape-null.c` | string-literal | PASS | **PASS** | 131 | - | - |
| 223 | `223-escape-backslash.c` | string-literal | PASS | **PASS** | 75 | - | - |
| 224 | `224-string-escape.c` | string-literal | PASS | **PASS** | 131 | - | - |
| 225 | `225-ptr-deref-chain.c` | pointer | PASS | **PASS** | 137 | - | - |
| 226 | `226-array-index-expr.c` | array-decay | PASS | **PASS** | 163 | - | - |
| 227 | `227-two-dim-wr.c` | multi-array | PASS | **PASS** | 237 | - | - |
| 228 | `228-func-two-ptr.c` | func-pointer | PASS | **PASS** | 152 | - | - |
| 229 | `229-static-local-var.c` | type-decl | PASS | **PASS** | 71 | - | - |
| 230 | `230-global-array-mul.c` | init-list | PASS | **PASS** | 112 | - | - |
| 231 | `231-char-array-initlist.c` | char-signedness | PASS | **PASS** | 74 | - | - |
| 232 | `232-char-array-write.c` | array-decay | PASS | **PASS** | 97 | - | - |
| 233 | `233-unsigned-array.c` | init-list | PASS | **PASS** | 83 | - | - |
| 234 | `234-short-global-array.c` | arith-promotion | PASS | **PASS** | 80 | - | - |
| 235 | `235-nested-ternary-2.c` | arith-promotion | PASS | **PASS** | 153 | - | - |
| 236 | `236-compound-chain.c` | arith-promotion | PASS | **PASS** | 141 | - | - |
| 237 | `237-compare-ne.c` | arith-promotion | PASS | **PASS** | 71 | - | - |
| 238 | `238-compare-le.c` | arith-promotion | PASS | **PASS** | 107 | - | - |
| 239 | `239-logical-not-2.c` | arith-promotion | PASS | **PASS** | 64 | - | - |
| 240 | `240-bit-xor-assign.c` | bitwise | PASS | **PASS** | 109 | - | - |
| 241 | `241-shift-right-var.c` | bitwise | PASS | **PASS** | 85 | - | - |
| 242 | `242-ptr-init-mid.c` | pointer | PASS | **PASS** | 112 | - | - |
| 243 | `243-struct-two-member.c` | struct-member | PASS | **PASS** | 115 | - | - |
| 244 | `244-void-call-chain.c` | func-pointer | PASS | **PASS** | 102 | - | - |
| 245 | `245-array-pass-back.c` | array-decay | PASS | **PASS** | 163 | - | - |
| 246 | `246-nested-block-2.c` | control-flow | PASS | **PASS** | 134 | - | - |
| 247 | `247-typedef-int-alias.c` | type-decl | PASS | **PASS** | 74 | - | - |
| 248 | `248-typedef-fptr.c` | type-decl | PASS | **PASS** | 56 | - | - |
| 249 | `249-struct-array-global.c` | struct-member | PASS | **PASS** | 114 | - | - |
| 250 | `250-struct-array-travel.c` | struct-member | PASS | **PASS** | 192 | - | - |
| 251 | `251-struct-ptr-arrow.c` | struct-member | FAIL | **PASS** | 84 | - | - |
| 252 | `252-sizeof-ptr.c` | sizeof | FAIL | **PASS** | 56 | - | - |
| 253 | `253-sizeof-array-elem.c` | sizeof | FAIL | **PASS** | 56 | - | - |
| 254 | `254-global-struct-init.c` | struct-member | FAIL | **PASS** | 83 | - | - |
| 255 | `255-const-array-ptr.c` | const-semantics | FAIL | **PASS** | 93 | - | - |
| 256 | `256-ptr-to-struct-array.c` | pointer | FAIL | **PASS** | 122 | - | - |
| 257 | `257-sizeof-double.c` | arith-promotion | FAIL | **PASS** | 56 | - | - |
| 258 | `258-two-dim-global-brace.c` | multi-array | FAIL | **PASS** | 108 | - | - |
| 259 | `259-ptr-eq-2.c` | pointer | PASS | **PASS** | 109 | - | - |
| 260 | `260-ptr-add-step.c` | pointer | PASS | **PASS** | 134 | - | - |
| 261 | `261-star-addr.c` | pointer | PASS | **PASS** | 74 | - | - |
| 262 | `262-sizeof-char-arr.c` | sizeof | PASS | **PASS** | 116 | - | - |
| 263 | `263-sizeof-uchar.c` | sizeof | PASS | **PASS** | 56 | - | - |
| 264 | `264-multi-bit.c` | bitwise | PASS | **PASS** | 98 | - | - |
| 265 | `265-shift-left-var.c` | bitwise | PASS | **PASS** | 85 | - | - |
| 266 | `266-enum-gap-2.c` | type-decl | PASS | **PASS** | 56 | - | - |
| 267 | `267-preproc-object-arith.c` | preprocessor | PASS | **PASS** | 65 | - | - |
| 268 | `268-include-guard.c` | preprocessor | PASS | **PASS** | 60 | - | - |
| 269 | `269-static-global-2.c` | type-decl | PASS | **PASS** | 87 | - | - |
| 270 | `270-global-char-init.c` | string-literal | PASS | **PASS** | 86 | - | - |
| 271 | `271-string-char-write.c` | string-literal | PASS | **PASS** | 157 | - | - |
| 272 | `272-const-read.c` | const-semantics | PASS | **PASS** | 71 | - | - |
| 273 | `273-int-array-global.c` | init-list | PASS | **PASS** | 115 | - | - |
| 274 | `274-func-return-void.c` | func-pointer | PASS | **PASS** | 79 | - | - |
| 275 | `275-local-array-two.c` | init-list | PASS | **PASS** | 135 | - | - |
| 276 | `276-char-subscript.c` | string-literal | PASS | **PASS** | 161 | - | - |
| 277 | `277-unsigned-compare.c` | arith-promotion | PASS | **PASS** | 83 | - | - |
| 278 | `278-long-arith.c` | arith-promotion | PASS | **PASS** | 71 | - | - |
| 279 | `279-long-long-2.c` | arith-promotion | PASS | **PASS** | 66 | - | - |
| 280 | `280-nested-call-2.c` | func-pointer | PASS | **PASS** | 151 | - | - |
| 281 | `281-array-ptr-decay.c` | array-decay | PASS | **PASS** | 139 | - | - |
| 282 | `282-struct-copy-arg.c` | struct-member | PASS | **PASS** | 119 | - | - |
| 283 | `283-if-nested.c` | control-flow | PASS | **PASS** | 142 | - | - |
| 284 | `284-for-two-var.c` | control-flow | PASS | **PASS** | 204 | - | - |
| 285 | `285-do-while-expr.c` | control-flow | PASS | **PASS** | 189 | - | - |
| 286 | `286-goto-label-end.c` | control-flow | PASS | **PASS** | 110 | - | - |
| 287 | `287-compound-or.c` | bitwise | PASS | **PASS** | 109 | - | - |
| 288 | `288-compound-and.c` | bitwise | PASS | **PASS** | 109 | - | - |
| 289 | `289-neg-array.c` | init-list | PASS | **PASS** | 83 | - | - |
| 290 | `290-char-const-neg.c` | char-signedness | PASS | **PASS** | 77 | - | - |
| 291 | `291-ptr-local-2.c` | pointer | PASS | **PASS** | 101 | - | - |
| 292 | `292-array-size2.c` | array-decay | PASS | **PASS** | 108 | - | - |
| 293 | `293-global-scalar-mut.c` | init-list | PASS | **PASS** | 76 | - | - |
| 294 | `294-const-ptr-read.c` | pointer | PASS | **PASS** | 92 | - | - |
| 295 | `295-str-idx.c` | string-literal | PASS | **PASS** | 81 | - | - |
| 296 | `296-int-const-array.c` | init-list | PASS | **PASS** | 112 | - | - |
| 297 | `297-union-read.c` | struct-member | PASS | **PASS** | 76 | - | - |
| 298 | `298-union-char.c` | struct-member | PASS | **PASS** | 77 | - | - |
| 299 | `299-bitfield-2.c` | struct-member | PASS | **PASS** | 92 | - | - |
| 300 | `300-array-of-ptr-2.c` | array-decay | PASS | **PASS** | 103 | - | - |
| 301 | `301-float-literal-f.c` | float | PASS | **PASS** | 159 | rc=6 expect=6 | - |
| 302 | `302-double-arith.c` | double | PASS | **PASS** | 490 | rc=25 expect=25 | - |
| 303 | `303-float-arith.c` | float | PASS | **PASS** | 305 | rc=35 expect=35 | - |
| 304 | `304-double-div.c` | double | PASS | **PASS** | 267 | rc=25 expect=25 | - |
| 305 | `305-unary-neg-fp.c` | float | PASS | **PASS** | 324 | rc=5 expect=5 | - |
| 306 | `306-mixed-promotion.c` | float | PASS | **PASS** | 423 | rc=110 expect=110 | - |
| 307 | `307-double-cmp-all.c` | double | PASS | **PASS** | 935 | rc=127 expect=127 | - |
| 308 | `308-float-cmp-mixed.c` | float | PASS | **PASS** | 402 | rc=7 expect=7 | - |
| 309 | `309-int-double-conv.c` | double | PASS | **PASS** | 357 | rc=207 expect=207 | - |
| 310 | `310-int-float-conv.c` | float | PASS | **PASS** | 185 | rc=4 expect=4 | - |
| 311 | `311-double-fn-args.c` | float | PASS | **PASS** | 390 | rc=27 expect=27 | - |
| 312 | `312-float-fn-args.c` | float | PASS | **PASS** | 225 | rc=25 expect=25 | - |
| 313 | `313-global-double.c` | double | PASS | **PASS** | 274 | rc=23 expect=23 | - |
| 314 | `314-double-array-ptr.c` | double | PASS | **PASS** | 453 | rc=12 expect=12 | - |
| 315 | `315-float-ptr-deref.c` | float | PASS | **PASS** | 305 | rc=12 expect=12 | - |
| 316 | `316-struct-fp-member.c` | struct-member | PASS | **PASS** | 409 | rc=35 expect=35 | - |
| 317 | `317-struct-fp-ptr.c` | struct-member | PASS | **PASS** | 359 | rc=20 expect=20 | - |
| 318 | `318-compound-double.c` | double | PASS | **PASS** | 549 | rc=150 expect=150 | - |
| 319 | `319-inc-dec-fp.c` | float | PASS | **PASS** | 590 | rc=50 expect=50 | - |
| 320 | `320-ternary-fp.c` | double | PASS | **PASS** | 325 | rc=7 expect=7 | - |
| 321 | `321-logical-fp.c` | double | PASS | **PASS** | 430 | rc=7 expect=7 | - |
| 322 | `322-casts-fp.c` | float | PASS | **PASS** | 409 | rc=67 expect=67 | - |
| 323 | `323-sizeof-fp.c` | float | PASS | **PASS** | 94 | rc=484 expect=484 | - |
| 324 | `324-double-scientific.c` | double | PASS | **PASS** | 378 | rc=13 expect=13 | - |
| 325 | `325-float-h-consts.c` | headers | PASS | **PASS** | 436 | rc=7 expect=7 | - |
| 326 | `326-double-mixed-args.c` | float | PASS | **PASS** | 546 | rc=13 expect=13 | - |
| 327 | `327-recursion-fp.c` | double | PASS | **PASS** | 296 | rc=15 expect=15 | - |
| 328 | `328-double-precision.c` | double | PASS | **PASS** | 267 | rc=1000 expect=1000 | - |
| 329 | `329-stdnoreturn-include.c` | headers | PASS | **PASS** | 115 | rc=5 expect=5 | - |
| 330 | `330-noreturn-direct.c` | headers | PASS | **PASS** | 115 | rc=6 expect=6 | - |
| 331 | `331-noreturn-no-include.c` | headers | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/331-noreturn-no-include.c:7: |
| 332 | `332-neg-fp-modulo.c` | float | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/332-neg-fp-modulo.c:7: bad o |
| 333 | `333-neg-fp-bitwise.c` | float | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/333-neg-fp-bitwise.c:7: bad  |
| 334 | `334-float-rounding.c` | float | PASS | **PASS** | 197 | rc=100 expect=100 | - |
| 335 | `335-double-5args.c` | float | PASS | **PASS** | 486 | rc=16 expect=16 | - |
| 336 | `336-float-array-init.c` | float | PASS | **PASS** | 314 | rc=12 expect=12 | - |
| 337 | `337-double-array-init.c` | double | PASS | **PASS** | 347 | rc=16 expect=16 | - |
| 338 | `338-global-double-int-init.c` | double | PASS | **PASS** | 186 | rc=10 expect=10 | - |
| 339 | `339-global-double-neg-int.c` | double | PASS | **PASS** | 186 | rc=3 expect=3 | - |
| 340 | `340-global-double-array-int.c` | double | PASS | **PASS** | 294 | rc=30 expect=30 | - |
| 341 | `341-global-float-array-int.c` | float | PASS | **PASS** | 233 | rc=12 expect=12 | - |
| 342 | `342-global-float-int-init.c` | float | PASS | **PASS** | 151 | rc=9 expect=9 | - |
| 343 | `343-unsigned-cmp.c` | unsigned | PASS | **PASS** | 111 | rc=42 expect=42 | - |
| 344 | `344-unsigned-div.c` | unsigned | PASS | **PASS** | 142 | rc=42 expect=42 | - |
| 345 | `345-unsigned-shr.c` | unsigned | PASS | **PASS** | 122 | rc=42 expect=42 | - |
| 346 | `346-unsigned-promotion.c` | unsigned | PASS | **PASS** | 131 | rc=42 expect=42 | - |
| 347 | `347-ternary-int-double.c` | double | PASS | **PASS** | 260 | rc=5 expect=5 | - |
| 348 | `348-double-nan-cmp.c` | double | PASS | **PASS** | 774 | rc=42 expect=42 | - |
| 349 | `349-iso646-all-aliases.c` | headers | PASS | **PASS** | 569 | rc=42 expect=42 | - |
| 350 | `350-iso646-no-include.c` | headers | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/350-iso646-no-include.c:9: e |
| 351 | `351-stdalign-no-include.c` | headers | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/351-stdalign-no-include.c:8: |
| 352 | `352-iso646-alias-not-id.c` | headers | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/352-iso646-alias-not-id.c:26 |
| 353 | `353-pp-paste-fn-ident.c` | preprocessor | PASS | **PASS** | 62 | rc=42 expect=42 | - |
| 354 | `354-pp-paste-suffix.c` | preprocessor | PASS | **PASS** | 62 | rc=7 expect=7 | - |
| 355 | `355-pp-paste-number.c` | preprocessor | PASS | **PASS** | 74 | rc=1234 expect=1234 | - |
| 356 | `356-pp-paste-object.c` | preprocessor | PASS | **PASS** | 74 | rc=12 expect=12 | - |
| 357 | `357-rt-str-mem-atoi.c` | runtime | PASS | **PASS** | 12673 | rc=42 expect=42 | - |
| 358 | `358-rt-search.c` | runtime | PASS | **PASS** | 12529 | rc=42 expect=42 | - |
| 359 | `359-rt-snprintf.c` | runtime | PASS | **PASS** | 12645 | rc=42 expect=42 | - |
| 360 | `360-rt-memmove-atoi.c` | runtime | PASS | **PASS** | 12479 | rc=42 expect=42 | - |
| 361 | `361-array-2d-local-decl.c` | multi-array | PASS | **PASS** | 131 | rc=120 expect=120 | - |
| 362 | `362-array-size-const-expr.c` | array-decay | PASS | **PASS** | 97 | rc=9 expect=9 | - |
| 363 | `363-multi-pointer-local.c` | type-decl | PASS | **PASS** | 86 | rc=42 expect=42 | - |
| 364 | `364-multi-pointer-global.c` | type-decl | PASS | **PASS** | 92 | rc=42 expect=42 | - |
| 365 | `365-const-pointer-increment.c` | type-decl | PASS | **PASS** | 212 | rc=108 expect=108 | - |
| 366 | `366-bare-struct-tag-param.c` | struct-member | PASS | **PASS** | 144 | rc=7 expect=7 | - |
| 367 | `367-bare-struct-tag-ptr-param.c` | struct-member | PASS | **PASS** | 137 | rc=7 expect=7 | - |
| 368 | `368-struct-byval-8b.c` | struct-member | PASS | **PASS** | 162 | rc=12 expect=12 | - |
| 369 | `369-struct-byval-12b.c` | struct-member | PASS | **PASS** | 205 | rc=9 expect=9 | - |
| 370 | `370-struct-byval-16b.c` | struct-member | PASS | **PASS** | 248 | rc=10 expect=10 | - |
| 371 | `371-struct-byval-24b.c` | struct-member | PASS | **PASS** | 262 | rc=12 expect=12 | - |
| 372 | `372-struct-byval-nested.c` | struct-member | PASS | **PASS** | 260 | rc=10 expect=10 | - |
| 373 | `373-struct-byval-array-member.c` | struct-member | PASS | **PASS** | 283 | rc=6 expect=6 | - |
| 374 | `374-union-byval.c` | struct-member | PASS | **PASS** | 119 | rc=42 expect=42 | - |
| 375 | `375-struct-byval-no-mutate.c` | struct-member | PASS | **PASS** | 183 | rc=5 expect=5 | - |
| 376 | `376-struct-assign-8b.c` | struct-member | PASS | **PASS** | 141 | rc=12 expect=12 | - |
| 377 | `377-struct-assign-16b-global.c` | struct-member | PASS | **PASS** | 242 | rc=10 expect=10 | - |
| 378 | `378-struct-assign-nested.c` | struct-member | PASS | **PASS** | 198 | rc=6 expect=6 | - |
| 379 | `379-union-assign.c` | struct-member | PASS | **PASS** | 98 | rc=42 expect=42 | - |
| 380 | `380-struct-assign-24b.c` | struct-member | PASS | **PASS** | 249 | rc=12 expect=12 | - |
| 381 | `381-struct-ret-8b-dot.c` | struct-member | PASS | **PASS** | 173 | rc=3 expect=3 | - |
| 382 | `382-struct-ret-16b-dot.c` | struct-member | PASS | **PASS** | 269 | rc=9 expect=9 | - |
| 383 | `383-struct-ret-24b-dot.c` | struct-member | PASS | **PASS** | 323 | rc=10 expect=10 | - |
| 384 | `384-struct-ret-nested.c` | struct-member | PASS | **PASS** | 206 | rc=3 expect=3 | - |
| 385 | `385-struct-ret-array-member.c` | struct-member | PASS | **PASS** | 272 | rc=9 expect=9 | - |
| 386 | `386-struct-ret-two-calls.c` | struct-member | PASS | **PASS** | 215 | rc=9 expect=9 | - |
| 387 | `387-struct-assign-call-8b.c` | struct-member | PASS | **PASS** | 219 | rc=7 expect=7 | - |
| 388 | `388-struct-assign-call-16b.c` | struct-member | PASS | **PASS** | 285 | rc=5 expect=5 | - |
| 389 | `389-struct-assign-call-24b.c` | struct-member | PASS | **PASS** | 351 | rc=12 expect=12 | - |
| 390 | `390-struct-assign-call-nested.c` | struct-member | PASS | **PASS** | 240 | rc=3 expect=3 | - |
| 391 | `391-struct-assign-call-two-vars.c` | struct-member | PASS | **PASS** | 301 | rc=18 expect=18 | - |
| 392 | `392-scalar-assign-call-regress.c` | struct-member | PASS | **PASS** | 134 | rc=7 expect=7 | - |
| 393 | `393-struct-member-arg.c` | struct-member | PASS | **PASS** | 146 | rc=7 expect=7 | - |
| 394 | `394-struct-bare-arg-regress.c` | struct-member | PASS | **PASS** | 162 | rc=12 expect=12 | - |
| 395 | `395-struct-ret-deep-chain-2lvl.c` | struct-member | PASS | **PASS** | 212 | rc=4 expect=4 | - |
| 396 | `396-struct-ret-deep-chain-3lvl.c` | struct-member | PASS | **PASS** | 182 | rc=9 expect=9 | - |
| 397 | `397-struct-ret-deep-chain-siblings.c` | struct-member | PASS | **PASS** | 254 | rc=10 expect=10 | - |
| 398 | `398-struct-var-init.c` | struct-member | PASS | **PASS** | 141 | rc=12 expect=12 | - |
| 399 | `399-struct-call-init.c` | struct-member | PASS | **PASS** | 219 | rc=7 expect=7 | - |
| 400 | `400-struct-chain-assign.c` | struct-member | PASS | **PASS** | 199 | rc=24 expect=24 | - |
| 401 | `401-scalar-chain-assign.c` | arith-promotion | PASS | **PASS** | 126 | rc=33 expect=33 | - |
| 402 | `402-pp-cond-skip-define.c` | preprocessor | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/402-pp-cond-skip-define.c:7: |
| 403 | `403-va-mixed-pointer-int.c` | variadic | PASS | **PASS** | 12461 | rc=7 expect=7 | - |
| 404 | `404-fptr-array-num-index.c` | function-pointer | PASS | **PASS** | 256 | rc=41 expect=41 | - |
| 405 | `405-designated-initializer.c` | initializer | PASS | **PASS** | 107 | rc=5 expect=5 | - |
| 406 | `406-compound-literal.c` | initializer | PASS | **PASS** | 105 | rc=2 expect=2 | - |
| 407 | `407-designated-nested.c` | initializer | PASS | **PASS** | 235 | rc=10 expect=10 | - |
| 408 | `408-compound-literal-addr.c` | initializer | PASS | **PASS** | 162 | rc=45 expect=45 | - |
| 409 | `409-fptr-param.c` | function-pointer | PASS | **PASS** | 376 | rc=17 expect=17 | - |
| 410 | `410-designated-struct-array.c` | initializer | PASS | **PASS** | 170 | rc=5 expect=5 | - |
| 411 | `411-deep-nested-paren.c` | boundary | PASS | **PASS** | 233 | - | - |
| 412 | `412-array-3d-flat.c` | boundary | PASS | **PASS** | 311 | - | - |
| 413 | `413-long-id-string-escape.c` | boundary | PASS | **PASS** | 308 | - | - |
| 414 | `414-big-switch.c` | boundary | PASS | **PASS** | 366 | - | - |
| 415 | `415-deep-struct-chain.c` | boundary | PASS | **PASS** | 191 | - | - |
| 416 | `416-struct-in-union.c` | boundary | PASS | **PASS** | 113 | - | - |
| 417 | `417-typedef-chain.c` | boundary | PASS | **PASS** | 101 | - | - |
| 418 | `418-bitfield-boundary.c` | boundary | PASS | **PASS** | 152 | - | - |
| 419 | `419-unsigned-wrap-shift.c` | boundary | PASS | **PASS** | 143 | - | - |
| 420 | `420-fptr-table.c` | boundary | PASS | **PASS** | 380 | - | - |
| 421 | `421-macro-nested-if.c` | boundary | PASS | **PASS** | 84 | - | - |
| 422 | `422-union-array.c` | boundary | PASS | **PASS** | 233 | - | - |
| 423 | `423-nested-call-expr.c` | boundary | PASS | **PASS** | 234 | - | - |
| 424 | `424-nested-block-shadow.c` | boundary | PASS | **PASS** | 224 | - | - |
| 425 | `425-pointer-array.c` | boundary | PASS | **PASS** | 284 | - | - |
| 426 | `426-struct-array-init.c` | boundary | PASS | **PASS** | 201 | - | - |
| 427 | `427-union-struct-member.c` | boundary | PASS | **PASS** | 113 | - | - |
| 428 | `428-macro-cube.c` | boundary | PASS | **PASS** | 76 | - | - |
| 429 | `429-string-escapes.c` | boundary | PASS | **PASS** | 308 | - | - |
| 430 | `430-typedef-struct-tag.c` | boundary | PASS | **PASS** | 113 | - | - |
| 431 | `431-char-array-escape-init.c` | boundary | PASS | **PASS** | 155 | - | - |
| 432 | `432-reject-missing-semi.c` | diagnostic | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/432-reject-missing-semi.c:10 |
| 433 | `433-reject-unknown-type.c` | diagnostic | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/433-reject-unknown-type.c:9: |
| 434 | `434-reject-unmatched-rbrace.c` | diagnostic | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/434-reject-unmatched-rbrace. |
| 435 | `435-long-identifier-40.c` | boundary | PASS | **PASS** | 121 | rc=42 expect=42 | - |
| 436 | `436-self-ref-struct-list.c` | struct-member | PASS | **PASS** | 200 | rc=3 expect=3 | - |
| 437 | `437-global-struct-string-init.c` | initializer | PASS | **PASS** | 114 | rc=3 expect=3 | - |
| 438 | `438-global-struct-array-string.c` | initializer | PASS | **PASS** | 248 | rc=13 expect=13 | - |
| 439 | `439-nested-brace-3d.c` | initializer | PASS | **PASS** | 203 | rc=9 expect=9 | - |
| 440 | `440-long-typedef-label-name.c` | boundary | PASS | **PASS** | 94 | rc=7 expect=7 | - |
| 441 | `441-reject-identifier-too-long.c` | diagnostic | PASS | **PASS** | 0 | compile-reject | cc: /home/user/wt/batch4/tests/cc_conformance/cases/441-reject-identifier-too-lo |
| 442 | `442-global-struct-short-load.c` | initializer | PASS | **PASS** | 81 | rc=340 expect=340 | - |
| 443 | `443-struct-short-sign-extend.c` | initializer | PASS | **PASS** | 83 | rc=407 expect=407 | - |
| 444 | `444-global-struct-double-member.c` | initializer | PASS | **PASS** | 470 | rc=25 expect=25 | - |
| 445 | `445-double-pointer-chain.c` | struct-member | PASS | **PASS** | 285 | rc=18 expect=18 | - |
