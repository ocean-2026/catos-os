#ifndef CATOS_PF_RAG_H
#define CATOS_PF_RAG_H

/*
 * PF:RAG -- 只打印、不 abort、不改控制流的返回地址守卫（diag，默认关）。
 *
 * 在指定函数返回前读本帧 RA（__builtin_return_address(0)），若值不在
 * 内核代码区间 [0x01000000, 0x01b00000)，打一行：
 *   PF:RAG fn=<名字> ra=<值> esp=<帧址>
 * 每个函数只打第一次（static 标志），避免刷屏。
 *
 * 开启：构建环境 PF_RAG=1 → -DCATOS_PF_RAG=1；根因闭合后整体摘除。
 */
#ifdef CATOS_PF_RAG
#include <stdint.h>
#include "serial_log.h"

#define PF_RAG(fn) do { \
    static int _rag_once_##__COUNTER__ = 0; \
    if (!_rag_once_##__COUNTER__) { \
        _rag_once_##__COUNTER__ = 1; \
        uint32_t _rag_ra = (uint32_t)(uintptr_t)__builtin_return_address(0); \
        if (_rag_ra < 0x01000000u || _rag_ra >= 0x01b00000u) { \
            ser_write("PF:RAG fn="); ser_write(#fn); \
            ser_write(" ra="); ser_hex("", _rag_ra); \
            ser_write(" esp="); ser_hex("", (uint32_t)__builtin_frame_address(0)); \
            ser_write("\n"); \
        } \
    } \
} while (0)

#else
#define PF_RAG(fn) do {} while (0)
#endif

#endif /* CATOS_PF_RAG_H */
