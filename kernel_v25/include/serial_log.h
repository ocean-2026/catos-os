#ifndef CATOS_SERIAL_LOG_H
#define CATOS_SERIAL_LOG_H

/*
 * serial_log.h -- v2.59-crashscreen P0-1: polled COM1 (0x3F8) channel
 * shared by the exception dispatcher and the crash screen.
 *
 * Contract for the crash path:
 *   - every write waits on LSR.THRE with a SHORT cycle guard; if the UART
 *     never becomes ready the byte is DROPPED, the caller is never blocked.
 *   - the channel does not allocate, lock, sleep or touch the FS / IME.
 *   - it is safe to call from a second, nested panic entry: the guard caps
 *     total work per character.
 */
#include <stdint.h>

/* Poll one byte out to COM1.  Drops on timeout; never blocks. */
void ser_putc(const char c);

/* Poll a NUL-terminated ASCII string out to COM1. */
void ser_write(const char *s);

/* Non-blocking COM1 RX: next pending byte 0..255, or -1 when empty. */
int ser_try_getc(void);

/* Hex helper: tag + 8-digit hex + trailing space. */
void ser_hex(const char *tag, uint32_t v);

/* ---- T-2026-12-12-07 崩溃前环形缓冲（BUG-B 可观测化） ---------------------
 * 固定 .bss 环形记录最近 32 条 GUI/设置窗路径事件；异常入口一次性吐出，
 * 让「崩前最后几步」能直接从串口读出来。只写内存，不分配、不加锁。 */
void crash_note(char tag, int32_t a, int32_t b, int32_t c);
void crash_set_win(uint32_t id, uint32_t w, uint32_t h,
                   uint32_t pool, uint32_t heap);
uint32_t crash_win_id(void);
/* 把环形缓冲按时间顺序一次性打到 COM1（重入保护）。 */
void crash_ring_dump(void);

#endif /* CATOS_SERIAL_LOG_H */
