/* ctype.h -- freestanding <ctype.h> 最小映射（cc 子集 v2, v298-toolchain）。
 *
 * ASCII 近似：非 ASCII 码位不属于任何类别；未提供 isascii/toascii/iscntrl/
 * ispunct/isgraph/iscntrl 等完整分类。谓词按 cc 子集以 int 宽度传参，
 * 纯内联 ASCII 判断，无 libc / locale / 运行时依赖。
 */
#ifndef CC_STD_CTYPE_H
#define CC_STD_CTYPE_H

static int isdigit(int c) { return c >= '0' && c <= '9'; }
static int isupper(int c) { return c >= 'A' && c <= 'Z'; }
static int islower(int c) { return c >= 'a' && c <= 'z'; }
static int isalpha(int c) { return isupper(c) || islower(c); }
static int isalnum(int c) { return isdigit(c) || isalpha(c); }
static int isxdigit(int c) {
    return isdigit(c) || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}
static int isspace(int c) {
    return c == ' ' || c == '\t' || c == '\n' ||
           c == '\r' || c == '\v' || c == '\f';
}
static int tolower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static int toupper(int c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }

#endif /* CC_STD_CTYPE_H */
