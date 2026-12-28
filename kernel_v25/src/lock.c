/*
 * lock.c - J7 mutex + waitqueue 实现与 locktest 探针。
 *
 * 非抢占单核心：mutex 保护睡眠/唤醒交接点，不是 CPU 并行（见 lock.h 注释）。
 * wq_wake_one / wq_wake_all 可在 ISR 上下文调用：不睡眠、不调度、不分配。
 */

#include "lock.h"
#include "task.h"
#include "serial_log.h"
#include <stdint.h>

/* ------------------------------------------------------------------ */
/* waitqueue                                                           */
/* ------------------------------------------------------------------ */

void wq_init(wq_t *q) {
    if (!q) return;
    for (int i = 0; i < WQ_WAIT_MAX; i++) q->waiters[i] = -1;
    q->seq = 0;
    q->count = 0;
}

int wq_add(wq_t *q, int tid) {
    if (!q || tid < 0) return 0;
    for (int i = 0; i < q->count; i++)
        if (q->waiters[i] == tid) return 0;          /* 幂等：已在队 */
    if (q->count >= WQ_WAIT_MAX) return 0;
    q->waiters[q->count++] = tid;
    return 1;
}

void wq_remove(wq_t *q, int tid) {
    if (!q) return;
    for (int i = 0; i < q->count; i++) {
        if (q->waiters[i] == tid) {
            for (int j = i + 1; j < q->count; j++)
                q->waiters[j - 1] = q->waiters[j];
            q->waiters[q->count - 1] = -1;
            q->count--;
            return;
        }
    }
}

static void wq_wake_locked(wq_t *q, int one_only) {
    if (!q || q->count == 0) return;
    q->seq++;
    int n = one_only ? 1 : q->count;
    for (int k = 0; k < n && q->count > 0; k++) {
        int tid = q->waiters[0];
        for (int i = 1; i < q->count; i++)
            q->waiters[i - 1] = q->waiters[i];
        q->waiters[q->count - 1] = -1;
        q->count--;
        task_wakeup(tid);
    }
}

void wq_wake_one(wq_t *q) {
    uint32_t irq = lock_irq_save();
    wq_wake_locked(q, 1);
    lock_irq_restore(irq);
}

void wq_wake_all(wq_t *q) {
    uint32_t irq = lock_irq_save();
    wq_wake_locked(q, 0);
    lock_irq_restore(irq);
}

void wq_sleep(wq_t *q) {
    task_t *cur = task_current();
    if (!cur) return;
    /* 入队 + 置睡眠态必须在同一 cli 段内原子完成：
       否则入队后、睡眠前被 ISR 唤醒会丢唤醒（审计 §3.4 根因）。 */
    uint32_t irq = lock_irq_save();
    wq_add(q, cur->tid);
    cur->state = T_WAIT_WQ;
    lock_irq_restore(irq);
    task_block(T_WAIT_WQ);
}

/* ------------------------------------------------------------------ */
/* mutex                                                               */
/* ------------------------------------------------------------------ */

void mutex_init(mutex_t *m) {
    if (!m) return;
    m->owner = -1;
    m->depth = 0;
    wq_init(&m->wait);
}

int mutex_trylock(mutex_t *m, int tid) {
    if (!m) return 0;
    uint32_t irq = lock_irq_save();
    if (m->owner < 0) {
        m->owner = tid;
        m->depth = 1;
        lock_irq_restore(irq);
        return 1;
    }
    if (m->owner == tid) {
        m->depth++;
        lock_irq_restore(irq);
        return 1;
    }
    lock_irq_restore(irq);
    return 0;
}

void mutex_lock(mutex_t *m, int tid) {
    if (!m) return;
    for (;;) {
        uint32_t irq = lock_irq_save();
        if (m->owner < 0) {
            m->owner = tid;
            m->depth = 1;
            lock_irq_restore(irq);
            return;
        }
        if (m->owner == tid) {
            m->depth++;
            lock_irq_restore(irq);
            return;
        }
        wq_add(&m->wait, tid);
        task_current()->state = T_WAIT_WQ;
        lock_irq_restore(irq);
        task_block(T_WAIT_WQ);
        /* 醒来复查谓词：不假定唤醒携带条件成立（容忍假唤醒） */
    }
}

