/*
 * pz_port.h -- png.c / inflate.c 的唯一宿主依赖面。
 *
 * 内核构建：PZ_ALLOC/PZ_FREE 走 kvheap（kvmalloc 带 16 字节对齐 payload，
 *           大块不落 .bss）；宿主单测：-DPZ_HOST 走 libc malloc/free。
 * 这两个文件除本头外不得 include 任何内核头，也不得用 libc（自带字节循环），
 * 以保证同一份源码可被宿主 gcc 直接编译做逐像素比对。
 */
#ifndef CATOS_PZ_PORT_H
#define CATOS_PZ_PORT_H

#include <stdint.h>
#include <stddef.h>

#ifdef PZ_HOST
#include <stdlib.h>
#define PZ_ALLOC(size) ((void *)malloc((size_t)(size)))
#define PZ_FREE(p)     free(p)
#ifndef PZ_UNUSED
#define PZ_UNUSED(x)   ((void)(x))
#endif
#else
#include "kvheap.h"
#define PZ_ALLOC(size) kvmalloc((uint32_t)(size), 16)
#define PZ_FREE(p)     kvmfree(p)
#endif

#endif /* CATOS_PZ_PORT_H */
