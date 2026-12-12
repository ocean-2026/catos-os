#ifndef LOCK_H
#define LOCK_H

/*
 * lock.h - J7 并发原语：mutex + waitqueue（非抢占单核心）。
 *
 * 语义口径（一句话，见 docs/developer/93-设计规格/kernel/J7-…）：
 *   非抢占下 mutex 保护的是睡眠/唤醒交接点，不是 CPU 并行。
 *
 * 约束（本轮不做）：无优先级继承、不抢占、单核；调度策略不变。
 * 临界区内禁止睡眠：mutex_lock 阻塞前释放底层保护，wq_sleep 才让出 CPU。
 *
 * ISR 安全：wq_wake_one / wq_wake_all 可在中断关闭或 ISR 上下文调用——
 * 不睡眠、不调度、不分配内存，只摘链 + 置 runnable。
 */

#include <stdint.h>
#include "task.h"

#define WQ_WAIT_MAX  MAX_TASKS

typedef struct {
    int       waiters[WQ_WAIT_MAX];   /* 阻塞者 tid；-1 空槽；幂等入队 */
    uint32_t  seq;                    /* wake_seq：每次 wake 先自增 */
    int       count;                  /* 当前排队数 */
} wq_t;

typedef struct mutex {
    int       owner;                  /* 持锁者 tid；-1 = 空闲 */
    int       depth;                  /* 同 tid 重入计数 */
    wq_t      wait;
} mutex_t;

/* ---- waitqueue -------------------------------------------------------- */
void wq_init(wq_t *q);
int  wq_add(wq_t *q, int tid);        /* 幂等；返回 1=新入队 0=已在队 */
void wq_remove(wq_t *q, int tid);
void wq_wake_one(wq_t *q);            /* ISR 安全：队首出队置 READY */
void wq_wake_all(wq_t *q);            /* ISR 安全：全员出队置 READY */
void wq_sleep(wq_t *q);               /* 入队 + 置睡眠态在同一 cli 段内原子完成 */

/* ---- mutex ------------------------------------------------------------ */
void mutex_init(mutex_t *m);
int  mutex_trylock(mutex_t *m, int tid);   /* 0=失败未持有；1=拿到 */
void mutex_lock(mutex_t *m, int tid);
void mutex_unlock(mutex_t *m, int tid);

/* ---- probe（shell `locktest` 命令；J7 四条判据串口 LK: 行） ----------- */
void locktest_cmd(void);
/* 定时器 ISR 钩子：探针模拟 ISR 上下文驱动合成生产者（见 lock.c）。 */
void locktest_tick_hook(void);

/* ---- 保存/恢复中断标志（嵌套安全） ------------------------------------ */
static inline uint32_t lock_irq_save(void) {
    uint32_t f;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(f) : : "memory");
    return f;
}
static inline void lock_irq_restore(uint32_t f) {
    __asm__ volatile ("pushl %0; popfl" : : "r"(f) : "memory");
}

#endif /* LOCK_H */