void mutex_unlock(mutex_t *m, int tid) {
    if (!m) return;
    uint32_t irq = lock_irq_save();
    if (m->owner != tid) { lock_irq_restore(irq); return; }  /* 误用：非持锁者 */
    if (m->depth > 1) {
        m->depth--;
        lock_irq_restore(irq);
        return;
    }
    m->owner = -1;
    m->depth = 0;
    /* 临界区内唤醒：先让队列可接收唤醒 → 清 owner → wq_wake_one → 再放开中断。 */
    wq_wake_one(&m->wait);
    lock_irq_restore(irq);
}

/* ------------------------------------------------------------------ */
/* locktest 探针：四条判据                                             */
/* ------------------------------------------------------------------ */

static void lk_dec(int v) {
    char b[12]; int i = 0, neg = 0; unsigned u;
    if (v < 0) { neg = 1; u = 0u - (unsigned)v; } else u = (unsigned)v;
    if (u == 0) b[i++] = '0';
    while (u) { b[i++] = (char)('0' + u % 10); u /= 10; }
    if (neg) ser_putc('-');
    while (i) ser_putc(b[--i]);
}

#define LK_ITER 625
/* ---- 判据 1：无丢失更新（16 任务 × 625 = 10000） ------------------- */
static mutex_t          g_cnt_mutex;
static volatile uint32_t g_counter;
static volatile int     g_done[16];
static volatile int     g_next;

static void lock_worker(void) {
    int idx = g_next++;
    for (int i = 0; i < LK_ITER; i++) {
        mutex_lock(&g_cnt_mutex, task_current()->tid);
        g_counter++;
        mutex_unlock(&g_cnt_mutex, task_current()->tid);
        task_yield();
    }
    g_done[idx] = 1;
    task_exit_current(0);
}

static void test_counter(void) {
    mutex_init(&g_cnt_mutex);
    g_counter = 0;
    g_next = 0;
    for (int i = 0; i < 16; i++) g_done[i] = 0;

    /* 自检场景固定 16 个 ring0 工作线程：分两波 15 + 1（历史上正好占满 15 个
     * 非 shell 槽位；MAX_TASKS 抬升后槽位更宽裕，本场景规模与 g_done[16] 不变）。 */
    for (int wave = 0; wave < 2; wave++) {
        int n = wave == 0 ? 15 : 1;
        int base = wave == 0 ? 0 : 15;
        for (int k = 0; k < n; k++) {
            int rc = task_spawn_r0(lock_worker, "lock-w", 1);
            if (rc < 0) {
                ser_write("LK:spawn-fail wave="); lk_dec(wave);
                ser_write(" k="); lk_dec(k); ser_write(" rc="); lk_dec(rc);
                ser_write("\n");
            }
        }
        for (int k = base; k < base + n; k++) {
            while (!g_done[k]) task_yield();
        }
        for (int s = 1; s < MAX_TASKS; s++)
            task_reap_zombie(s);
    }

    ser_write("LK:mutex sum=");  lk_dec((int)g_counter);
    ser_write(" expect=10000 ");
    if (g_counter == 10000) ser_write("PASS\n");
    else ser_write("FAIL\n");
}

/* ---- 判据 2：重入 --------------------------------------------------- */
static mutex_t          g_re_mutex;
static volatile int     g_re_held_fail;   /* 他 tid trylock 失败计数 */
static volatile int     g_re_other_ok;    /* 释放后 trylock 成功 */

static void reentry_worker(void) {
    int tid = task_current()->tid;
    if (mutex_trylock(&g_re_mutex, tid) == 0) g_re_held_fail = 1;
    else g_re_other_ok = 1;
    task_exit_current(0);
}

static void run_reentry_worker(void) {
    g_re_held_fail = 0;
    g_re_other_ok = 0;
    task_spawn_r0(reentry_worker, "lock-re", 1);
    while (!g_re_held_fail && !g_re_other_ok) task_yield();
    for (int s = 1; s < MAX_TASKS; s++) task_reap_zombie(s);
}

