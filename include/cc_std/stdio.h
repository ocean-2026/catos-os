/* stdio.h -- freestanding <stdio.h> 最小映射（cc 子集 v1）。
 *
 * 可用：snprintf/sprintf（→ rt_snprintf，缓冲由调用方提供）、puts、putchar。
 * 未提供：FILE 流、fopen/fread/fwrite/scanf/printf（CE 文件 I/O 走
 * api->file_*，标准流抽象按需再补）。
 */
#ifndef CC_STD_STDIO_H
#define CC_STD_STDIO_H
#include "cc_rt.h"

#define snprintf rt_snprintf
#define sprintf  rt_snprintf

static int puts(const char *s) {
    api->write((char *)s);
    api->write("\n");
    return 0;
}
static int putchar(int c) {
    api->putc(c);
    return c;
}

#endif /* CC_STD_STDIO_H */
