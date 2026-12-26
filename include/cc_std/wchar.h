/* wchar.h -- freestanding <wchar.h> 最小映射（cc 子集 v2）。
 *
 * wchar_t 别名沿用 <stddef.h>（int 占位）；本头只补 wcslen 一个最小例程。
 *
 * 未提供：wcscpy/wcscmp/wcschr/wcstol/wprintf/宽字符 I/O/
 * 多字节与宽字符转换、本地化宽字符表。
 */
#ifndef CC_STD_WCHAR_H
#define CC_STD_WCHAR_H
#include "stddef.h"

static int wcslen(const wchar_t *s) {
    int n = 0;
    while (s[n] != 0) n++;
    return n;
}

#endif /* CC_STD_WCHAR_H */
