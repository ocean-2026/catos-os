/* stdio.h -- freestanding <stdio.h> 最小映射（cc 子集 v2）。
 *
 * 可用：snprintf/sprintf/vsnprintf（→ rt_snprintf/rt_vsnprintf，缓冲由调用方
 * 提供）、printf（栈上 96 B 临时缓冲 → api->write）、puts、putchar。
 * FILE 为不透明占位类型；fopen/fclose/fread/fwrite/fflush 是返回空/0 的桩，
 * 真实 CE 文件 I/O 走 api->file_read / api->file_write（标准流抽象未实现）。
 * 未提供：scanf/fscanf/sscanf/fseek/ftell/remove/rename/fileno。
 */
#ifndef CC_STD_STDIO_H
#define CC_STD_STDIO_H
#include "cc_rt.h"

typedef struct _FILE { int dummy; } FILE;

FILE *stdin  = 0;
FILE *stdout = 0;
FILE *stderr = 0;

#define snprintf  rt_snprintf
#define sprintf   rt_snprintf
#define vsnprintf rt_vsnprintf

static int puts(const char *s) {
    api->write((char *)s);
    api->write("\n");
    return 0;
}
static int putchar(int c) {
    api->putc(c);
    return c;
}

static int printf(const char *fmt, ...) {
    char buf[96];
    va_list ap;
    va_start(ap, fmt);
    rt_vsnprintf(buf, 96, (char *)fmt, ap);
    va_end(ap);
    api->write(buf);
    return 0;
}

static FILE *fopen(const char *path, const char *mode) {
    (void)path; (void)mode;
    return 0;
}
static int fclose(FILE *f) { (void)f; return 0; }
static int fread(void *buf, int size, int nmemb, FILE *f) {
    (void)buf; (void)size; (void)nmemb; (void)f; return 0;
}
static int fwrite(const void *buf, int size, int nmemb, FILE *f) {
    (void)buf; (void)size; (void)nmemb; (void)f; return 0;
}
static int fflush(FILE *f) { (void)f; return 0; }

#endif /* CC_STD_STDIO_H */
