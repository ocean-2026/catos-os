#!/usr/bin/env python3
"""gen_cases.py -- materialize the cc_conformance baseline cases (B5/M1a).

Writes one .c per case into tests/cc_conformance/cases/.  Each case carries a
header comment with category / baseline / feature so run.py and README can
classify it without parsing C.

baseline tags:
  PASS  -- expected to be accepted by the current cc subset (compile-level)
  FAIL  -- exercises a feature cc does not implement yet (B3 batch gap)
  SEMI  -- compiles, but the semantic property is NOT enforced/verified yet

This generator is host-only: it never invokes QEMU and never builds a .ce.
"""
import os

HERE = os.path.dirname(os.path.abspath(__file__))
CASES = os.path.join(HERE, "cases")

# (file, category, baseline, feature, body)
CASES_DEF = [
    # ---- A. 整型提升与常规算术转换 (B3 第一批/现状核心) ---------------------
    ("001-arith-add.c", "arith-promotion", "PASS", "整数加法 int+int",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3; int b = 4;\n"
     "    int c = a + b;\n"
     "    return c;\n"
     "}\n"),
    ("002-arith-sub.c", "arith-promotion", "PASS", "整数减法",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 10; int b = 4;\n"
     "    return a - b;\n"
     "}\n"),
    ("003-arith-mul.c", "arith-promotion", "PASS", "整数乘法",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 6; int b = 7;\n"
     "    return a * b;\n"
     "}\n"),
    ("004-arith-div.c", "arith-promotion", "PASS", "有符号整数除法 idiv",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 17; int b = 5;\n"
     "    return a / b;\n"
     "}\n"),
    ("005-arith-mod.c", "arith-promotion", "PASS", "取模 %",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 17; int b = 5;\n"
     "    return a % b;\n"
     "}\n"),
    ("006-arith-char-promote.c", "arith-promotion", "PASS", "char 提升到 int 再参与运算",
     "int ce_main(int argc, char **argv) {\n"
     "    char c = 'a';\n"
     "    int r = c + 1;\n"
     "    return r;\n"
     "}\n"),
    ("007-arith-unsigned.c", "arith-promotion", "PASS", "unsigned int 算术转换",
     "int ce_main(int argc, char **argv) {\n"
     "    unsigned u = 10u;\n"
     "    int r = u - 3;\n"
     "    return r;\n"
     "}\n"),
    ("008-bit-and.c", "arith-promotion", "PASS", "按位与 &",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 12; int b = 10;\n"
     "    return a & b;\n"
     "}\n"),
    ("009-bit-or.c", "arith-promotion", "PASS", "按位或 |",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 12; int b = 10;\n"
     "    return a | b;\n"
     "}\n"),
    ("010-bit-xor.c", "arith-promotion", "PASS", "按位异或 ^",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 12; int b = 10;\n"
     "    return a ^ b;\n"
     "}\n"),
    ("011-shl.c", "arith-promotion", "PASS", "左移 <<",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3;\n"
     "    return a << 2;\n"
     "}\n"),
    ("012-cmp-eq.c", "arith-promotion", "PASS", "相等比较 ==",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3; int b = 3;\n"
     "    return a == b;\n"
     "}\n"),
    ("013-ternary.c", "arith-promotion", "PASS", "条件表达式 ?:",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 2; int b = 5;\n"
     "    return a > b ? a : b;\n"
     "}\n"),
    ("014-logical-and.c", "arith-promotion", "PASS", "逻辑与 &&",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 1; int b = 0;\n"
     "    return a && b;\n"
     "}\n"),

    # ---- B. 64 位整型 (B3 第一批缺口) --------------------------------------
    ("015-long-type.c", "int64", "PASS", "long 类型声明（i386 ILP32，long 为 32 位）",
     "int ce_main(int argc, char **argv) {\n"
     "    long x = 1;\n"
     "    return (int)x;\n"
     "}\n"),
    ("016-long-long.c", "int64", "FAIL", "long long 64 位整型",
     "int ce_main(int argc, char **argv) {\n"
     "    long long x = 1;\n"
     "    return (int)x;\n"
     "}\n"),
    ("017-unsigned-long-long.c", "int64", "FAIL", "unsigned long long",
     "int ce_main(int argc, char **argv) {\n"
     "    unsigned long long x = 1;\n"
     "    return (int)x;\n"
     "}\n"),
    ("018-long-arith.c", "int64", "PASS", "long 算术表达式（32 位）",
     "int ce_main(int argc, char **argv) {\n"
     "    long a = 1; long b = 2;\n"
     "    return (int)(a + b);\n"
     "}\n"),
    ("019-int64-typedef.c", "int64", "PASS",
     "<stdint.h> 定宽 typedef（int32_t/uint16_t/int8_t；int64_t 仍属 B3-1）",
     "#include <stdint.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int32_t x = 0; uint16_t y = 1; int8_t z = 2;\n"
     "    return (int)(x + y + z);\n"
     "}\n"),

    # ---- C. union (B3 第三批缺口) ------------------------------------------
    ("020-union-decl.c", "union", "FAIL", "union 类型声明",
     "union u { int a; char b; };\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"),
    ("021-union-var.c", "union", "FAIL", "union 变量与成员访问",
     "int ce_main(int argc, char **argv) {\n"
     "    union u { int a; char b; } v;\n"
     "    v.a = 1;\n"
     "    return v.a;\n"
     "}\n"),
    ("022-union-typedef.c", "union", "FAIL", "typedef union",
     "typedef union { int a; } u_t;\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"),
    ("023-union-global.c", "union", "FAIL", "全局 union 变量",
     "union u { int a; } g;\n"
     "int ce_main(int argc, char **argv) { g.a = 1; return g.a; }\n"),

    # ---- D. 位域 (B3 第三批缺口) ------------------------------------------
    ("024-bitfield-int.c", "bitfield", "FAIL", "struct 内 int 位域声明",
     "struct s { int a:3; int b:4; };\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"),
    ("025-bitfield-var.c", "bitfield", "FAIL", "位域变量定义",
     "int ce_main(int argc, char **argv) {\n"
     "    struct s { int a:3; int b:4; } v;\n"
     "    return v.a;\n"
     "}\n"),
    ("026-bitfield-assign.c", "bitfield", "FAIL", "位域赋值",
     "int ce_main(int argc, char **argv) {\n"
     "    struct s { int a:3; } v;\n"
     "    v.a = 1;\n"
     "    return v.a;\n"
     "}\n"),
    ("027-bitfield-mixed.c", "bitfield", "FAIL", "位域与普通成员混合",
     "struct s { int a:3; char c; };\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"),

    # ---- E. 函数指针 (B3 第一批缺口) --------------------------------------
    ("028-fptr-decl.c", "func-pointer", "PASS", "函数指针声明",
     "int add(int a, int b) { return a + b; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int (*fp)(int, int);\n"
     "    return 0;\n"
     "}\n"),
    ("029-fptr-call.c", "func-pointer", "FAIL", "通过函数指针调用（(*fp) 前缀解引用写法未支持）",
     "int add(int a, int b) { return a + b; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int (*fp)(int, int);\n"
     "    return (*fp)(1, 2);\n"
     "}\n"),
    ("030-fptr-assign.c", "func-pointer", "PASS", "函数指针赋值取函数地址",
     "int add(int a, int b) { return a + b; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int (*fp)(int, int);\n"
     "    fp = add;\n"
     "    return 0;\n"
     "}\n"),
    ("031-fptr-typedef.c", "func-pointer", "FAIL", "typedef 函数指针",
     "typedef int (*fp_t)(int, int);\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"),
    ("032-fptr-array.c", "func-pointer", "FAIL", "函数指针数组",
     "int ce_main(int argc, char **argv) {\n"
     "    int (*fps[2])(int, int);\n"
     "    return 0;\n"
     "}\n"),

    # ---- F. 可变参数 (B3 第三批缺口) ---------------------------------------
    ("033-va-list.c", "variadic", "PASS",
     "<stdarg.h> 的 va_list 类型（不透明指针；va_arg 仍属 B3-3）",
     "#include <stdarg.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    va_list ap; ap = 0;\n"
     "    return ap == 0 ? 0 : 1;\n"
     "}\n"),
    ("034-ellipsis-param.c", "variadic", "FAIL", "省略号形参 ...",
     "int f(int x, ...) { return x; }\n"
     "int ce_main(int argc, char **argv) { return f(1); }\n"),
    ("035-va-start.c", "variadic", "FAIL", "va_start 宏",
     "int f(int x, ...) {\n"
     "    va_list ap; va_start(ap, x);\n"
     "    return x;\n"
     "}\n"
     "int ce_main(int argc, char **argv) { return f(1); }\n"),
    ("036-va-arg.c", "variadic", "FAIL", "va_arg 取参",
     "int f(int x, ...) {\n"
     "    va_list ap; va_start(ap, x);\n"
     "    int y = va_arg(ap, int);\n"
     "    return y;\n"
     "}\n"
     "int ce_main(int argc, char **argv) { return f(1, 2); }\n"),

    # ---- G. 初始化列表 -------------------------------------------------------
    ("037-brace-global-array.c", "init-list", "PASS", "全局一维数组花括号初始化",
     "int g_a[4] = { 1, 2, 3, 4 };\n"
     "int ce_main(int argc, char **argv) { return g_a[0]; }\n"),
    ("038-brace-local-array.c", "init-list", "PASS", "局部一维数组花括号初始化",
     "int ce_main(int argc, char **argv) {\n"
     "    int l_a[3] = { 5, 6, 7 };\n"
     "    return l_a[1];\n"
     "}\n"),
    ("039-brace-array-four.c", "init-list", "PASS", "四元素数组常量初始化",
     "int g_a[4] = { 10, 20, 30, 40 };\n"
     "int ce_main(int argc, char **argv) { return g_a[3]; }\n"),
    ("040-brace-scalar.c", "init-list", "FAIL", "标量花括号初始化（cc 拒绝）",
     "int ce_main(int argc, char **argv) {\n"
     "    int x = { 5 };\n"
     "    return x;\n"
     "}\n"),
    ("041-brace-nested-2d.c", "init-list", "FAIL", "嵌套花括号（二维数组初始化）",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2][2] = { { 1, 2 }, { 3, 4 } };\n"
     "    return a[1][1];\n"
     "}\n"),
    ("042-brace-string.c", "init-list", "PASS", "字符数组字符串字面量初始化",
     "char g_s[] = \"abc\";\n"
     "int ce_main(int argc, char **argv) { return g_s[0]; }\n"),
    ("043-global-scalar-init.c", "init-list", "PASS", "全局标量常量初始化",
     "int g = 9;\n"
     "int ce_main(int argc, char **argv) { return g; }\n"),
    ("044-brace-zero.c", "init-list", "PASS", "全零数组初始化列表",
     "int ce_main(int argc, char **argv) {\n"
     "    int z[3] = { 0, 0, 0 };\n"
     "    return z[2];\n"
     "}\n"),

    # ---- H. 多维数组 (B3 第一批缺口) --------------------------------------
    ("045-array-2d-decl.c", "multi-array", "PASS", "二维数组声明",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2][3];\n"
     "    return 0;\n"
     "}\n"),
    ("046-array-2d-index.c", "multi-array", "PASS", "二维数组下标访问（行跨度按内维缩放）",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2][3];\n"
     "    return a[1][2];\n"
     "}\n"),
    ("047-array-2d-param.c", "multi-array", "FAIL", "二维数组形参",
     "int f(int m[2][3]) { return m[0][0]; }\n"
     "int ce_main(int argc, char **argv) { return f(0); }\n"),
    ("048-array-3d.c", "multi-array", "FAIL", "三维数组声明",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2][2][2];\n"
     "    return a[0][0][0];\n"
     "}\n"),

    # ---- I. 数组到指针退化 ---------------------------------------------------
    ("049-array-pass.c", "array-decay", "PASS", "一维数组传入函数（退化为指针）",
     "int sum2(int *p) { return p[0] + p[1]; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2]; a[0] = 3; a[1] = 4;\n"
     "    return sum2(a);\n"
     "}\n"),
    ("050-array-index.c", "array-decay", "PASS", "数组下标访问",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[3]; a[0] = 1; a[1] = 2; a[2] = 3;\n"
     "    return a[2];\n"
     "}\n"),
    ("051-array-to-pointer.c", "array-decay", "PASS", "数组名赋值给指针（退化）",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[3]; a[0] = 1;\n"
     "    int *p = a;\n"
     "    return p[0];\n"
     "}\n"),
    ("052-array-sizeof.c", "array-decay", "PASS", "sizeof 数组（现状按符号记录宽度）",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[4];\n"
     "    return (int)sizeof(a);\n"
     "}\n"),

    # ---- J. const 语义 -------------------------------------------------------
    ("053-const-local.c", "const-semantics", "PASS", "局部 const 声明（接受，忽略只读检查）",
     "int ce_main(int argc, char **argv) {\n"
     "    const int z = 7;\n"
     "    return z;\n"
     "}\n"),
    ("054-const-global.c", "const-semantics", "PASS", "全局 const 声明",
     "const int g = 5;\n"
     "int ce_main(int argc, char **argv) { return g; }\n"),
    ("055-const-pointer.c", "const-semantics", "PASS", "指向 const 的指针声明",
     "int ce_main(int argc, char **argv) {\n"
     "    const int *p;\n"
     "    return 0;\n"
     "}\n"),
    ("056-const-mutation.c", "const-semantics", "PASS", "对 const 量赋值：必须被拒绝（R2 起报错）",
     "int ce_main(int argc, char **argv) {\n"
     "    const int z = 3;\n"
     "    z = 4;\n"
     "    return z;\n"
     "}\n", "reject"),   # 负例：编过 = 语义回退

    # ---- K. 9 个必需头（#include 与头内类型均未接入，基线 FAIL） -------------
    ("057-include-float.c", "headers", "FAIL", "#include <float.h> + float 类型",
     "#include <float.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    float f = 1.0f;\n"
     "    return (int)f;\n"
     "}\n"),
    ("058-include-iso646.c", "headers", "PASS", "<iso646.h> and/not/or 别名运行值",
     "#include <iso646.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 1; int b = 0;\n"
     "    if (a and not b) return 42;\n"
     "    if (a or b) return 1;\n"
     "    return 0;\n"
     "}\n", "42"),
    ("059-include-limits.c", "headers", "FAIL", "#include <limits.h> + 极限宏常量",
     "#include <limits.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int v = INT_MAX;\n"
     "    return v;\n"
     "}\n"),
    ("060-include-stdalign.c", "headers", "PASS", "<stdalign.h> alignas/alignof 运行值",
     "#include <stdalign.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    alignas(8) int x = 1;\n"
     "    if (alignof(int) != 4) return 2;\n"
     "    if (alignof(char) != 1) return 3;\n"
     "    return x;\n"
     "}\n", "1"),
    ("061-include-stdarg.c", "headers", "FAIL", "#include <stdarg.h> + va_list",
     "#include <stdarg.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    va_list ap;\n"
     "    return 0;\n"
     "}\n"),
    ("062-include-stdbool.c", "headers", "FAIL", "#include <stdbool.h> + bool",
     "#include <stdbool.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    bool b = true;\n"
     "    return (int)b;\n"
     "}\n"),
    ("063-include-stddef.c", "headers", "FAIL", "#include <stddef.h> + size_t",
     "#include <stddef.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    size_t n = 0;\n"
     "    return (int)n;\n"
     "}\n"),
    ("064-include-stdint.c", "headers", "FAIL", "#include <stdint.h> + int32_t",
     "#include <stdint.h>\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int32_t x = 0;\n"
     "    return (int)x;\n"
     "}\n"),
    ("065-include-stdnoreturn.c", "headers", "FAIL", "noreturn：R2 起明确报不支持（不再静默忽略）",
     "#include <stdnoreturn.h>\n"
     "noreturn void f(void) { }\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"),

    # ---- L. R2 新增：字符符号性 / 整型宽度 / 2-D 写入 / 指针调用 ----------------
    ("066-unsigned-char-load.c", "char-signedness", "PASS", "unsigned char 加载按零扩展 movzx（200 不被符号化成 -56）",
     "int ce_main(int argc, char **argv) {\n"
     "    unsigned char c = 200;\n"
     "    int x = c;\n"
     "    return x;\n"
     "}\n"),
    ("067-signed-char-load.c", "char-signedness", "PASS", "signed char 加载按符号扩展 movsx",
     "int ce_main(int argc, char **argv) {\n"
     "    signed char a = -1;\n"
     "    int x = a;\n"
     "    return x;\n"
     "}\n"),
    ("068-int-widths.c", "int-width", "PASS", "short/long/signed/unsigned long 声明与转换（ILP32）",
     "int ce_main(int argc, char **argv) {\n"
     "    short a = -1;\n"
     "    long b = 40000;\n"
     "    signed int c = 5;\n"
     "    unsigned long d = 6u;\n"
     "    return a + (int)b + c + (int)d;\n"
     "}\n"),
    ("069-array-2d-write.c", "multi-array", "PASS", "二维数组写入与回读",
     "int ce_main(int argc, char **argv) {\n"
     "    int g[2][3];\n"
     "    g[1][2] = 9;\n"
     "    int h = g[1][2];\n"
     "    return h;\n"
     "}\n"),
    ("070-fptr-indirect-call.c", "func-pointer", "PASS", "函数指针赋值后经寄存器 call eax 间接调用",
     "int add(int a, int b) { return a + b; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int (*fp)(int, int);\n"
     "    fp = add;\n"
     "    return fp(2, 3);\n"
     "}\n"),
    ("071-unsigned-char-const.c", "char-signedness", "PASS", "unsigned char 参与算术（零扩展后运算）",
     "int ce_main(int argc, char **argv) {\n"
     "    unsigned char e = 7;\n"
     "    unsigned char f = 8;\n"
     "    return e + f;\n"
     "}\n"),
    ("072-ptr-array-strinit.c", "init-list", "PASS", "局部指针数组用字符串字面量花括号初始化并下标读取",
     "int ce_main(int argc, char **argv) {\n"
     "    static const char *dirs[] = { \"aa/\", \"bb/\", \"\", 0 };\n"
     "    const char *p = dirs[1];\n"
     "    int n = 0;\n"
     "    if (p) n = 1;\n"
     "    return n;\n"
     "}\n"),
    ("073-string-array-index.c", "init-list", "PASS", "指针数组元素（字符串）二次下标取字符",
     "int ce_main(int argc, char **argv) {\n"
     "    static const char *t[] = { \"abc\", \"def\" };\n"
     "    char c = t[1][0];\n"
     "    return c;\n"
     "}\n"),
    # ---- 括号包裹的解引用左值（R7：左值穿透括号） -------------------------
    ("074-paren-deref-inc.c", "paren-deref-lvalue", "PASS", "(*p)++ 括号解引用自增",
     "int ce_main(int argc, char **argv) {\n"
     "    int v = 3; int *p = &v;\n"
     "    (*p)++;\n"
     "    return v;\n"
     "}\n"),
    ("075-paren-deref-assign.c", "paren-deref-lvalue", "PASS", "(*p) = v 括号解引用赋值",
     "int ce_main(int argc, char **argv) {\n"
     "    int v = 3; int *p = &v;\n"
     "    (*p) = 7;\n"
     "    return v;\n"
     "}\n"),
    ("076-paren-deref-compound.c", "paren-deref-lvalue", "PASS", "(*p) += v 括号解引用复合赋值",
     "int ce_main(int argc, char **argv) {\n"
     "    int v = 3; int *p = &v;\n"
     "    (*p) += 2;\n"
     "    return v;\n"
     "}\n"),
    ("077-macro-trail-comment.c", "pp-macro-comment", "PASS", "宏替换体尾部块注释不随展开带入",
     "#define N 10 /* array size note */\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int a[N];\n"
     "    a[0] = 1;\n"
     "    return a[0];\n"
     "}\n"),
    ("078-arith-avg-div.c", "arith-promotion", "PASS", "复合表达式 (a+b)/2 除法",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 15; int b = 8;\n"
     "    return (a + b) / 2;\n"
     "}\n"),
    ("079-arith-div-neg.c", "arith-promotion", "PASS", "负数除法截断向零 -17/5",
     "int ce_main(int argc, char **argv) {\n"
     "    return -17 / 5;\n"
     "}\n"),
    ("080-arith-mod-neg.c", "arith-promotion", "PASS", "负数取模 -17 % 5",
     "int ce_main(int argc, char **argv) {\n"
     "    return -17 % 5;\n"
     "}\n"),

    # ---- R25 扩例批次：算术/比较/位/指针/结构/函数指针（绿行为覆盖） ----------
    ("081-arith-chain.c", "arith-promotion", "PASS", "乘加复合表达式 a+b*c",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3; int b = 4; int c = 5;\n"
     "    return a + b * c;\n"
     "}\n"),
    ("082-cmp-lt.c", "arith-promotion", "PASS", "小于比较 <",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3; int b = 4;\n"
     "    return a < b;\n"
     "}\n"),
    ("083-cmp-gt.c", "arith-promotion", "PASS", "大于比较 >",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3; int b = 4;\n"
     "    return a > b;\n"
     "}\n"),
    ("084-cmp-eq.c", "arith-promotion", "PASS", "相等比较 ==",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3; int b = 4;\n"
     "    return (a == b);\n"
     "}\n"),
    ("085-bit-combo.c", "arith-promotion", "PASS", "按位与或异或组合",
     "int ce_main(int argc, char **argv) {\n"
     "    int x = 12; int y = 10;\n"
     "    return (x & y) | (x ^ y);\n"
     "}\n"),
    ("086-logical-or.c", "arith-promotion", "PASS", "逻辑或 ||",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 0; int b = 5;\n"
     "    return a || b;\n"
     "}\n"),
    ("087-char-local-arith.c", "char-signedness", "PASS", "char 局部量参与算术",
     "int ce_main(int argc, char **argv) {\n"
     "    char c = 'a';\n"
     "    return c + 2;\n"
     "}\n"),
    ("088-array-local-write.c", "array-decay", "PASS", "局部数组下标写入回读",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[3]; a[1] = 9;\n"
     "    return a[1];\n"
     "}\n"),
    ("089-array-global-write.c", "array-decay", "PASS", "全局数组下标写入回读",
     "int g[3];\n"
     "int ce_main(int argc, char **argv) {\n"
     "    g[1] = 6;\n"
     "    return g[1];\n"
     "}\n"),
    ("090-array-2d-rw.c", "multi-array", "PASS", "二维数组写入与回读",
     "int ce_main(int argc, char **argv) {\n"
     "    int g[2][3]; g[1][2] = 9;\n"
     "    return g[1][2];\n"
     "}\n"),
    ("091-pointer-step-int.c", "array-decay", "PASS", "int 指针 p=p+1 步进后取下标",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[3]; a[0] = 1; a[1] = 2; a[2] = 3;\n"
     "    int *p = a; p = p + 1;\n"
     "    return p[0];\n"
     "}\n"),
    ("092-pointer-deref.c", "array-decay", "PASS", "指针解引用读值",
     "int ce_main(int argc, char **argv) {\n"
     "    int v = 5; int *p = &v;\n"
     "    return *p;\n"
     "}\n"),
    ("093-paren-deref-minus.c", "paren-deref-lvalue", "PASS", "(*p) -= 1 括号解引用复合减",
     "int ce_main(int argc, char **argv) {\n"
     "    int v = 5; int *p = &v;\n"
     "    (*p) -= 1;\n"
     "    return v;\n"
     "}\n"),
    ("094-struct-member.c", "struct-member", "PASS", "结构体普通成员写入读取",
     "struct point { int x; int y; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    struct point p; p.x = 3;\n"
     "    return p.x;\n"
     "}\n"),
    ("095-struct-member-two.c", "struct-member", "PASS", "结构体两成员求和",
     "struct point { int x; int y; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    struct point p; p.x = 3; p.y = 4;\n"
     "    return p.x + p.y;\n"
     "}\n"),
    ("096-fptr-call-mul.c", "func-pointer", "PASS", "函数指针赋值后调用乘法",
     "int mul(int a, int b) { return a * b; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int (*fp)(int, int); fp = mul;\n"
     "    return fp(3, 4);\n"
     "}\n"),
    ("097-fptr-arg-array.c", "array-decay", "PASS", "数组退化指针传入函数读取",
     "int f(int *p) { return p[0]; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2]; a[0] = 7;\n"
     "    return f(a);\n"
     "}\n"),
    ("098-global-scalar-mut.c", "init-list", "PASS", "全局标量在主函数内改写",
     "int g = 2;\n"
     "int ce_main(int argc, char **argv) {\n"
     "    g = 5;\n"
     "    return g;\n"
     "}\n"),
    ("099-local-multi-decl.c", "arith-promotion", "PASS", "一行多局部声明求和",
     "int ce_main(int argc, char **argv) {\n"
     "    int x = 1; int y = 2; int z = 3;\n"
     "    return x + y + z;\n"
     "}\n"),
    ("100-ternary-2.c", "arith-promotion", "PASS", "条件表达式二选一分支",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 1; int b = 2;\n"
     "    return a ? b : a;\n"
     "}\n"),
    ("101-shift-left.c", "arith-promotion", "PASS", "左移 1 << 3",
     "int ce_main(int argc, char **argv) {\n"
     "    return 1 << 3;\n"
     "}\n"),
    ("102-char-array-index.c", "char-signedness", "PASS", "字符数组下标写入回读",
     "int ce_main(int argc, char **argv) {\n"
     "    char s[3]; s[1] = 'b';\n"
     "    return s[1];\n"
     "}\n"),
    ("103-unsigned-int-arith.c", "arith-promotion", "PASS", "unsigned int 减法",
     "int ce_main(int argc, char **argv) {\n"
     "    unsigned u = 20;\n"
     "    return u - 5;\n"
     "}\n"),
    ("104-nested-call.c", "func-pointer", "PASS", "函数嵌套调用 f1(f2(x))",
     "int f2(int x) { return x + 1; }\n"
     "int f1(int x) { return f2(x); }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return f1(4);\n"
     "}\n"),
    ("105-pointer-array-param.c", "array-decay", "PASS", "数组形参声明传入函数",
     "int f(int a[], int n) { return a[0]; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int v[2]; v[0] = 3;\n"
     "    return f(v, 2);\n"
     "}\n"),
    ("106-typedef-basic.c", "type-decl", "PASS", "typedef 基本类型别名",
     "typedef int myint;\n"
     "int ce_main(int argc, char **argv) { myint x = 3; return x; }\n"
),
    ("107-static-local.c", "type-decl", "PASS", "局部 static 声明",
     "int ce_main(int argc, char **argv) { static int s = 2; return s; }\n"
),
    ("108-static-global.c", "type-decl", "PASS", "全局 static 声明",
     "static int g = 5;\n"
     "int ce_main(int argc, char **argv) { return g; }\n"
),
    ("109-sizeof-int.c", "sizeof", "PASS", "sizeof(int)",
     "int ce_main(int argc, char **argv) { return (int)sizeof(int); }\n"
),
    ("110-sizeof-char.c", "sizeof", "PASS", "sizeof(char)",
     "int ce_main(int argc, char **argv) { return (int)sizeof(char); }\n"
),
    ("111-sizeof-expr.c", "sizeof", "PASS", "sizeof 表达式",
     "int ce_main(int argc, char **argv) { int x = 3; return (int)sizeof(x); }\n"
),
    ("112-ptr-eq.c", "pointer", "PASS", "指针相等比较 ==",
     "int ce_main(int argc, char **argv) { int a = 1; int b = 2; int *p = &a; int *q = &a; return p == q; }\n"
),
    ("113-ptr-lt.c", "pointer", "PASS", "指针小于比较 <",
     "int ce_main(int argc, char **argv) { int a[2]; int *p = a; int *q = a + 1; return p < q; }\n"
),
    ("114-do-while.c", "control-flow", "PASS", "do-while 循环",
     "int ce_main(int argc, char **argv) { int i = 0, sum = 0; do { sum += i; i++; } while (i < 5); return sum; }\n"
),
    ("115-while.c", "control-flow", "PASS", "while 循环",
     "int ce_main(int argc, char **argv) { int i = 0, sum = 0; while (i < 5) { sum += i; i++; } return sum; }\n"
),
    ("116-for.c", "control-flow", "PASS", "for 循环",
     "int ce_main(int argc, char **argv) { int i, sum = 0; for (i = 0; i < 5; i++) sum += i; return sum; }\n"
),
    ("117-goto.c", "control-flow", "PASS", "goto 标签跳转",
     "int ce_main(int argc, char **argv) { int x = 1; goto end; x = 2; end: return x; }\n"
),
    ("118-bit-not.c", "bitwise", "PASS", "按位取反 ~",
     "int ce_main(int argc, char **argv) { int x = 5; return ~x; }\n"
),
    ("119-shift-right.c", "bitwise", "PASS", "右移 >>",
     "int ce_main(int argc, char **argv) { return 256 >> 3; }\n"
),
    ("120-xor.c", "bitwise", "PASS", "按位异或 ^",
     "int ce_main(int argc, char **argv) { return 12 ^ 10; }\n"
),
    ("121-struct-array.c", "struct-member", "PASS", "结构体数组下标成员",
     "struct point { int x; int y; }; struct point pts[3];\n"
     "int ce_main(int argc, char **argv) { pts[0].x = 7; return pts[0].x; }\n"
),
    ("122-char-literal.c", "string-literal", "PASS", "字符常量赋给 char",
     "int ce_main(int argc, char **argv) { char c = 'z'; return c; }\n"
),
    ("123-switch.c", "control-flow", "PASS", "switch/case 分支（编译级，运行值未校验）",
     "int ce_main(int argc, char **argv) { int x = 2; switch (x) { case 1: return 1; case 2: return 2; default: return 0; } }\n"
),
    ("124-2d-param.c", "multi-array", "PASS", "二维数组形参传入",
     "int f(int m[2][3]) { return m[0][0]; }\n"
     "int ce_main(int argc, char **argv) { int a[2][3]; return f(a); }\n"
),
    ("125-object-macro.c", "preprocessor", "PASS", "对象宏 #define 常量",
     "#define X 5\n"
     "int ce_main(int argc, char **argv) { return X; }\n"
),
    ("126-string-idx.c", "string-literal", "PASS", "局部字符串下标取字符",
     "int ce_main(int argc, char **argv) { char s[] = \"hello\"; return s[1]; }\n"
),
    ("127-long-long.c", "arith-promotion", "PASS", "long long 声明与转换",
     "int ce_main(int argc, char **argv) { long long ll = 4000000000LL; return (int)ll; }\n"
),
    ("128-unsigned-long.c", "arith-promotion", "PASS", "unsigned long 声明与转换",
     "int ce_main(int argc, char **argv) { unsigned long ul = 1000000000u; return (int)ul; }\n"
),
    ("129-array-init4.c", "init-list", "PASS", "四元素数组初始化列表",
     "int ce_main(int argc, char **argv) { int a[4] = { 1, 2, 3, 4 }; return a[3]; }\n"
),
    ("130-global-string.c", "string-literal", "PASS", "全局字符数组字符串初始化",
     "char g[] = \"abc\";\n"
     "int ce_main(int argc, char **argv) { return g[2]; }\n"
),
    ("131-bit-or.c", "bitwise", "PASS", "按位或 |",
     "int ce_main(int argc, char **argv) { return 5 | 3; }\n"
),
    ("132-bit-and.c", "bitwise", "PASS", "按位与 &",
     "int ce_main(int argc, char **argv) { return 12 & 10; }\n"
),
    ("133-logical-and.c", "arith-promotion", "PASS", "逻辑与 &&",
     "int ce_main(int argc, char **argv) { int a = 1; int b = 2; return a && b; }\n"
),
    ("134-ternary-nested.c", "arith-promotion", "PASS", "条件表达式",
     "int ce_main(int argc, char **argv) { int a = 3; return a > 2 ? 10 : 20; }\n"
),
    ("135-inc-pre.c", "arith-promotion", "PASS", "前缀自增 ++x",
     "int ce_main(int argc, char **argv) { int x = 3; return ++x; }\n"
),
    ("136-dec-post.c", "arith-promotion", "PASS", "后缀自减 x--",
     "int ce_main(int argc, char **argv) { int x = 3; return x--; }\n"
),
    ("137-comp-and.c", "bitwise", "PASS", "复合位与 &=",
     "int ce_main(int argc, char **argv) { int x = 10; x &= 3; return x; }\n"
),
    ("138-comp-or.c", "bitwise", "PASS", "复合位或 |=",
     "int ce_main(int argc, char **argv) { int x = 1; x |= 4; return x; }\n"
),
    ("139-neg-unary.c", "arith-promotion", "PASS", "一元负号 -x",
     "int ce_main(int argc, char **argv) { int x = 5; return -x; }\n"
),
    ("140-addr-local.c", "pointer", "PASS", "取局部地址并比较",
     "int ce_main(int argc, char **argv) { int x = 3; int *p = &x; return p == &x; }\n"
),
    ("141-3d-decl.c", "multi-array", "PASS", "三维数组声明与下标",
     "int ce_main(int argc, char **argv) { int a[2][2][2]; return a[0][0][0]; }\n"
),
    ("142-const-str-idx.c", "string-literal", "PASS", "const char* 下标取字符",
     "int ce_main(int argc, char **argv) { const char *s = \"ab\"; return s[0]; }\n"
),
    ("143-nested-call.c", "func-pointer", "PASS", "函数嵌套调用 f1(f2(x))",
     "int f(int x) { return x * 2; } int g(int x) { return f(x) + 1; }\n"
     "int ce_main(int argc, char **argv) { return g(3); }\n"
),
    ("144-enum-basic.c", "type-decl", "FAIL", "枚举类型声明与枚举常量（缺口：enum 未实现）",
     "enum color { RED, GREEN, BLUE };\n"
     "int ce_main(int argc, char **argv) { enum color c = GREEN; return c; }\n"
),
    ("145-nested-struct.c", "struct-member", "FAIL", "嵌套结构体成员访问（缺口：struct 成员链未穿透）",
     "struct inner { int a; }; struct outer { struct inner i; int b; };\n"
     "int ce_main(int argc, char **argv) { struct outer o; o.i.a = 3; o.b = 4; return o.i.a + o.b; }\n"
),
    ("146-fn-macro.c", "preprocessor", "PASS", "函数式宏 #define ADD(a,b) 替换求值",
     "#define ADD(a, b) ((a) + (b))\n"
     "int ce_main(int argc, char **argv) { return ADD(1, 2); }\n", "3"),
    ("147-const-ptr.c", "const-semantics", "FAIL", "指向 const 的指针赋值（缺口：const 指针限定未区分）",
     "int ce_main(int argc, char **argv) { const int *p; int v = 3; p = &v; return *p; }\n"
),
    ("148-anon-enum.c", "type-decl", "FAIL", "匿名枚举（缺口：enum 未实现）",
     "int ce_main(int argc, char **argv) { enum { ZERO, ONE, TWO } e = TWO; return e; }\n"
),
    ("149-typedef-array.c", "type-decl", "FAIL", "typedef 数组类型（缺口：声明符数组维度未支持）",
     "typedef int arr3[3];\n"
     "int ce_main(int argc, char **argv) { arr3 a = { 1, 2, 3 }; return a[2]; }\n"
),
    ("150-union.c", "struct-member", "PASS", "union 成员读写",
     "union u { int i; char c; };\n"
     "int ce_main(int argc, char **argv) { union u x; x.i = 5; return x.i; }\n"
),
    ("151-bitfield.c", "struct-member", "PASS", "位域 :N 声明与读写（占位宽度）",
     "struct bf { unsigned a:3; unsigned b:5; };\n"
     "int ce_main(int argc, char **argv) { struct bf z; z.a = 2; return z.a; }\n"
),
    ("152-comma.c", "arith-promotion", "PASS", "逗号表达式 (1,2,3)",
     "int ce_main(int argc, char **argv) { int x = (1, 2, 3); return x; }\n"
),
    ("153-ge.c", "arith-promotion", "PASS", "大于等于 >=",
     "int ce_main(int argc, char **argv) { return 5 >= 5; }\n"
),
    ("154-le.c", "arith-promotion", "PASS", "小于等于 <=",
     "int ce_main(int argc, char **argv) { return 3 <= 4; }\n"
),
    ("155-ne.c", "arith-promotion", "PASS", "不等于 !=",
     "int ce_main(int argc, char **argv) { return 3 != 4; }\n"
),
    ("156-logical-not.c", "arith-promotion", "PASS", "逻辑非 !",
     "int ce_main(int argc, char **argv) { return !0; }\n"
),
    ("157-ptr-sub.c", "pointer", "PASS", "指针相减 p-q",
     "int ce_main(int argc, char **argv) { int a[3]; int *p = a + 2; int *q = a; return p - q; }\n"
),
    ("158-addr-array.c", "pointer", "PASS", "数组名取址比较",
     "int ce_main(int argc, char **argv) { int a[3]; return &a == a; }\n"
),
    ("159-func-retptr.c", "pointer", "PASS", "函数返回指针",
     "int *fp(int *p) { return p; } int ce_main(int argc, char **argv) { int v = 3; return *fp(&v); }\n"
),
    ("160-void-func.c", "func-pointer", "PASS", "void 函数调用",
     "void f(void) { } int ce_main(int argc, char **argv) { f(); return 0; }\n"
),
    ("161-const-global.c", "const-semantics", "PASS", "全局 const 读取",
     "const int g = 9; int ce_main(int argc, char **argv) { return g; }\n"
),
    ("162-struct-array-global.c", "struct-member", "PASS", "全局结构体数组成员",
     "struct point { int x; }; struct point arr[2];\n"
     "int ce_main(int argc, char **argv) { arr[0].x = 4; return arr[0].x; }\n"
),
    ("163-global-array-init.c", "init-list", "PASS", "全局数组初始化列表",
     "int g[3] = { 7, 8, 9 }; int ce_main(int argc, char **argv) { return g[1]; }\n"
),
    ("164-div.c", "arith-promotion", "PASS", "除法 /",
     "int ce_main(int argc, char **argv) { return 20 / 4; }\n"
),
    ("165-mod.c", "arith-promotion", "PASS", "取模 %",
     "int ce_main(int argc, char **argv) { return 17 % 5; }\n"
),
    ("166-add-assign.c", "arith-promotion", "PASS", "复合加 +=",
     "int ce_main(int argc, char **argv) { int x = 3; x += 2; return x; }\n"
),
    ("167-sub-assign.c", "arith-promotion", "PASS", "复合减 -=",
     "int ce_main(int argc, char **argv) { int x = 9; x -= 4; return x; }\n"
),
    ("168-mul-assign.c", "arith-promotion", "PASS", "复合乘 *=",
     "int ce_main(int argc, char **argv) { int x = 3; x *= 4; return x; }\n"
),
    ("169-div-assign.c", "arith-promotion", "PASS", "复合除 /=",
     "int ce_main(int argc, char **argv) { int x = 20; x /= 4; return x; }\n"
),
    ("170-char-escape.c", "string-literal", "PASS", "转义字符常量 \n",
     "int ce_main(int argc, char **argv) { char c = '\\n'; return c; }\n"
),
    ("171-str-concat.c", "string-literal", "FAIL", "相邻字符串字面量拼接（缺口：字面量合并未支持）",
     "int ce_main(int argc, char **argv) { char s[] = \"ab\"\"cd\"; return s[2]; }\n"
),
    ("172-multi-decl.c", "arith-promotion", "PASS", "多个局部声明求和",
     "int ce_main(int argc, char **argv) { int a = 1; int b = 2; int c = 3; return a + b + c; }\n"
),
    ("173-nested-block.c", "control-flow", "PASS", "嵌套块作用域",
     "int ce_main(int argc, char **argv) { int x = 1; { int y = 2; x += y; } return x; }\n"
),
    ("174-recursion.c", "control-flow", "PASS", "递归调用（编译级，运行值未校验）",
     "int f(int n) { if (n <= 0) return 0; return f(n - 1); } int ce_main(int argc, char **argv) { return f(3); }\n"
),
    ("175-short.c", "arith-promotion", "PASS", "short 声明",
     "int ce_main(int argc, char **argv) { short s = -1; return s; }\n"
),
    ("176-uchar.c", "char-signedness", "PASS", "unsigned char 加载",
     "int ce_main(int argc, char **argv) { unsigned char u = 200; return u; }\n"
),
    ("177-schar.c", "char-signedness", "PASS", "signed char 加载",
     "int ce_main(int argc, char **argv) { signed char s = -1; return s; }\n"
),
    ("178-array-param-1d.c", "array-decay", "PASS", "一维数组形参传入",
     "int sum(int a[], int n) { return a[0]; } int ce_main(int argc, char **argv) { int v[2]; v[0] = 5; return sum(v, 2); }\n"
),
    ("179-double-ptr.c", "pointer", "PASS", "二级指针解引用 **pp",
     "int ce_main(int argc, char **argv) { int a = 3; int *p = &a; int **pp = &p; return **pp; }\n"
),
    ("180-neg-const.c", "arith-promotion", "PASS", "负常量初始化",
     "int ce_main(int argc, char **argv) { int x = -7; return x; }\n"
),
    ("181-nested-ternary.c", "arith-promotion", "PASS", "嵌套条件表达式",
     "int ce_main(int argc, char **argv) { int a = 2; return a == 1 ? 10 : a == 2 ? 20 : 30; }\n"
),
    ("182-array-size1.c", "array-decay", "PASS", "单元素数组下标",
     "int ce_main(int argc, char **argv) { int a[1]; a[0] = 6; return a[0]; }\n"
),
    ("183-global-scalar2.c", "init-list", "PASS", "全局标量运算",
     "int g = 1; int ce_main(int argc, char **argv) { return g + 1; }\n"
),
    ("184-static-local-counter.c", "type-decl", "PASS", "局部 static 累加",
     "int ce_main(int argc, char **argv) { static int s = 0; s += 1; return s; }\n"
),
    ("185-char-array-str.c", "string-literal", "PASS", "字符数组字符串初始化",
     "int ce_main(int argc, char **argv) { char s[4] = \"abc\"; return s[0]; }\n"
),
    ("186-long.c", "arith-promotion", "PASS", "long 声明与转换",
     "int ce_main(int argc, char **argv) { long l = 30000; return (int)l; }\n"
),
    ("187-shift-left.c", "bitwise", "PASS", "左移 <<",
     "int ce_main(int argc, char **argv) { return 1 << 4; }\n"
),
    ("188-compare-chain.c", "arith-promotion", "PASS", "链式比较 &&",
     "int ce_main(int argc, char **argv) { int a = 3; int b = 4; int c = 5; return a < b && b < c; }\n"
),
    ("189-struct-pass.c", "struct-member", "PASS", "结构体传参",
     "struct point { int x; int y; }; int f(struct point p) { return p.x; } int ce_main(int argc, char **argv) { struct point q; q.x = 5; return f(q); }\n"
),
    ("190-for-if.c", "control-flow", "PASS", "for 内嵌 if/else",
     "int ce_main(int argc, char **argv) { int i, sum = 0; for (i = 0; i < 5; i++) { if (i == 3) sum += 10; else sum += 1; } return sum; }\n"
),
    ("191-char-sub.c", "char-signedness", "PASS", "字符常量相减",
     "int ce_main(int argc, char **argv) { char a = 'b'; char c = 'a'; return a - c; }\n"
),
    ("192-uint.c", "arith-promotion", "PASS", "unsigned int 减法",
     "int ce_main(int argc, char **argv) { unsigned u = 30; return u - 10; }\n"
),
    ("193-array-of-ptr.c", "array-decay", "PASS", "指针数组字符串下标",
     "int ce_main(int argc, char **argv) { const char *t[2] = { \"x\", \"y\" }; return t[1][0]; }\n"
),
    ("194-global-two.c", "init-list", "PASS", "双全局标量求和",
     "int a = 1; int b = 2; int ce_main(int argc, char **argv) { return a + b; }\n"
),
    ("195-str-char-assign.c", "string-literal", "PASS", "字符串元素改写回读",
     "int ce_main(int argc, char **argv) { char s[] = \"hello\"; s[0] = 'H'; return s[0]; }\n"
),
    ("196-local-block-fn.c", "func-pointer", "PASS", "函数内局部块调用",
     "void f(void) { int x = 1; } int ce_main(int argc, char **argv) { f(); return 0; }\n"
),
    ("197-global-char-array.c", "string-literal", "PASS", "全局字符数组读取",
     "char g[] = \"abc\"; int ce_main(int argc, char **argv) { return g[0]; }\n"
),
    ("198-ptr-local-init.c", "pointer", "PASS", "局部指针初始化取址",
     "int ce_main(int argc, char **argv) { int a = 2; int *p = &a; return *p; }\n"
),
    ("199-array-mul-init.c", "init-list", "PASS", "数组初始化后下标相乘",
     "int ce_main(int argc, char **argv) { int a[2] = { 3, 4 }; return a[0] * a[1]; }\n"
),
    ("200-comp-mod.c", "arith-promotion", "PASS", "复合取模 %=",
     "int ce_main(int argc, char **argv) { int x = 17; x %= 5; return x; }\n"
),
    ("201-short-array.c", "arith-promotion", "PASS", "short 数组初始化",
     "int ce_main(int argc, char **argv) { short s[2] = { -1, 2 }; return s[1]; }\n"
),
    ("202-char-eq.c", "string-literal", "PASS", "字符常量相等比较",
     "int ce_main(int argc, char **argv) { return 'a' == 'a'; }\n"
),
    ("203-static-global-array.c", "type-decl", "PASS", "全局 static 数组初始化",
     "static int g[2] = { 1, 2 }; int ce_main(int argc, char **argv) { return g[0]; }\n"
),
    ("204-comp-xor.c", "bitwise", "PASS", "复合异或 ^=",
     "int ce_main(int argc, char **argv) { int x = 12; x ^= 10; return x; }\n"
),
    ("205-for-while-nest.c", "control-flow", "PASS", "for 内嵌 while 循环",
     "int ce_main(int argc, char **argv) { int i, j, sum = 0; for (i = 0; i < 3; i++) { j = 0; while (j < 2) { sum++; j++; } } return sum; }\n"
),
    ("206-do-while-nest.c", "control-flow", "PASS", "do-while 内嵌 while",
     "int ce_main(int argc, char **argv) { int i = 0, sum = 0; do { int j = 0; while (j < 2) { sum++; j++; } i++; } while (i < 3); return sum; }\n"
),
    ("207-if-else-chain.c", "control-flow", "PASS", "if-else if-else 链",
     "int ce_main(int argc, char **argv) { int x = 2; if (x == 1) return 10; else if (x == 2) return 20; else return 30; }\n"
),
    ("208-multi-return.c", "func-pointer", "PASS", "函数多 return 分支",
     "int f(int x) { if (x > 0) return 1; return 0; } int ce_main(int argc, char **argv) { return f(5); }\n"
),
    ("209-goto-backward.c", "control-flow", "PASS", "goto 向后跳转成环",
     "int ce_main(int argc, char **argv) { int i = 0, sum = 0; loop: if (i < 3) { sum += i; i++; goto loop; } return sum; }\n"
),
    ("210-ptr-minus-assign.c", "pointer", "PASS", "指针 -= 后退后相减",
     "int ce_main(int argc, char **argv) { int a[4]; int *p = a + 3; p -= 2; return p - a; }\n"
),
    ("211-ptr-sub-compare.c", "pointer", "PASS", "指针相减后大小比较",
     "int ce_main(int argc, char **argv) { int a[4]; int *p = a + 1; int *q = a + 3; return q > p; }\n"
),
    ("212-addr-star-combo.c", "pointer", "PASS", "&* 组合解引用",
     "int ce_main(int argc, char **argv) { int a = 3; int *p = &a; return *(&a); }\n"
),
    ("213-sizeof-struct.c", "sizeof", "PASS", "sizeof 结构体类型",
     "struct point { int x; int y; }; int ce_main(int argc, char **argv) { return (int)sizeof(struct point); }\n"
),
    ("214-sizeof-long.c", "sizeof", "PASS", "sizeof(long)",
     "int ce_main(int argc, char **argv) { return (int)sizeof(long); }\n"
),
    ("215-shift-chain.c", "bitwise", "PASS", "移位链式左移",
     "int ce_main(int argc, char **argv) { return (1 << 2) << 1; }\n"
),
    ("216-bit-chain.c", "bitwise", "PASS", "按位与掩码链",
     "int ce_main(int argc, char **argv) { int x = 0xFF; return x & 0x0F; }\n"
),
    ("217-enum-arith.c", "type-decl", "PASS", "枚举常量参与算术（enum 类型声明仍缺口）",
     "enum { EA = 1, EB = 2 }; int ce_main(int argc, char **argv) { return EA + EB; }\n"
),
    ("218-include-ifcond.c", "preprocessor", "PASS", "#include + #if 条件编译",
     "#include <limits.h>\n"
     "int ce_main(int argc, char **argv) { #if 1\n"
     " return INT_MAX;\n"
     "#endif\n"
     " }\n"
),
    ("219-include-ifdef.c", "preprocessor", "PASS", "#include + #ifdef/#else 条件编译",
     "#include <limits.h>\n"
     "int ce_main(int argc, char **argv) { #ifdef INT_MAX\n"
     " return INT_MAX;\n"
     "#else\n"
     " return 0;\n"
     "#endif\n"
     " }\n"
),
    ("220-static-local-multi.c", "init-list", "PASS", "静态局部数组初始化列表",
     "static int s[2] = { 3, 4 }; int ce_main(int argc, char **argv) { return s[0] + s[1]; }\n"
),
    ("221-escape-tab.c", "string-literal", "PASS", "转义字符 \t",
     "int ce_main(int argc, char **argv) { char c = '\\t'; return c; }\n"
),
    ("222-escape-null.c", "string-literal", "PASS", "字符串内嵌 \\0 字节（注释里也写成转义，别把真 NUL 写进源码）",
     "int ce_main(int argc, char **argv) { char s[] = \"a\\0b\"; return s[1]; }\n"
),
    ("223-escape-backslash.c", "string-literal", "PASS", "反斜杠字符常量",
     "int ce_main(int argc, char **argv) { char c = '\\\\'; return c; }\n"
),
    ("224-string-escape.c", "string-literal", "PASS", "字符串内反斜杠转义",
     "int ce_main(int argc, char **argv) { char s[] = \"a\\\\b\"; return s[1]; }\n"
),
    ("225-ptr-deref-chain.c", "pointer", "PASS", "*(p+2) 指针链式解引用",
     "int ce_main(int argc, char **argv) { int a[3] = { 7, 8, 9 }; int *p = a; return *(p + 2); }\n"
),
    ("226-array-index-expr.c", "array-decay", "PASS", "下标表达式 a[i+1]",
     "int ce_main(int argc, char **argv) { int a[4] = { 10, 20, 30, 40 }; int i = 2; return a[i + 1]; }\n"
),
    ("227-two-dim-wr.c", "multi-array", "PASS", "二维数组写入回读",
     "int ce_main(int argc, char **argv) { int m[2][2]; m[0][0] = 1; m[1][1] = 2; return m[0][0] + m[1][1]; }\n"
),
    ("228-func-two-ptr.c", "func-pointer", "PASS", "两指针作函数参数",
     "int f(int *a, int *b) { return *a + *b; } int ce_main(int argc, char **argv) { int x = 1; int y = 2; return f(&x, &y); }\n"
),
    ("229-static-local-var.c", "type-decl", "PASS", "局部 static 标量",
     "static int s = 9; int ce_main(int argc, char **argv) { return s + 1; }\n"
),
    ("230-global-array-mul.c", "init-list", "PASS", "全局数组初始化相乘",
     "int a[2] = { 5, 6 }; int ce_main(int argc, char **argv) { return a[0] * a[1]; }\n"
),
    ("231-char-array-initlist.c", "char-signedness", "PASS", "字符数组初始化列表",
     "char s[3] = { 'a', 'b', 'c' }; int ce_main(int argc, char **argv) { return s[2]; }\n"
),
    ("232-char-array-write.c", "array-decay", "PASS", "字符数组写入回读",
     "int ce_main(int argc, char **argv) { char s[3]; s[0] = 'x'; return s[0]; }\n"
),
    ("233-unsigned-array.c", "init-list", "PASS", "unsigned 数组初始化",
     "unsigned u[2] = { 10, 20 }; int ce_main(int argc, char **argv) { return u[1]; }\n"
),
    ("234-short-global-array.c", "arith-promotion", "PASS", "short 全局数组初始化",
     "short g[2] = { -1, 2 }; int ce_main(int argc, char **argv) { return g[1]; }\n"
),
    ("235-nested-ternary-2.c", "arith-promotion", "PASS", "嵌套条件表达式 2",
     "int ce_main(int argc, char **argv) { int a = 5; return a < 0 ? 0 : a < 10 ? 1 : 2; }\n"
),
    ("236-compound-chain.c", "arith-promotion", "PASS", "复合赋值链式 +=",
     "int ce_main(int argc, char **argv) { int x = 12; x += 3; x *= 2; return x; }\n"
),
    ("237-compare-ne.c", "arith-promotion", "PASS", "不等于 !=",
     "int ce_main(int argc, char **argv) { return 5 != 6; }\n"
),
    ("238-compare-le.c", "arith-promotion", "PASS", "小于等于 <=",
     "int ce_main(int argc, char **argv) { int a = 4; int b = 4; return a <= b; }\n"
),
    ("239-logical-not-2.c", "arith-promotion", "PASS", "逻辑非作用于非零",
     "int ce_main(int argc, char **argv) { return !5; }\n"
),
    ("240-bit-xor-assign.c", "bitwise", "PASS", "复合异或 ^=",
     "int ce_main(int argc, char **argv) { int x = 12; x ^= 5; return x; }\n"
),
    ("241-shift-right-var.c", "bitwise", "PASS", "变量右移 >>",
     "int ce_main(int argc, char **argv) { int x = 256; return x >> 2; }\n"
),
    ("242-ptr-init-mid.c", "pointer", "PASS", "指针初始化到数组中部",
     "int ce_main(int argc, char **argv) { int a[4]; int *p = &a[2]; return p - a; }\n"
),
    ("243-struct-two-member.c", "struct-member", "PASS", "结构体两成员相减",
     "struct point { int x; int y; }; int ce_main(int argc, char **argv) { struct point p; p.x = 1; p.y = 2; return p.y - p.x; }\n"
),
    ("244-void-call-chain.c", "func-pointer", "PASS", "void 函数链式调用",
     "void g(void) { } void f(void) { g(); } int ce_main(int argc, char **argv) { f(); return 0; }\n"
),
    ("245-array-pass-back.c", "array-decay", "PASS", "数组形参传入回读",
     "int f(int a[]) { return a[1]; } int ce_main(int argc, char **argv) { int v[3] = { 3, 4, 5 }; return f(v); }\n"
),
    ("246-nested-block-2.c", "control-flow", "PASS", "两层嵌套块作用域",
     "int ce_main(int argc, char **argv) { int x = 0; { int a = 1; { int b = 2; x = a + b; } } return x; }\n"
),
    ("247-typedef-int-alias.c", "type-decl", "PASS", "typedef 整型别名",
     "typedef int myint; int ce_main(int argc, char **argv) { myint a = 5; return a; }\n"
),
    ("248-typedef-fptr.c", "type-decl", "PASS", "typedef 函数指针类型（编译级）",
     "typedef int (*fp_t)(int, int); int ce_main(int argc, char **argv) { return 0; }\n"
),
    ("249-struct-array-global.c", "struct-member", "PASS", "全局结构体数组成员",
     "struct point { int x; }; struct point arr[2]; int ce_main(int argc, char **argv) { arr[0].x = 9; return arr[0].x; }\n"
),
    ("250-struct-array-travel.c", "struct-member", "PASS", "结构体数组遍历（用例修正：赋值必须写在函数内，文件作用域不是合法 C89）",
     "struct point { int x; int y; }; struct point a[3];\nint ce_main(int argc, char **argv) { a[0].x = 1; a[1].x = 2; a[2].x = 3; return a[2].x; }\n"
),
    ("251-struct-ptr-arrow.c", "struct-member", "FAIL", "结构体指针 -> 成员（缺口：取址非常量表达式）",
     "struct point { int x; }; struct point p; struct point *q = &p; int ce_main(int argc, char **argv) { q->x = 5; return q->x; }\n"
),
    ("252-sizeof-ptr.c", "sizeof", "FAIL", "sizeof 指针表达式（缺口：sizeof 仅接受类型）",
     "int ce_main(int argc, char **argv) { int a[3]; return (int)sizeof(&a); }\n"
),
    ("253-sizeof-array-elem.c", "sizeof", "FAIL", "sizeof 数组元素表达式（缺口：sizeof 仅接受类型）",
     "int ce_main(int argc, char **argv) { int a[4]; return (int)sizeof(a[0]); }\n"
),
    ("254-global-struct-init.c", "struct-member", "FAIL", "全局结构体花括号初始化（缺口：brace init on scalar）",
     "struct point { int x; int y; }; struct point g = { 2, 3 }; int ce_main(int argc, char **argv) { return g.x + g.y; }\n"
),
    ("255-const-array-ptr.c", "const-semantics", "FAIL", "const 数组指针（缺口：常量表达式未知标识符）",
     "const int a[3] = { 1, 2, 3 }; const int *p = a; int ce_main(int argc, char **argv) { return p[1]; }\n"
),
    ("256-ptr-to-struct-array.c", "pointer", "FAIL", "指向结构体数组的指针（缺口：常量表达式未知标识符）",
     "struct point { int x; }; struct point a[2]; struct point *p = a; int ce_main(int argc, char **argv) { p[1].x = 4; return p[1].x; }\n"
),
    ("257-sizeof-double.c", "arith-promotion", "FAIL", "sizeof(double)（缺口：double 类型未实现）",
     "int ce_main(int argc, char **argv) { return (int)sizeof(double); }\n"
),
    ("258-two-dim-global-brace.c", "multi-array", "FAIL", "二维数组嵌套花括号初始化（缺口：bad array initialiser）",
     "int m[2][2] = { { 1, 2 }, { 3, 4 } }; int ce_main(int argc, char **argv) { return m[1][0]; }\n"
),
    ("259-ptr-eq-2.c", "pointer", "PASS", "指针相等比较 2",
     "int ce_main(int argc, char **argv) { int a[2]; int *p = a; int *q = a; return p == q; }\n"
),
    ("260-ptr-add-step.c", "pointer", "PASS", "指针 += 步进后相减",
     "int ce_main(int argc, char **argv) { int a[4]; int *p = a; p += 2; return p - a; }\n"
),
    ("261-star-addr.c", "pointer", "PASS", "*&x 取址解引用",
     "int ce_main(int argc, char **argv) { int x = 4; return *&x; }\n"
),
    ("262-sizeof-char-arr.c", "sizeof", "PASS", "sizeof 字符数组",
     "int ce_main(int argc, char **argv) { char s[] = \"abc\"; return (int)sizeof(s); }\n"
),
    ("263-sizeof-uchar.c", "sizeof", "PASS", "sizeof(unsigned char)",
     "int ce_main(int argc, char **argv) { return (int)sizeof(unsigned char); }\n"
),
    ("264-multi-bit.c", "bitwise", "PASS", "混合位或与位与",
     "int ce_main(int argc, char **argv) { int x = 6; return x | x & x; }\n"
),
    ("265-shift-left-var.c", "bitwise", "PASS", "变量左移 <<",
     "int ce_main(int argc, char **argv) { int x = 3; return x << 2; }\n"
),
    ("266-enum-gap-2.c", "type-decl", "PASS", "具名枚举常量取值（enum 类型声明仍缺口）",
     "enum e { ONE, TWO }; int ce_main(int argc, char **argv) { return TWO; }\n"
),
    ("267-preproc-object-arith.c", "preprocessor", "PASS", "对象宏链式替换 N+5",
     "#define N 10\n"
     "#define M N + 5\n"
     "int ce_main(int argc, char **argv) { return M; }\n"
),
    ("268-include-guard.c", "preprocessor", "PASS", "重复 #include 去重",
     "#include <stddef.h>\n"
     "#include <stddef.h>\n"
     "int ce_main(int argc, char **argv) { return 0; }\n"
),
    ("269-static-global-2.c", "type-decl", "PASS", "静态全局数组初始化",
     "static int g[3] = { 1, 2, 3 }; int ce_main(int argc, char **argv) { return g[2]; }\n"
),
    ("270-global-char-init.c", "string-literal", "PASS", "全局字符数组字符串初始化",
     "char g[] = \"xy\"; int ce_main(int argc, char **argv) { return g[1]; }\n"
),
    ("271-string-char-write.c", "string-literal", "PASS", "字符串元素改写回读 2",
     "int ce_main(int argc, char **argv) { char s[] = \"abc\"; s[1] = 'z'; return s[1]; }\n"
),
    ("272-const-read.c", "const-semantics", "PASS", "const 标量读取",
     "const int c = 8; int ce_main(int argc, char **argv) { return c + 1; }\n"
),
    ("273-int-array-global.c", "init-list", "PASS", "全局整型数组下标求和",
     "int g[3] = { 4, 5, 6 }; int ce_main(int argc, char **argv) { return g[0] + g[2]; }\n"
),
    ("274-func-return-void.c", "func-pointer", "PASS", "void 函数声明调用",
     "void f(void) { } int ce_main(int argc, char **argv) { f(); return 0; }\n"
),
    ("275-local-array-two.c", "init-list", "PASS", "局部两元素数组求和",
     "int ce_main(int argc, char **argv) { int a[2] = { 8, 9 }; return a[0] + a[1]; }\n"
),
    ("276-char-subscript.c", "string-literal", "PASS", "字符串下标取字符 2",
     "int ce_main(int argc, char **argv) { char s[] = \"hello\"; return s[3]; }\n"
),
    ("277-unsigned-compare.c", "arith-promotion", "PASS", "unsigned 大小比较",
     "unsigned a = 10; unsigned b = 20; int ce_main(int argc, char **argv) { return a < b; }\n"
),
    ("278-long-arith.c", "arith-promotion", "PASS", "long 算术转换",
     "long l = 20000; int ce_main(int argc, char **argv) { return (int)(l + 1); }\n"
),
    ("279-long-long-2.c", "arith-promotion", "PASS", "long long 字面量转换",
     "long long ll = 1000000000LL; int ce_main(int argc, char **argv) { return (int)ll; }\n"
),
    ("280-nested-call-2.c", "func-pointer", "PASS", "函数嵌套调用 2",
     "int f(int x) { return x - 1; } int g(int x) { return f(x); } int ce_main(int argc, char **argv) { return g(5); }\n"
),
    ("281-array-ptr-decay.c", "array-decay", "PASS", "数组退化指针下标",
     "int ce_main(int argc, char **argv) { int a[3] = { 1, 2, 3 }; int *p = a; return p[2]; }\n"
),
    ("282-struct-copy-arg.c", "struct-member", "PASS", "结构体传参回读",
     "struct point { int x; }; int f(struct point p) { return p.x; } int ce_main(int argc, char **argv) { struct point q; q.x = 7; return f(q); }\n"
),
    ("283-if-nested.c", "control-flow", "PASS", "if 内嵌 if",
     "int ce_main(int argc, char **argv) { int x = 5; if (x > 3) { if (x > 4) return 1; } return 0; }\n"
),
    ("284-for-two-var.c", "control-flow", "PASS", "for 单变量累加",
     "int ce_main(int argc, char **argv) { int i, sum = 0; for (i = 0; i < 4; i++) sum += i; return sum; }\n"
),
    ("285-do-while-expr.c", "control-flow", "PASS", "do-while 累加",
     "int ce_main(int argc, char **argv) { int i = 0, s = 0; do { s += i; i++; } while (i < 4); return s; }\n"
),
    ("286-goto-label-end.c", "control-flow", "PASS", "goto 跳到尾标签",
     "int ce_main(int argc, char **argv) { int x = 2; if (x) goto done; x = 0; done: return x; }\n"
),
    ("287-compound-or.c", "bitwise", "PASS", "复合位或 |=",
     "int ce_main(int argc, char **argv) { int x = 1; x |= 2; return x; }\n"
),
    ("288-compound-and.c", "bitwise", "PASS", "复合位与 &=",
     "int ce_main(int argc, char **argv) { int x = 15; x &= 7; return x; }\n"
),
    ("289-neg-array.c", "init-list", "PASS", "负数数组初始化",
     "int a[2] = { -3, -4 }; int ce_main(int argc, char **argv) { return a[0]; }\n"
),
    ("290-char-const-neg.c", "char-signedness", "PASS", "char 负值加载",
     "int ce_main(int argc, char **argv) { char c = -1; return c; }\n"
),
    ("291-ptr-local-2.c", "pointer", "PASS", "局部指针取址加一",
     "int ce_main(int argc, char **argv) { int v = 9; int *p = &v; return *p + 1; }\n"
),
    ("292-array-size2.c", "array-decay", "PASS", "两元素数组下标回读",
     "int ce_main(int argc, char **argv) { int a[2]; a[1] = 5; return a[1]; }\n"
),
    ("293-global-scalar-mut.c", "init-list", "PASS", "全局标量改写",
     "int g = 3; int ce_main(int argc, char **argv) { g = 7; return g; }\n"
),
    ("294-const-ptr-read.c", "pointer", "PASS", "指向 const 的指针读值",
     "int ce_main(int argc, char **argv) { int v = 6; const int *p = &v; return *p; }\n"
),
    ("295-str-idx.c", "string-literal", "PASS", "const 字符串下标",
     "const char *s = \"test\"; int ce_main(int argc, char **argv) { return s[2]; }\n"
),
    ("296-int-const-array.c", "init-list", "PASS", "const 整型数组相乘",
     "const int a[2] = { 2, 3 }; int ce_main(int argc, char **argv) { return a[0] * a[1]; }\n"
),
    ("297-union-read.c", "struct-member", "PASS", "union int 成员读写",
     "union u { int i; char c; }; union u x; int ce_main(int argc, char **argv) { x.i = 9; return x.i; }\n"
),
    ("298-union-char.c", "struct-member", "PASS", "union char 成员读写",
     "union u { int i; char c; }; union u x; int ce_main(int argc, char **argv) { x.c = 'a'; return x.c; }\n"
),
    ("299-bitfield-2.c", "struct-member", "PASS", "位域第二字段读写",
     "struct bf { unsigned a:4; unsigned b:4; }; struct bf z; int ce_main(int argc, char **argv) { z.b = 3; return z.b; }\n"
),
    ("300-array-of-ptr-2.c", "array-decay", "PASS", "指针数组字符串二次下标",
     "const char *t[2] = { \"ab\", \"cd\" }; int ce_main(int argc, char **argv) { return t[0][1]; }\n"
),
    ('301-float-literal-f.c', 'float', 'PASS', 'float 字面量与 f 后缀', 'int ce_main(int argc, char **argv) { float f = 1.5f; return (int)(f * 4.0f); }\n', '6'),
    ('302-double-arith.c', 'double', 'PASS', 'double 四则混合', 'int ce_main(int argc, char **argv) { double a = 3.5; double b = 1.25; return (int)((a + b) * 10.0 - (a - b) * 10.0); }\n', '25'),
    ('303-float-arith.c', 'float', 'PASS', 'float 除与减', 'int ce_main(int argc, char **argv) { float a = 7.5f; float b = 2.5f; int r = (int)(a / b); return r * 10 + (int)(a - b); }\n', '35'),
    ('304-double-div.c', 'double', 'PASS', 'double 除法', 'int ce_main(int argc, char **argv) { double x = 1.0; return (int)(x / 4.0 * 100.0); }\n', '25'),
    ('305-unary-neg-fp.c', 'float', 'PASS', '一元负 float/double', 'int ce_main(int argc, char **argv) { double d = 2.5; double e = -d; float f = 1.25f; return (int)((e + f) * -4.0); }\n', '5'),
    ('306-mixed-promotion.c', 'float', 'PASS', 'int 与 double 混合提升', 'int ce_main(int argc, char **argv) { int i = 3; double d = 2.5; double r = d + i; float f = r * 2; return (int)(f * 10.0); }\n', '110'),
    ('307-double-cmp-all.c', 'double', 'PASS', 'double 六种比较与取反', 'int ce_main(int argc, char **argv) { int r = 0; if (1.5 < 2.5) r += 1; if (2.5 > 1.5) r += 2; if (1.5 <= 1.5) r += 4; if (2.5 >= 2.5) r += 8; if (1.5 == 1.5) r += 16; if (1.5 != 2.5) r += 32; if (!(1.5 > 2.5)) r += 64; return r; }\n', '127'),
    ('308-float-cmp-mixed.c', 'float', 'PASS', 'float 与 int 混合比较', 'int ce_main(int argc, char **argv) { float f = 0.5f; int i = 1; int r = 0; if (f < i) r += 1; if (f == 0.5f) r += 2; if (i > f) r += 4; return r; }\n', '7'),
    ('309-int-double-conv.c', 'double', 'PASS', 'int 与 double 双向转换', 'int ce_main(int argc, char **argv) { double d = 7; int n = (int)(d * 2.5); double e = -3.9; int m = (int)e; return n * 10 + m + 40; }\n', '207'),
    ('310-int-float-conv.c', 'float', 'PASS', 'int 与 float 双向转换', 'int ce_main(int argc, char **argv) { float f = 9; int n = (int)(f / 2.0f); return n; }\n', '4'),
    ('311-double-fn-args.c', 'float', 'PASS', 'double 形参/返回值 ABI', 'double add3(double a, double b, int c) { return a + b + c; }\nint ce_main(int argc, char **argv) { return (int)(add3(1.25, 2.5, 3) * 4.0); }\n', '27'),
    ('312-float-fn-args.c', 'float', 'PASS', 'float 形参/返回值', 'float half(float x) { return x / 2.0f; }\nint ce_main(int argc, char **argv) { return (int)(half(5.0f) * 10.0f); }\n', '25'),
    ('313-global-double.c', 'double', 'PASS', '全局 double 读写', 'double g = 4.25;\nint ce_main(int argc, char **argv) { g = g + 1.5; return (int)(g * 4.0); }\n', '23'),
    ('314-double-array-ptr.c', 'double', 'PASS', 'double 数组与指针算术', 'int ce_main(int argc, char **argv) { double a[3]; double *p; a[0] = 1.5; a[1] = 2.5; a[2] = 3.5; p = a; p++; return (int)((p[0] + p[1]) * 2.0); }\n', '12'),
    ('315-float-ptr-deref.c', 'float', 'PASS', 'float 指针解引用与存储', 'int ce_main(int argc, char **argv) { float a[2]; float *p = &a[0]; *p = 2.25f; *(p + 1) = 0.75f; return (int)((a[0] + a[1]) * 4.0f); }\n', '12'),
    ('316-struct-fp-member.c', 'struct-member', 'PASS', '结构体 float/double 成员读写', 'struct S { int k; double d; float f; };\nint ce_main(int argc, char **argv) { struct S s; s.k = 2; s.d = 1.25; s.f = 0.5f; return (int)((s.d + s.f) * s.k * 10.0); }\n', '35'),
    ('317-struct-fp-ptr.c', 'struct-member', 'PASS', '结构体指针 -> 访问浮点成员', 'struct S { int k; double d; float f; };\nint ce_main(int argc, char **argv) { struct S s; struct S *p = &s; p->k = 1; p->d = 2.5; p->f = 0.5f; return (int)((p->d - p->f) * 10.0); }\n', '20'),
    ('318-compound-double.c', 'double', 'PASS', 'double 复合赋值 += *= -= /=', 'int ce_main(int argc, char **argv) { double d = 1.0; d += 2.5; d *= 2.0; d -= 1.0; d /= 4.0; return (int)(d * 100.0); }\n', '150'),
    ('319-inc-dec-fp.c', 'float', 'PASS', 'float/double 自增自减', 'int ce_main(int argc, char **argv) { double d = 2.5; float f = 1.5f; d++; d--; ++d; d--; f++; return (int)((d + f) * 10.0); }\n', '50'),
    ('320-ternary-fp.c', 'double', 'PASS', 'double 条件表达式', 'int ce_main(int argc, char **argv) { double x = 2.0; double y = (x > 1.0) ? 3.5 : 1.5; return (int)(y * 2.0); }\n', '7'),
    ('321-logical-fp.c', 'double', 'PASS', '浮点值逻辑运算 && || !', 'int ce_main(int argc, char **argv) { double z = 0.0; double w = 0.5; int r = 0; if (!z) r += 1; if (w && 1) r += 2; if (z || 0.25) r += 4; if (0.0) r += 8; return r; }\n', '7'),
    ('322-casts-fp.c', 'float', 'PASS', 'int/float/double 互转强转', 'int ce_main(int argc, char **argv) { double d = 3.7; int i = (int)d; float f = (float)d; double e = (double)i + f; return (int)(e * 10.0); }\n', '67'),
    ('323-sizeof-fp.c', 'float', 'PASS', 'sizeof float/double/指针', 'int ce_main(int argc, char **argv) { return (int)(sizeof(float) * 100 + sizeof(double) * 10 + sizeof(double *)); }\n', '484'),
    ('324-double-scientific.c', 'double', 'PASS', '科学计数法字面量（float/double）', 'int ce_main(int argc, char **argv) { double a = 1.5e2; double b = 2.5e-1; float c = 1.0e2f; return (int)((a * b + c) / 10.0); }\n', '13'),
    ('325-float-h-consts.c', 'headers', 'PASS', '<float.h> 常量数值可用', '#include <float.h>\nint ce_main(int argc, char **argv) { int r = 0; if (FLT_RADIX == 2) r += 1; if (FLT_MAX > 3.0e38f) r += 2; if (DBL_EPSILON < 2.3e-16) r += 4; return r; }\n', '7'),
    ('326-double-mixed-args.c', 'float', 'PASS', 'int/double 交替形参栈布局', 'double mix(int a, double b, int c, double d) { return a + b * 2.0 + c * 3 + d * 4.0; }\nint ce_main(int argc, char **argv) { return (int)mix(1, 0.5, 2, 1.25); }\n', '13'),
    ('327-recursion-fp.c', 'double', 'PASS', '递归函数返回 double', 'double sumto(int n) { if (n <= 0) return 0.0; return n + sumto(n - 1); }\nint ce_main(int argc, char **argv) { return (int)sumto(5); }\n', '15'),
    ('328-double-precision.c', 'double', 'PASS', 'double 1/3 精度', 'int ce_main(int argc, char **argv) { double x = 1.0 / 3.0; return (int)(x * 3000.0); }\n', '1000'),
    ('329-stdnoreturn-include.c', 'headers', 'PASS', '<stdnoreturn.h> noreturn 宏展开', '#include <stdnoreturn.h>\nnoreturn void stop(void) { for (;;) { } }\nint ce_main(int argc, char **argv) { if (argc > 100) stop(); return 5; }\n', '5'),
    ('330-noreturn-direct.c', 'headers', 'PASS', '_Noreturn 函数说明符直接使用', '_Noreturn void stop(void) { for (;;) { } }\nint ce_main(int argc, char **argv) { if (argc > 100) stop(); return 6; }\n', '6'),
    ('331-noreturn-no-include.c', 'headers', 'PASS', '负向：未包含 stdnoreturn.h 的裸 noreturn', 'noreturn void stop(void) { for (;;) { } }\nint ce_main(int argc, char **argv) { return 0; }\n', 'reject'),
    ('332-neg-fp-modulo.c', 'float', 'PASS', '负向：double 做 % 取模', 'int ce_main(int argc, char **argv) { double a = 5.5; return (int)(a % 2.0); }\n', 'reject'),
    ('333-neg-fp-bitwise.c', 'float', 'PASS', '负向：double 做位运算', 'int ce_main(int argc, char **argv) { double a = 1.0; return (int)(a & 1); }\n', 'reject'),
    ('334-float-rounding.c', 'float', 'PASS', 'float 单精度除法截断', 'int ce_main(int argc, char **argv) { float a = 1.0f / 3.0f; return (int)(a * 300.0f); }\n', '100'),
    ('335-double-5args.c', 'float', 'PASS', '五参数混合 double 栈偏移', 'double f(int a, double b, int c, double d, int e) { return a + b + c + d + e; }\nint ce_main(int argc, char **argv) { return (int)f(1, 2.5, 3, 4.5, 5); }\n', '16'),
    ('336-float-array-init.c', 'float', 'PASS', 'float 局部数组初始化', 'int ce_main(int argc, char **argv) { float a[3] = { 1.5f, 2.0f, 2.5f }; return (int)((a[0] + a[1] + a[2]) * 2.0f); }\n', '12'),
    ('337-double-array-init.c', 'double', 'PASS', 'double 局部数组初始化', 'int ce_main(int argc, char **argv) { double a[2] = { 1.25, 2.75 }; double s = a[0] + a[1]; return (int)(s * 4.0); }\n', '16'),
    ('338-global-double-int-init.c', 'double', 'PASS', '全局 double 标量整型常量初始化', 'double g = 5;\nint ce_main(int argc, char **argv) { return (int)(g * 2.0); }\n', '10'),
    ('339-global-double-neg-int.c', 'double', 'PASS', '全局 double 负整数初始化', 'double g = -7;\nint ce_main(int argc, char **argv) { return (int)(g + 10.0); }\n', '3'),
    ('340-global-double-array-int.c', 'double', 'PASS', '全局 double 数组整型常量初始化', 'double a[2] = { 1, 2 };\nint ce_main(int argc, char **argv) { return (int)((a[0] + a[1]) * 10.0); }\n', '30'),
    ('341-global-float-array-int.c', 'float', 'PASS', '全局 float 数组整型常量初始化', 'float a[3] = { 0, 1, 2 };\nint ce_main(int argc, char **argv) { return (int)((a[1] + a[2]) * 4.0f); }\n', '12'),
    ('342-global-float-int-init.c', 'float', 'PASS', '全局 float 标量整型常量初始化', 'float g = 3;\nint ce_main(int argc, char **argv) { return (int)(g * 3.0f); }\n', '9'),
    ('343-unsigned-cmp.c', 'unsigned', 'PASS', 'unsigned 大于 0u 走无符号比较', 'int ce_main(int argc, char **argv) { unsigned int u = 0xffffffffu; if (u > 0u) return 42; return 1; }\n', '42'),
    ('344-unsigned-div.c', 'unsigned', 'PASS', 'unsigned 除法走 div 而非 idiv', 'int ce_main(int argc, char **argv) { unsigned int u = 0x80000000u; u = u / 2u; if (u == 0x40000000u) return 42; return 1; }\n', '42'),
    ('345-unsigned-shr.c', 'unsigned', 'PASS', 'unsigned 右移逻辑移位', 'int ce_main(int argc, char **argv) { unsigned int u = 0x80000000u; if ((u >> 1) == 0x40000000u) return 42; return 1; }\n', '42'),
    ('346-unsigned-promotion.c', 'unsigned', 'PASS', '有符号/无符号混合提升为无符号', 'int ce_main(int argc, char **argv) { int s = -1; unsigned int u = 0x80000000u; if (s < u) return 1; return 42; }\n', '42'),
    ('347-ternary-int-double.c', 'double', 'PASS', '三元表达式 int/double 混合提升', 'int ce_main(int argc, char **argv) { int a = 1; double d = (argc > 1) ? a : 2.5; return (int)(d * 2.0); }\n', '5'),
    ('348-double-nan-cmp.c', 'double', 'PASS', 'NaN 无序比较：== 假、!= 真、四序假', 'int ce_main(int argc, char **argv) { double z = 0.0; double n = z / z; if (n == n) return 1; if (!(n != n)) return 2; if (n < 1.0) return 3; if (n <= 1.0) return 4; if (n > 1.0) return 5; if (n >= 1.0) return 6; return 42; }\n', '42'),
    ('349-iso646-all-aliases.c', 'headers', 'PASS', '<iso646.h> 全 11 个别名（位/比较/复合赋值）',
     '#include <iso646.h>\n'
     'int ce_main(int argc, char **argv) {\n'
     '    int x = 0xF; int y = 0x3;\n'
     '    if ((x bitand y) != 0x3) return 1;\n'
     '    if ((x bitor y) != 0xF) return 2;\n'
     '    if ((x xor y) != 0xC) return 3;\n'
     '    if (compl 0 != -1) return 4;\n'
     '    if (x not_eq y == 0) return 5;\n'
     '    x and_eq y; if (x != 0x3) return 6;\n'
     '    x or_eq 0xC; if (x != 0xF) return 7;\n'
     '    x xor_eq 0xF; if (x != 0) return 8;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('350-iso646-no-include.c', 'headers', 'PASS', '负向：未包含 iso646.h 的别名 `and`',
     'int ce_main(int argc, char **argv) {\n'
     '    int a = 1; int b = 0;\n'
     '    return a and b;\n'
     '}\n', 'reject'),
    ('351-stdalign-no-include.c', 'headers', 'PASS', '负向：未包含 stdalign.h 的裸 `alignas`',
     'int ce_main(int argc, char **argv) {\n'
     '    alignas(8) int x = 1;\n'
     '    return x;\n'
     '}\n', 'reject'),
    ('352-iso646-alias-not-id.c', 'headers', 'PASS', '负向：含头后别名拼写不能再作标识符',
     '#include <iso646.h>\n'
     'int ce_main(int argc, char **argv) {\n'
     '    int and = 1;\n'
     '    return and;\n'
     '}\n', 'reject'),
    ('353-pp-paste-fn-ident.c', 'preprocessor', 'PASS', '函数式宏 ## 拼接两个形参为标识符',
     '#define CAT2(a, b) a##b\n'
     'int foobar = 42;\n'
     'int ce_main(int argc, char **argv) { return CAT2(foo, bar); }\n', '42'),
    ('354-pp-paste-suffix.c', 'preprocessor', 'PASS', '函数式宏 ## 形参拼接数字后缀',
     '#define SUF(x) x##1\n'
     'int x1 = 7;\n'
     'int ce_main(int argc, char **argv) { return SUF(x); }\n', '7'),
    ('355-pp-paste-number.c', 'preprocessor', 'PASS', '函数式宏 ## 拼接数字字面量',
     '#define CAT2(a, b) a##b\n'
     'int ce_main(int argc, char **argv) { int v = CAT2(12, 34); return v; }\n', '1234'),
    ('356-pp-paste-object.c', 'preprocessor', 'PASS', '对象式宏 ## 拼接字面量',
     '#define FOUR 1##2\n'
     'int ce_main(int argc, char **argv) { int v = FOUR; return v; }\n', '12'),
    ('357-rt-str-mem-atoi.c', 'runtime', 'PASS', 'freestanding 运行时：strcpy/strcmp/strlen/memcpy/memcmp/memset/atoi',
     '#include "cc_rt.h"\n'
     'int ce_main(int argc, char **argv) {\n'
     '    char a[16]; char b[16]; char m[16];\n'
     '    rt_strcpy(a, "hello");\n'
     '    rt_strcpy(b, "hello");\n'
     '    if (rt_strcmp(a, b) != 0) return 1;\n'
     '    if (rt_strlen(a) != 5) return 2;\n'
     '    rt_memcpy(m, a, 6);\n'
     '    if (rt_memcmp(m, a, 6) != 0) return 3;\n'
     '    rt_memset(m, 0, 16);\n'
     '    if (m[0] != 0) return 9;\n'
     '    if (rt_atoi("  -42") != -42) return 5;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('358-rt-search.c', 'runtime', 'PASS', 'freestanding 运行时：strstr/strchr/strrchr/strncmp',
     '#include "cc_rt.h"\n'
     'int ce_main(int argc, char **argv) {\n'
     '    if (rt_strstr("abcdef", "def") == 0) return 4;\n'
     '    if (rt_strchr("abc", \'b\') == 0) return 6;\n'
     '    if (rt_strrchr("abcb", \'b\') == 0) return 7;\n'
     '    if (rt_strncmp("abcd", "abce", 4) >= 0) return 8;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('359-rt-snprintf.c', 'runtime', 'PASS', 'freestanding 运行时：snprintf 多格式 %d %s %x 位置断言',
     '#include "cc_rt.h"\n'
     'int ce_main(int argc, char **argv) {\n'
     '    char out[24];\n'
     '    rt_snprintf(out, 24, "%d %s %x", 42, "ok", 255);\n'
     '    if (out[0] != \'4\') return 11;\n'
     '    if (out[1] != \'2\') return 12;\n'
     '    if (out[3] != \'o\') return 13;\n'
     '    if (out[4] != \'k\') return 14;\n'
     '    if (out[6] != \'f\') return 15;\n'
     '    if (out[7] != \'f\') return 16;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('360-rt-memmove-atoi.c', 'runtime', 'PASS', 'freestanding 运行时：memmove/atoi 正负号',
     '#include "cc_rt.h"\n'
     'int ce_main(int argc, char **argv) {\n'
     '    char y[16];\n'
     '    rt_memmove(y, "hello", 6);\n'
     '    if (rt_strcmp(y, "hello") != 0) return 1;\n'
     '    if (rt_atoi("+123") != 123) return 2;\n'
     '    if (rt_atoi("-7") != -7) return 3;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('361-array-2d-local-decl.c', 'multi-array', 'PASS', '二维数组声明与下标读写（char op[8][64]）',
     'int ce_main(int argc, char **argv) {\n'
     '    char op[8][64];\n'
     '    op[3][4] = \'x\';\n'
     '    return op[3][4];\n'
     '}\n', '120'),
    ('362-array-size-const-expr.c', 'array-decay', 'PASS', '数组尺寸用常量表达式（enum 乘法+加法）',
     'enum { N = 5, M = 4 };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    char a[N * M + 2];\n'
     '    a[19] = 9;\n'
     '    return a[19];\n'
     '}\n', '9'),
    ('363-multi-pointer-local.c', 'type-decl', 'PASS', '一条声明并列多个局部指针 char *a, *b;',
     'int ce_main(int argc, char **argv) {\n'
     '    char *a, *b;\n'
     '    a = 0; b = 0;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('364-multi-pointer-global.c', 'type-decl', 'PASS', '一条声明并列多个全局指针 char *ga, *gb;',
     'char *ga, *gb;\n'
     'int ce_main(int argc, char **argv) {\n'
     '    ga = 0; gb = 0;\n'
     '    return 42;\n'
     '}\n', '42'),
    ('365-const-pointer-increment.c', 'type-decl', 'PASS', 'const 局部指针增量赋值（char * const p; p += 2）',
     'int ce_main(int argc, char **argv) {\n'
     '    char s[] = "hello";\n'
     '    char * const p = s;\n'
     '    p += 2;\n'
     '    return p[0];\n'
     '}\n', '108'),
    ('366-bare-struct-tag-param.c', 'struct-member', 'PASS', '形参裸 struct tag 按值传参（免 typedef）',
     'struct point { int x; int y; };\n'
     'int f(struct point p) { return p.x; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct point q; q.x = 7; q.y = 8;\n'
     '    return f(q);\n'
     '}\n', '7'),
    ('367-bare-struct-tag-ptr-param.c', 'struct-member', 'PASS', '形参裸 struct tag 指针（免 typedef）',
     'struct point { int x; int y; };\n'
     'int f(struct point *p) { return p->x; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct point q; q.x = 7; q.y = 8;\n'
     '    return f(&q);\n'
     '}\n', '7'),
    ('368-struct-byval-8b.c', 'struct-member', 'PASS', '结构体按值传参 8B（两成员求和）',
     'struct p8 { int x; int y; };\n'
     'int f(struct p8 q) { return q.x + q.y; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 v; v.x = 5; v.y = 7;\n'
     '    return f(v);\n'
     '}\n', '12'),
    ('369-struct-byval-12b.c', 'struct-member', 'PASS', '结构体按值传参 12B（三成员求和）',
     'struct s12 { int a; int b; int c; };\n'
     'int f(struct s12 q) { return q.a + q.b + q.c; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s12 v; v.a = 2; v.b = 3; v.c = 4;\n'
     '    return f(v);\n'
     '}\n', '9'),
    ('370-struct-byval-16b.c', 'struct-member', 'PASS', '结构体按值传参 16B（四成员求和）',
     'struct s16 { int a; int b; int c; int d; };\n'
     'int f(struct s16 q) { return q.a + q.b + q.c + q.d; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s16 v; v.a = 1; v.b = 2; v.c = 3; v.d = 4;\n'
     '    return f(v);\n'
     '}\n', '10'),
    ('371-struct-byval-24b.c', 'struct-member', 'PASS', '结构体按值传参 24B（六成员，首末求和）',
     'struct s24 { int a; int b; int c; int d; int e; int f; };\n'
     'int f(struct s24 q) { return q.a + q.f; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s24 v; v.a = 3; v.b = 1; v.c = 1; v.d = 1; v.e = 1; v.f = 9;\n'
     '    return f(v);\n'
     '}\n', '12'),
    ('372-struct-byval-nested.c', 'struct-member', 'PASS', '嵌套结构体按值传参（外层+内层成员求和）',
     'struct inner { int u; int v; };\n'
     'struct outer { int x; struct inner i; int z; };\n'
     'int f(struct outer q) { return q.x + q.i.u + q.i.v + q.z; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct outer w; w.x = 1; w.i.u = 2; w.i.v = 3; w.z = 4;\n'
     '    return f(w);\n'
     '}\n', '10'),
    ('373-struct-byval-array-member.c', 'struct-member', 'PASS', '含数组成员结构体按值传参',
     'struct av { int v[3]; };\n'
     'int f(struct av q) { return q.v[0] + q.v[1] + q.v[2]; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct av w; w.v[0] = 1; w.v[1] = 2; w.v[2] = 3;\n'
     '    return f(w);\n'
     '}\n', '6'),
    ('374-union-byval.c', 'struct-member', 'PASS', 'union 按值传参并读成员',
     'union uu { int i; char b[4]; };\n'
     'int f(union uu q) { return q.i; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    union uu w; w.i = 42;\n'
     '    return f(w);\n'
     '}\n', '42'),
    ('375-struct-byval-no-mutate.c', 'struct-member', 'PASS', '按值传参不改调用方实参（副本独立）',
     'struct p8 { int x; int y; };\n'
     'int f(struct p8 q) { q.x = 99; return q.y; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 v; v.x = 5; v.y = 7;\n'
     '    int r = f(v);\n'
     '    return v.x;\n'
     '}\n', '5'),
    ('376-struct-assign-8b.c', 'struct-member', 'PASS', '整结构体赋值 8B（局部=局部，读成员）',
     'struct p8 { int x; int y; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 q; q.x = 5; q.y = 7;\n'
     '    struct p8 r; r = q;\n'
     '    return r.x + r.y;\n'
     '}\n', '12'),
    ('377-struct-assign-16b-global.c', 'struct-member', 'PASS', '整结构体赋值 16B（全局=局部，读成员）',
     'struct s16 { int a; int b; int c; int d; };\n'
     'struct s16 g;\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s16 v; v.a = 1; v.b = 2; v.c = 3; v.d = 4;\n'
     '    g = v;\n'
     '    return g.a + g.b + g.c + g.d;\n'
     '}\n', '10'),
    ('378-struct-assign-nested.c', 'struct-member', 'PASS', '嵌套结构体整赋值（外层+内层成员读取）',
     'struct inner { int u; int v; };\n'
     'struct outer { int x; struct inner i; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct outer a; a.x = 1; a.i.u = 2; a.i.v = 3;\n'
     '    struct outer b; b = a;\n'
     '    return b.x + b.i.u + b.i.v;\n'
     '}\n', '6'),
    ('379-union-assign.c', 'struct-member', 'PASS', 'union 整赋值并读成员',
     'union uu { int i; char b[4]; };\n'
     'union uu g;\n'
     'int ce_main(int argc, char **argv) {\n'
     '    union uu w; w.i = 42;\n'
     '    g = w;\n'
     '    return g.i;\n'
     '}\n', '42'),
    ('380-struct-assign-24b.c', 'struct-member', 'PASS', '整结构体赋值 24B（首末成员求和）',
     'struct s24 { int a; int b; int c; int d; int e; int f; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s24 v; v.a = 3; v.b = 1; v.c = 1; v.d = 1; v.e = 1; v.f = 9;\n'
     '    struct s24 r; r = v;\n'
     '    return r.a + r.f;\n'
     '}\n', '12'),
    ('381-struct-ret-8b-dot.c', 'struct-member', 'PASS', '结构体值返回 8B，调用结果直接取成员 .x',
     'struct p8 { int x; int y; };\n'
     'struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 4).x;\n'
     '}\n', '3'),
    ('382-struct-ret-16b-dot.c', 'struct-member', 'PASS', '结构体值返回 16B，调用结果取首/末成员',
     'struct s16 { int a; int b; int c; int d; };\n'
     'struct s16 mk(int a, int d) { struct s16 r; r.a = a; r.b = 2; r.c = 3; r.d = d; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(1, 4).a + mk(5, 8).d;\n'
     '}\n', '9'),
    ('383-struct-ret-24b-dot.c', 'struct-member', 'PASS', '结构体值返回 24B，调用结果取首/末成员',
     'struct s24 { int a; int b; int c; int d; int e; int f; };\n'
     'struct s24 mk(int a, int f) { struct s24 r; r.a = a; r.b = 1; r.c = 1; r.d = 1; r.e = 1; r.f = f; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 9).a + mk(2, 7).f;\n'
     '}\n', '10'),
    ('384-struct-ret-nested.c', 'struct-member', 'PASS', '嵌套结构体值返回，调用结果取外层标量成员',
     'struct inner { int u; int v; };\n'
     'struct outer { int x; struct inner i; };\n'
     'struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 4).x;\n'
     '}\n', '3'),
    ('385-struct-ret-array-member.c', 'struct-member', 'PASS', '含数组成员的结构体值返回，取尾部标量成员',
     'struct arr { int v[3]; int w; };\n'
     'struct arr mk(int a0, int w) { struct arr r; r.v[0] = a0; r.v[1] = 5; r.v[2] = 6; r.w = w; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 9).w;\n'
     '}\n', '9'),
    ('386-struct-ret-two-calls.c', 'struct-member', 'PASS', '连续两次结构体返回调用，临时槽互不干扰',
     'struct p8 { int x; int y; };\n'
     'struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 4).x + mk(5, 6).y;\n'
     '}\n', '9'),
    ('387-struct-assign-call-8b.c', 'struct-member', 'PASS', '结构体赋值接收返回调用 8B，赋后读成员',
     'struct p8 { int x; int y; };\n'
     'struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 q; q = mk(3, 4);\n'
     '    return q.x + q.y;\n'
     '}\n', '7'),
    ('388-struct-assign-call-16b.c', 'struct-member', 'PASS', '结构体赋值接收返回调用 16B',
     'struct s16 { int a; int b; int c; int d; };\n'
     'struct s16 mk(int a, int d) { struct s16 r; r.a = a; r.b = 2; r.c = 3; r.d = d; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s16 q; q = mk(1, 4);\n'
     '    return q.a + q.d;\n'
     '}\n', '5'),
    ('389-struct-assign-call-24b.c', 'struct-member', 'PASS', '结构体赋值接收返回调用 24B',
     'struct s24 { int a; int b; int c; int d; int e; int f; };\n'
     'struct s24 mk(int a, int f) { struct s24 r; r.a = a; r.b = 1; r.c = 1; r.d = 1; r.e = 1; r.f = f; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct s24 q; q = mk(3, 9);\n'
     '    return q.a + q.f;\n'
     '}\n', '12'),
    ('390-struct-assign-call-nested.c', 'struct-member', 'PASS', '嵌套结构体赋值接收返回调用',
     'struct inner { int u; int v; };\n'
     'struct outer { int x; struct inner i; };\n'
     'struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct outer q; q = mk(3, 4);\n'
     '    return q.x;\n'
     '}\n', '3'),
    ('391-struct-assign-call-two-vars.c', 'struct-member', 'PASS', '两次返回调用分别赋给不同变量互不覆盖',
     'struct p8 { int x; int y; };\n'
     'struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 q; struct p8 r; q = mk(3, 4); r = mk(5, 6);\n'
     '    return q.x + q.y + r.x + r.y;\n'
     '}\n', '18'),
    ('392-scalar-assign-call-regress.c', 'struct-member', 'PASS', '标量返回调用赋值回归（不受结构体分支影响）',
     'int mk(int a, int b) { return a + b; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    int q; q = mk(3, 4);\n'
     '    return q;\n'
     '}\n', '7'),
    ('393-struct-member-arg.c', 'struct-member', 'PASS', '结构体局部的成员表达式作实参（不被误判为整结构体按值传递）',
     'struct m { int disp_sym; int pad; };\n'
     'int f(int v) { return v + 1; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct m mm; mm.disp_sym = 6; mm.pad = 2;\n'
     '    return f(mm.disp_sym);\n'
     '}\n', '7'),
    ('394-struct-bare-arg-regress.c', 'struct-member', 'PASS', '裸结构体变量按值传参回归（成员表达式加固后仍命中块推送）',
     'struct p8 { int x; int y; };\n'
     'int f(struct p8 q) { return q.x + q.y; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 v; v.x = 5; v.y = 7;\n'
     '    return f(v);\n'
     '}\n', '12'),
    ('395-struct-ret-deep-chain-2lvl.c', 'struct-member', 'PASS', '结构体返回调用结果两层成员链 f().i.u（嵌套 struct 保留基址）',
     'struct inner { int u; int v; };\n'
     'struct outer { int x; struct inner i; };\n'
     'struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 4).i.u;\n'
     '}\n', '4'),
    ('396-struct-ret-deep-chain-3lvl.c', 'struct-member', 'PASS', '结构体返回调用结果三层成员链 f().i.k.z',
     'struct c2 { int z; };\n'
     'struct c1 { struct c2 k; int u; };\n'
     'struct outer { struct c1 i; int x; };\n'
     'struct outer mk() { struct outer r; r.i.k.z = 9; r.i.u = 5; r.x = 1; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk().i.k.z;\n'
     '}\n', '9'),
    ('397-struct-ret-deep-chain-siblings.c', 'struct-member', 'PASS', '结构体返回调用嵌套链取内层兄弟 + 外层标量（两次调用求和）',
     'struct inner { int u; int v; };\n'
     'struct outer { int x; struct inner i; };\n'
     'struct outer mk(int x, int u) { struct outer r; r.x = x; r.i.u = u; r.i.v = 7; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    return mk(3, 4).i.v + mk(3, 4).x;\n'
     '}\n', '10'),
    ('398-struct-var-init.c', 'struct-member', 'PASS', '局部结构体声明用同类型结构体变量初始化（按值块拷贝）',
     'struct p8 { int x; int y; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 b; b.x = 5; b.y = 7;\n'
     '    struct p8 a = b;\n'
     '    return a.x + a.y;\n'
     '}\n', '12'),
    ('399-struct-call-init.c', 'struct-member', 'PASS', '局部结构体声明用返回结构体的调用返回值初始化（sret 临时槽块拷贝）',
     'struct p8 { int x; int y; };\n'
     'struct p8 mk(int a, int b) { struct p8 r; r.x = a; r.y = b; return r; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 q = mk(3, 4);\n'
     '    return q.x + q.y;\n'
     '}\n', '7'),
    ('400-struct-chain-assign.c', 'struct-member', 'PASS', '结构体链式赋值 r = q = p（右结合，内层先赋值再块拷贝）',
     'struct p8 { int x; int y; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct p8 p; p.x = 5; p.y = 7;\n'
     '    struct p8 q, r;\n'
     '    r = q = p;\n'
     '    return r.x + r.y + q.x + q.y;\n'
     '}\n', '24'),
    ('401-scalar-chain-assign.c', 'arith-promotion', 'PASS', '标量整数链式赋值 r = q = p（回归对照）',
     'int ce_main(int argc, char **argv) {\n'
     '    int p = 11;\n'
     '    int q, r;\n'
     '    r = q = p;\n'
     '    return r + q + p;\n'
     '}\n', '33'),
    # ---- G-PP-1: 条件编译跳过分支内 #define/#undef 不得注册宏 -------------
    ('402-pp-cond-skip-define.c', 'preprocessor', 'PASS',
     '#if 0 跳过分支内的 #define 不得注册（否则 M 被误认）',
     '#if 0\n'
     '#define M 7\n'
     '#endif\n'
     'int ce_main(int argc, char **argv) { return M; }\n', 'reject'),
    # ---- G-VA-1: 变参 %s 指针槽后局部 int 实参 va_arg 对齐 ---------------
    ('403-va-mixed-pointer-int.c', 'variadic', 'PASS',
     'va_arg 先取 char* 指针槽再取 int 不错位（G-VA-1）',
     '#include <stdarg.h>\n'
     '#include <string.h>\n'
     'int f(const char *fmt, ...) {\n'
     '    va_list ap; va_start(ap, fmt);\n'
     '    char *s = va_arg(ap, char *);\n'
     '    int n = va_arg(ap, int);\n'
     '    va_end(ap);\n'
     '    return n + (strlen(s) - 5);\n'
     '}\n'
     'int ce_main(int argc, char **argv) { return f("x", "bravo", 7); }\n', '7'),
    # ---- G-FP-1: 函数指针数组下标 NUM 元素调用 fa[0](x) ------------------
    ('404-fptr-array-num-index.c', 'function-pointer', 'PASS',
     '函数指针数组常量下标元素调用 fa[0](a,b)（G-FP-1 NUM 下标）',
     'int add(int a, int b) { return a + b; }\n'
     'int mul(int a, int b) { return a * b; }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    int (*fa[2])(int, int);\n'
     '    fa[0] = add; fa[1] = mul;\n'
     '    return fa[0](5, 6) + fa[1](5, 6);\n'
     '}\n', '41'),
    # ---- G-DI-1: 指定初始化器（.member = v / [k] = v） --------------------
    ('405-designated-initializer.c', 'initializer', 'PASS',
     '指定初始化器 .member = value（G-DI-1），结构体成员按名回填、其余位置顺序兜底',
     'struct D { int a; int b; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct D d = { .b = 2, .a = 3 };\n'
     '    return d.a + d.b;\n'
     '}\n', '5'),
    # ---- G-CL-1: 复合字面量 (type){...} --------------------------------
    ('406-compound-literal.c', 'initializer', 'PASS',
     '复合字面量 (int[]){1,2,3} 作为右值落到匿名对象地址（G-CL-1）',
     'int ce_main(int argc, char **argv) {\n'
     '    int *p = (int[]){1, 2, 3};\n'
     '    return p[1];\n'
     '}\n', '2'),
    # ---- G-DI-2: 嵌套指定初始化（数组设计符 + 成员设计符） ---------------
    ('407-designated-nested.c', 'initializer', 'PASS',
     '嵌套指定初始化：数组元素 [k] = { .x = v, .y = v }（G-DI-2）',
     'struct P { int x; int y; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct P a[2] = { [0] = { .x = 1, .y = 2 }, { .x = 3, .y = 4 } };\n'
     '    return a[0].x + a[0].y + a[1].x + a[1].y;\n'
     '}\n', '10'),
    # ---- G-CL-2: 复合字面量取地址 / 赋给指针 ----------------------------
    ('408-compound-literal-addr.c', 'initializer', 'PASS',
     '复合字面量取地址与赋给指针：(int[]){...} 与 &(struct S){...}（G-CL-2）',
     'struct S { int x; int y; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    int *p = (int[]){ 10, 20, 30 };\n'
     '    struct S *q = &(struct S){ 7, 8 };\n'
     '    return p[2] + q->x + q->y;\n'
     '}\n', '45'),
    # ---- G-FP-2: 函数指针作为参数传入、变量下标选择后回调 ----------------
    ('409-fptr-param.c', 'function-pointer', 'PASS',
     '函数指针作为形参传入，经变量下标数组选择后间接回调（G-FP-2）',
     'int add(int a, int b) { return a + b; }\n'
     'int mul(int a, int b) { return a * b; }\n'
     'int apply(int (*f)(int, int), int a, int b) { return f(a, b); }\n'
     'int ce_main(int argc, char **argv) {\n'
     '    int (*fa[2])(int, int);\n'
     '    fa[0] = add; fa[1] = mul;\n'
     '    int i = 0;\n'
     '    return apply(fa[i], 5, 6) + apply(fa[1], 2, 3);\n'
     '}\n', '17'),
    # ---- G-DI-3: 结构体数组成员指定初始化（本地） -----------------------
    ('410-designated-struct-array.c', 'initializer', 'PASS',
     '本地结构体数组按 [k] = { .x = v, .y = v } 指定初始化（G-DI-3）',
     'struct P { int x; int y; };\n'
     'int ce_main(int argc, char **argv) {\n'
     '    struct P arr[3] = { [1] = { .x = 2, .y = 3 } };\n'
     '    return arr[1].x + arr[1].y + arr[0].x;\n'
     '}\n', '5'),
    # ---- v298-cc2: 边界与真实项目头文件边际用例 (411 起) -----------------
    ("411-deep-nested-paren.c", "boundary", "PASS",
     "深层嵌套括号与数组下标表达式",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 3, b = 4, c = 5, d = 6;\n"
     "    int r = (((a + b) * (c - d)));\n"
     "    int e = (((r + a) - (b * c)));\n"
     "    return e;\n"
     "}\n"),
    ("412-array-3d-flat.c", "boundary", "PASS",
     "三维数组扁平初始化与下标访问",
     "int ce_main(int argc, char **argv) {\n"
     "    int a[2][2][2] = { 1, 2, 3, 4, 5, 6, 7, 8 };\n"
     "    int r = a[1][1][1] + a[0][0][0];\n"
     "    return r;\n"
     "}\n"),
    ("413-long-id-string-escape.c", "boundary", "PASS",
     "长标识符与混合转义字符串字面量",
     "int ce_main(int argc, char **argv) {\n"
     "    int probe_identifier_name_413 = 7;\n"
     "    char s[] = \"tab\\tnew\\nquote\\\"\";\n"
     "    return probe_identifier_name_413 + s[1];\n"
     "}\n"),
    ("414-big-switch.c", "boundary", "PASS",
     "十分支大 switch",
     "int ce_main(int argc, char **argv) {\n"
     "    int x = 7;\n"
     "    switch (x) {\n"
     "        case 0: return 10;\n"
     "        case 1: return 11;\n"
     "        case 2: return 12;\n"
     "        case 3: return 13;\n"
     "        case 4: return 14;\n"
     "        case 5: return 15;\n"
     "        case 6: return 16;\n"
     "        case 7: return 17;\n"
     "        case 8: return 18;\n"
     "        case 9: return 19;\n"
     "        default: return 20;\n"
     "    }\n"
     "}\n"),
    ("415-deep-struct-chain.c", "boundary", "PASS",
     "三层嵌套结构体成员链穿透",
     "struct Inner { int x; int y; };\n"
     "struct Middle { struct Inner in; int z; };\n"
     "struct Outer { struct Middle mid; int w; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    struct Outer o;\n"
     "    o.mid.in.x = 3; o.mid.in.y = 4; o.mid.z = 5; o.w = 6;\n"
     "    return o.mid.in.x + o.mid.in.y + o.mid.z + o.w;\n"
     "}\n"),
    ("416-struct-in-union.c", "boundary", "PASS",
     "union 内嵌结构体成员访问",
     "struct P { int a; int b; };\n"
     "union U { struct P p; int raw; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    union U u;\n"
     "    u.p.a = 2; u.p.b = 3;\n"
     "    return u.p.a + u.p.b;\n"
     "}\n"),
    ("417-typedef-chain.c", "boundary", "PASS",
     "三层 typedef 别名链",
     "typedef int I;\n"
     "typedef I I2;\n"
     "typedef I2 I3;\n"
     "int ce_main(int argc, char **argv) {\n"
     "    I3 v = 9;\n"
     "    I2 w = v + 1;\n"
     "    return (int)w;\n"
     "}\n"),
    ("418-bitfield-boundary.c", "boundary", "PASS",
     "1/3/1 位域边界读写",
     "struct B { unsigned a:1; unsigned b:3; unsigned c:1; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    struct B v;\n"
     "    v.a = 1; v.b = 7; v.c = 1;\n"
     "    return v.a + v.b + v.c;\n"
     "}\n"),
    ("419-unsigned-wrap-shift.c", "boundary", "PASS",
     "无符号回绕与 1<<31 移位边界",
     "int ce_main(int argc, char **argv) {\n"
     "    unsigned u = 0u - 1u;\n"
     "    unsigned sh = 1u << 31;\n"
     "    return (int)(u & 1u) + (int)(sh >> 31);\n"
     "}\n"),
    ("420-fptr-table.c", "boundary", "PASS",
     "三入口函数指针表下标调用",
     "int add(int a, int b) { return a + b; }\n"
     "int sub(int a, int b) { return a - b; }\n"
     "int mul(int a, int b) { return a * b; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int (*ft[3])(int, int);\n"
     "    ft[0] = add; ft[1] = sub; ft[2] = mul;\n"
     "    int r = ft[0](3, 4) + ft[1](10, 2) + ft[2](3, 3);\n"
     "    return r;\n"
     "}\n"),
    ("421-macro-nested-if.c", "boundary", "PASS",
     "对象宏/函数式宏与嵌套 #if/#ifdef",
     "#define A 2\n"
     "#define B 3\n"
     "#define MUL(x, y) ((x) * (y))\n"
     "int ce_main(int argc, char **argv) {\n"
     "#if defined(A)\n"
     "#if B > 0\n"
     "    int r = MUL(A, B);\n"
     "#else\n"
     "    int r = 0;\n"
     "#endif\n"
     "#else\n"
     "    int r = 1;\n"
     "#endif\n"
     "    return r;\n"
     "}\n"),
    ("422-union-array.c", "boundary", "PASS",
     "union 数组初始化与下标访问",
     "union U { int i; char c; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    union U arr[4];\n"
     "    arr[0].i = 1; arr[1].i = 2; arr[2].i = 3; arr[3].i = 4;\n"
     "    return arr[0].i + arr[3].i;\n"
     "}\n"),
    ("423-nested-call-expr.c", "boundary", "PASS",
     "表达式内深层嵌套函数调用",
     "int f(int x) { return x + 1; }\n"
     "int g(int x) { return x * 2; }\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int r = f(g(f(2))) + g(f(g(3)));\n"
     "    return r;\n"
     "}\n"),
    ("424-nested-block-shadow.c", "boundary", "PASS",
     "嵌套块与内层变量遮蔽外层",
     "int ce_main(int argc, char **argv) {\n"
     "    {\n"
     "        int a = 1, b = 2, c = 3;\n"
     "        int d = a + b + c;\n"
     "        {\n"
     "            int b = 10, c = 20;\n"
     "            d += b + c;\n"
     "        }\n"
     "        return d;\n"
     "    }\n"
     "}\n"),
    ("425-pointer-array.c", "boundary", "PASS",
     "指向局部变量的指针数组",
     "int ce_main(int argc, char **argv) {\n"
     "    int x = 5, y = 6, z = 7;\n"
     "    int *p[3];\n"
     "    p[0] = &x; p[1] = &y; p[2] = &z;\n"
     "    return *p[0] + *p[1] + *p[2];\n"
     "}\n"),
    ("426-struct-array-init.c", "boundary", "PASS",
     "结构体数组初始化列表",
     "struct Pt { int x; int y; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    struct Pt arr[3] = { {1, 2}, {3, 4}, {5, 6} };\n"
     "    return arr[0].x + arr[2].y;\n"
     "}\n"),
    ("427-union-struct-member.c", "boundary", "PASS",
     "union 内嵌 struct 二级成员访问",
     "union U { int i; struct { int lo; int hi; } s; };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    union U u;\n"
     "    u.s.lo = 4; u.s.hi = 5;\n"
     "    return u.s.lo + u.s.hi;\n"
     "}\n"),
    ("428-macro-cube.c", "boundary", "PASS",
     "宏嵌套：平方宏内嵌于立方宏",
     "#define TWO 2\n"
     "#define SQ(x) ((x) * (x))\n"
     "#define CUBE(x) SQ(x) * (x)\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return CUBE(TWO);\n"
     "}\n"),
    ("429-string-escapes.c", "boundary", "PASS",
     "字符串内多转义序列混合",
     "int ce_main(int argc, char **argv) {\n"
     "    char s[] = \"a\\rb\\tc\\nd\\\\e\\\'f\\\"g\";\n"
     "    int r = s[0] + s[3];\n"
     "    return r;\n"
     "}\n"),
    ("430-typedef-struct-tag.c", "boundary", "PASS",
     "typedef 结构体标签与类型同名",
     "typedef struct Pt { int x; int y; } Pt;\n"
     "int ce_main(int argc, char **argv) {\n"
     "    Pt p; p.x = 5; p.y = 6;\n"
     "    return p.x + p.y;\n"
     "}\n"),
    ("431-char-array-escape-init.c", "boundary", "PASS",
     "字符数组按转义字符常量列表初始化",
     "int ce_main(int argc, char **argv) {\n"
     "    char a[] = {'a', '\\n', '\\t', '\\0'};\n"
     "    return a[0] + a[2];\n"
     "}\n"),
    # ---- v298-cc2: 拒绝用例（compile-reject，诊断须含关键字段） ----------
    ("432-reject-missing-semi.c", "diagnostic", "PASS",
     "负向：声明末尾缺分号，诊断给出期望 token",
     "int ce_main(int argc, char **argv) {\n"
     "    int a = 1\n"
     "    return a;\n"
     "}\n", "reject", "expected ;"),
    ("433-reject-unknown-type.c", "diagnostic", "PASS",
     "负向：未声明类型名，诊断定位出错标识符",
     "int ce_main(int argc, char **argv) {\n"
     "    bogus_type_t x;\n"
     "    return 0;\n"
     "}\n", "reject", "undeclared name"),
    ("434-reject-unmatched-rbrace.c", "diagnostic", "PASS",
     "负向：多余右花括号，诊断给出见到的 punct",
     "int ce_main(int argc, char **argv) {\n"
     "    return 1;\n"
     "}\n"
     "}\n", "reject", "type expected"),
    # ---- v298-cc3: 标识符长度 / 自引用结构体指针 / 结构体花括号接串字面量 ----
    ("435-long-identifier-40.c", "boundary", "PASS",
     "超过 31 字符的标识符（函数名 + 变量名）不再被符号表截断",
     "int an_extremely_long_identifier_name_that_exceeds_thirty_one_chars(void) {\n"
     "    return 42;\n"
     "}\n"
     "int ce_main(int argc, char **argv) {\n"
     "    int an_extremely_long_local_variable_name_over_thirty_one_chars = 7;\n"
     "    return an_extremely_long_identifier_name_that_exceeds_thirty_one_chars()\n"
     "           + an_extremely_long_local_variable_name_over_thirty_one_chars - 7;\n"
     "}\n", "42"),
    ("436-self-ref-struct-list.c", "struct-member", "PASS",
     "自引用结构体指针成员（struct Node *next）取址与 -> 成员链穿透",
     "struct Node { int value; struct Node *next; };\n"
     "struct Node n1, n2, n3;\n"
     "int ce_main(int argc, char **argv) {\n"
     "    n1.value = 1; n1.next = &n2;\n"
     "    n2.value = 2; n2.next = &n3;\n"
     "    n3.value = 3; n3.next = 0;\n"
     "    return n1.next->next->value;\n"
     "}\n", "3"),
    ("437-global-struct-string-init.c", "initializer", "PASS",
     "全局结构体花括号初始器中的 char* 成员接字符串字面量（重定位）",
     "struct Entry { char *name; int num; };\n"
     "struct Entry table = { \"alpha\", 3 };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return table.num + table.name[0] - 'a';\n"
     "}\n", "3"),
    ("438-global-struct-array-string.c", "initializer", "PASS",
     "全局结构体数组逐元素花括号初始器，char* 成员接字符串字面量（回读串首/次字符锁重定位槽位）",
     "struct Entry { char *name; int num; };\n"
     "struct Entry table[2] = { {\"alpha\", 3}, {\"beta\", 7} };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return table[0].num + table[1].num\n"
     "           + table[0].name[0] - 'a' + table[1].name[1] - 'b';\n"
     "}\n", "13"),
    ("439-nested-brace-3d.c", "initializer", "PASS",
     "三维数组多层花括号 { { {..} } } 嵌套初始化与下标访问",
     "int g[2][2][2] = { { {1,2}, {3,4} }, { {5,6}, {7,8} } };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return g[1][0][1] + g[0][1][0];\n"
     "}\n", "9"),
    # ---- v298-toolchain: typedef 别名名 / goto 标签名随 NAME_MAX 放宽（M2） ----
    ("440-long-typedef-label-name.c", "boundary", "PASS",
     "超过 31 字符的 typedef 别名名与 goto 标签名不再被截断（52/55 字符）",
     "typedef int an_extremely_long_typedef_alias_name_over_thirty_one;\n"
     "int ce_main(int argc, char **argv) {\n"
     "    an_extremely_long_typedef_alias_name_over_thirty_one v = 7;\n"
     "    goto an_extremely_long_goto_label_name_over_thirty_one_chars;\n"
     "    v = 3;\n"
     "an_extremely_long_goto_label_name_over_thirty_one_chars:\n"
     "    return v;\n"
     "}\n", "7"),
    # ---- v298-toolchain: ≥64 字符标识符诊断（N1） ----
    ("441-reject-identifier-too-long.c", "diagnostic", "PASS",
     "负向：75 字符局部变量名超过 NAME_MAX，诊断 identifier too long",
     "int ce_main(int argc, char **argv) {\n"
     "    int an_extremely_long_local_variable_name_over_sixty_four_chars_long_0123456789;\n"
     "    return 0;\n"
     "}\n", "reject", "identifier too long"),
    # ---- v298-toolchain: 结构体 short 成员 16-bit 加载（N3 读侧） ----
    ("442-global-struct-short-load.c", "initializer", "PASS",
     "全局结构体两个 short 成员按 16-bit 加载，不读邻位垃圾",
     "struct Pair { short a; short b; };\n"
     "struct Pair g = { 300, 40 };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return g.a + g.b;\n"
     "}\n", "340"),
    ("443-struct-short-sign-extend.c", "initializer", "PASS",
     "结构体 signed short 负值符号扩展、unsigned short 零扩展，差值正确",
     "struct Probe { short s; unsigned short u; };\n"
     "struct Probe g = { -7, 400 };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return g.u - g.s;\n"
     "}\n", "407"),
    # ---- v298-toolchain: 二级指针链成员穿透（M5） ----
    ("445-double-pointer-chain.c", "struct-member", "PASS",
     "Node ** 经数组下标 + 多级 -> 穿透到结构体成员（深指针链）",
     "struct Node { int value; struct Node *next; };\n"
     "struct Node n1, n2;\n"
     "int ce_main(int argc, char **argv) {\n"
     "    struct Node *arr[2];\n"
     "    struct Node **p = arr;\n"
     "    n1.value = 5; n2.value = 9; n1.next = &n2; n2.next = 0;\n"
     "    arr[0] = &n1; arr[1] = &n2;\n"
     "    return p[0]->next->value + p[1]->value;\n"
     "}\n", "18"),
    # ---- v298-toolchain: 结构体 double 成员编译期 IEEE 位宽填充（N3 浮点口径） ----
    ("444-global-struct-double-member.c", "initializer", "PASS",
     "全局结构体 double 成员按 8B IEEE 位宽编译期填充，读回参与浮点运算",
     "struct Probe2 { double a; double b; };\n"
     "struct Probe2 g = { 3.5, 1.25 };\n"
     "int ce_main(int argc, char **argv) {\n"
     "    return (int)((g.a + g.b) * 10.0 - (g.a - g.b) * 10.0);\n"
     "}\n", "25"),
]


def main():
    os.makedirs(CASES, exist_ok=True)
    for item in CASES_DEF:
        fname, category, baseline, feature, body = item[:5]
        expect = item[5] if len(item) > 5 else None
        diag = item[6] if len(item) > 6 else None
        header = (
            "/* case: %s\n"
            " * category: %s\n"
            " * baseline: %s\n"
            " * feature: %s\n" % (fname, category, baseline, feature)
        )
        if expect == "reject":
            header += " * expect: reject\n"
        elif expect:
            header += " * exit: %s\n" % expect
        if diag:
            header += " * diag: %s\n" % diag
        header += " */\n"
        with open(os.path.join(CASES, fname), "w", encoding="utf-8") as f:
            f.write(header + body)
    print("wrote %d cases -> %s" % (len(CASES_DEF), CASES))


if __name__ == "__main__":
    main()
