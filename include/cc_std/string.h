/* string.h -- freestanding <string.h> 最小映射（cc 子集 v1）。
 *
 * 实际实现全部来自 cc_rt.h 的纯 C 例程；本头只做对象宏别名，不重复定义。
 * 参数按 cc 子集的 int 宽度传递（i386 32 位）；标准原型的 const/void*
 * 修饰在 cc 当前 const/指针语义下不做强检查。未提供：strcoll/strxfrm/
 * strspn/strcspn/strpbrk/strtok/memchr/memrchr（按需再补）。
 */
#ifndef CC_STD_STRING_H
#define CC_STD_STRING_H
#include "cc_rt.h"

#define memcpy  rt_memcpy
#define memmove rt_memmove
#define memset  rt_memset
#define memcmp  rt_memcmp
#define strlen  rt_strlen
#define strcmp  rt_strcmp
#define strncmp rt_strncmp
#define strcpy  rt_strcpy
#define strncpy rt_strncpy
#define strchr  rt_strchr
#define strrchr rt_strrchr
#define strstr  rt_strstr

#endif /* CC_STD_STRING_H */