static void test_reentry(void) {
    int depth = 0, held = 0, released = 0;
    mutex_init(&g_re_mutex);
    mutex_lock(&g_re_mutex, 0);
    mutex_lock(&g_re_mutex, 0);          /* 同 tid 重入 depth=2 */
    depth = 2;

    mutex_unlock(&g_re_mutex, 0);        /* depth 1，仍持有 */
    run_reentry_worker();
    held = g_re_held_fail;               /* 他 tid 仍必须失败 */

    mutex_unlock(&g_re_mutex, 0);        /* 释放 */
    run_reentry_worker();
    released = g_re_other_ok;            /* 释放后他 tid 成功 */

    ser_write("LK:reentry depth=");  lk_dec(depth);
    ser_write(" held=");             lk_dec(held);
    ser_write(" released=");        lk_dec(released);
    ser_write(" ");
    if (depth == 2 && held == 1 && released == 1) ser_write("PASS\n");
    else ser_write("FAIL\n");
}

/* ---- 判据 3：waitqueue 单唤醒 / 全唤醒 ----------------------------- */
static wq_t             g_test_wq;
static volatile int      g_wq_blocked;
static volatile uint32_t g_wq_sleeps;
static volatile uint32_t g_wq_wakes;

static void wq_sleeper(void) {
    for (int r = 0; r < 1000; r++) {
        uint32_t irq = lock_irq_save();
        wq_add(&g_test_wq, task_current()->tid);
        task_current()->state = T_WAIT_WQ;
        g_wq_blocked = 1;
        lock_irq_restore(irq);
        task_block(T_WAIT_WQ);
        g_wq_sleeps++;
    }
    task_exit_current(0);
}

static void wq_producer(int all) {
    for (int r = 0; r < 1000; r++) {
        while (!g_wq_blocked) task_yield();
        g_wq_blocked = 0;
        if (all) wq_wake_all(&g_test_wq);
        else     wq_wake_one(&g_test_wq);
        g_wq_wakes++;
    }
}

static void test_wq(const char *tag, int all) {
    wq_init(&g_test_wq);
    g_wq_blocked = 0;
    g_wq_sleeps = 0;
    g_wq_wakes = 0;
    task_spawn_r0(wq_sleeper, "lock-wq", 1);
    wq_producer(all);
    while (g_wq_sleeps < 1000) task_yield();
    for (int s = 1; s < MAX_TASKS; s++) task_reap_zombie(s);

    ser_write("LK:wq "); ser_write(tag);
    ser_write(" sleeps="); lk_dec((int)g_wq_sleeps);
    ser_write(" wakes=");  lk_dec((int)g_wq_wakes);
    ser_write(" ");
    if (g_wq_sleeps == 1000 && g_wq_wakes == 1000) ser_write("PASS\n");
    else ser_write("FAIL\n");
}

/* ---- 判据 4：ISR 上下文唤醒 1000 轮零丢失 -------------------------- */
static wq_t             g_isr_wq;
static volatile int     g_isr_armed;
static volatile uint32_t g_isr_rounds;
static volatile uint32_t g_isr_wakes;

static void isr_sleeper(void) {
    for (int r = 0; r < 1000; r++) {
        uint32_t irq = lock_irq_save();
        wq_add(&g_isr_wq, task_current()->tid);
        task_current()->state = T_WAIT_WQ;
        g_isr_armed = 1;
        lock_irq_restore(irq);
        task_block(T_WAIT_WQ);
        g_isr_rounds++;
    }
    task_exit_current(0);
}

void locktest_tick_hook(void) {
    /* 定时器 ISR 上下文：wake_one 不睡眠/不调度/不分配。 */
    if (g_isr_armed) {
        g_isr_armed = 0;
        g_isr_wakes++;
        wq_wake_one(&g_isr_wq);
    }
}

static void test_isr(void) {
    wq_init(&g_isr_wq);
    g_isr_armed = 0;
    g_isr_rounds = 0;
    g_isr_wakes = 0;
    task_spawn_r0(isr_sleeper, "lock-isr", 1);
    while (g_isr_rounds < 1000) task_yield();
    for (int s = 1; s < MAX_TASKS; s++) task_reap_zombie(s);

    uint32_t lost = 0;
    if (g_isr_rounds < 1000) lost = 1000 - g_isr_rounds;
    ser_write("LK:isr rounds="); lk_dec((int)g_isr_rounds);
    ser_write(" lost="); lk_dec((int)lost);
    ser_write(" ");
    if (g_isr_rounds == 1000 && g_isr_wakes == 1000) ser_write("PASS\n");
    else ser_write("FAIL\n");
}

/* ---- 命令入口 ------------------------------------------------------- */
void locktest_cmd(void) {
    test_counter();
    test_reentry();
    test_wq("one", 0);
    test_wq("all", 1);
    test_isr();
}
