/* task.c - processes, the scheduler and the int 0x80 system-call layer.
 * See task.h for the design overview.
 *
 * Scheduling model (kernel non-preemptive, user preemptive):
 *   - ring0 code (shell, syscalls) never gets switched asynchronously;
 *     it yields cooperatively via task_yield()/task_block()
 *   - ring3 user code is preempted directly by the PIT ISR
 *     (sched_timer_tick swaps to another task's saved frame) and at
 *     system-call exits
 *   - when nothing is runnable the idle loop parks the current task and
 *     spins on hlt + net_poll until an interrupt makes someone runnable
 */

#include "task.h"
#include "locale.h"
#include "kstring.h"
#include "intr.h"
#include <stddef.h>
#include "lock.h"
#include "fpu.h"
#include "usb.h"
#include "io.h"
#include "vga.h"
#include "render.h"      /* v2.7 display front-end (mode policy + styles) */
#include "svga.h"       /* VMware SVGA II FIFO refresh (svga_tick) */
#include "keyboard.h"
#include "fs.h"
#include "fat.h"
#include "net.h"
#include "ce.h"
#include "gui/decl.h"   /* P3: ce_blk_rec_t / ce_blk_event_t */
#include "hw.h"
#include "paging.h"
#include "vma.h"     /* for vma_t */
#include "dl.h"      /* Stage 2A: CSO1 fixed-base shared object */
#include "fcache.h"  /* Stage 2B: fd table + read-only file page cache */
#include "kvheap.h"  /* Stage 3A-1: page-backed kernel heap (per-thread stacks) */
#include "snd.h"     /* v2.11 SB16 PCM audio syscalls */
#include "gfx24.h"   /* v2.12 24bpp truecolour drawing */
#include "mouse.h"   /* P1 (v2.69): mouse_get_state() for CE desktop slots 66-68 */
#include "serial_log.h" /* v2.81: GUI:deny / cv_* breadcrumbs on COM1 */
#include "posix_proc.h" /* posix-1206: minimal fork/exec/waitpid compat */

/* Spawn/sched/syscall breadcrumbs.  Off by default: a release kernel must not
 * flood COM1.  Build with -DCATOS_SPAWN_TRACE=1 to re-enable the diag lines. */
#ifndef CATOS_SPAWN_TRACE
#define CATOS_SPAWN_TRACE 0
#endif

/* PF:KS print-only ksp guard (复核报告-B §24.6.1).  Off by default; build
 * with -DCATOS_PF_KSP_GUARD=1.  Before cpu_switch_to, sanity-check the
 * incoming cooperative frame's saved RA (+0x10) and saved ebp (+0x0c).
 * DIAGNOSTIC ONLY: prints a COM1 line; it never aborts, never changes
 * control flow or the return value. */
#ifndef CATOS_PF_KSP_GUARD
#define CATOS_PF_KSP_GUARD 0
#endif

/* CATOS_RX_TRACE: off-by-default diagnostic breadcrumbs for the Links
 * plain-HTTP trace round (v298-links-http2).  Build with RX_TRACE=1 (build.sh
 * maps it to -DCATOS_RX_TRACE=1).  Every line added under this guard is a
 * read-only COM1 record; it never changes control flow or return values.
 * Delivery build compiles this out; the macro stays 0 in the release tree. */
#ifndef CATOS_RX_TRACE
#define CATOS_RX_TRACE 0
#endif

#ifdef CATOS_BENCH
#include "perf.h"    /* perf_now(): bench-only rdtsc split timing */
#endif

extern void net_poll(void);extern int  net_http_get(const char *url, char *out, int max);
extern int  net_dns_lookup(const char *host, uint8_t ip[4]);
extern int  net_udp_send(const char *ipstr, uint16_t port, const uint8_t *data, uint32_t len);
extern int  net_udp_recv(char *ipstr, int *port, uint8_t *buf, int max);
extern int  net_ping(const char *ipstr);
extern int  net_init(void);
extern int  net_tcp_connect(const uint8_t *peer, uint16_t port);
extern int  net_tcp_send(const uint8_t *data, int len);
extern int  net_tcp_recv(uint8_t *buf, int max, long ticks);
extern void net_tcp_reset(void);
extern int  net_tcp_active(void);
extern int  net_tcp_rxlen(void);
extern int  net_tcp_eof(void);
/* SAK 安全模式：活动期间 CE 事件轮询过滤按键（src/gui/sak.c）。 */
extern int  gui_sak_active(void);
extern int  net_up(void);
extern uint8_t net_our_ip[4];
extern volatile uint32_t timer_ticks;

/* v2.81 isolated canvas channel (src/gui/cvchan.c). */
extern int  cvchan_create(task_t *t, int w, int h, ce_canvas_t *out);
extern int  cvchan_present(task_t *t, const cv_present_t *r);
extern int  cvchan_destroy(task_t *t, int res);
extern void cvchan_task_cleanup(task_t *t);
extern int  decl_commit(task_t *t, const void *recs, int n,
                        const char *strings, int slen);
extern int  decl_event_poll(task_t *t, ce_blk_event_t *ev, int timeout_ms);
extern int  decl_image_load(task_t *t, const char *path);
extern int  decl_image_free(task_t *t, int res);
extern int  decl_text_width(const char *s);
extern void decl_task_cleanup(task_t *t);

/* cap2: decl channel v2 (src/gui/decl.c). */
extern uint32_t decl_caps(void);
extern int  decl_commit2(task_t *t, const void *recs, int n,
                         const char *strings, int slen, uint32_t rec_size);
extern int  decl_event_poll2(task_t *t, ce_blk_event2_t *ev, int timeout_ms);

/* Command-drawing gate: a CE-origin call to a banned pixel entry is logged
 * on COM1 as `GUI:deny <slot> pid=<tid>` and answered E_EPERM.  Kernel-
 * internal pixel paths (be_vbe24, compositor blit, image/browser decode)
 * never pass through this dispatcher, and the CON_ORIGIN_KERNEL crash screen
 * switches mode directly in the render layer, so neither is gated here. */
static void sd_dec(int v) {
    char tmp[12]; int n = 0; unsigned int u;
    if (v < 0) { ser_putc('-'); u = (unsigned int)(-(int)v); }
    else u = (unsigned int)v;
    if (u == 0) { ser_putc('0'); return; }
    while (u) { tmp[n++] = (char)('0' + u % 10); u /= 10; }
    while (n) ser_putc(tmp[--n]);
}

static void sys_deny(const char *slot, int tid) {
    ser_write("GUI:deny "); ser_write(slot);
    ser_write(" pid="); sd_dec(tid); ser_write("\n");
}

/* ---- tiny helpers ------------------------------------------------------ */

static void w(const char *s) { vga_write(s); }

static void whex(uint32_t v) {
    static const char *h = "0123456789abcdef";
    char b[11]; b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 8; i++) b[2 + i] = h[(v >> (28 - i * 4)) & 0xF];
    b[10] = 0; w(b);
}

static void wdec(int v) {
    char b[12]; int i = 0, neg = 0;
    unsigned u = (unsigned)v;
    if (v < 0) { neg = 1; u = 0u - u; }
    if (u == 0) b[i++] = '0';
    while (u) { b[i++] = (char)('0' + u % 10); u /= 10; }
    char o[13]; int j = 0;
    if (neg) o[j++] = '-';
    while (i) o[j++] = b[--i];
    o[j] = 0; w(o);
}


/* ---- task table -------------------------------------------------------- */

static task_t  tasks[MAX_TASKS];
static task_t *cur_task;
static task_t  idle_task_v;              /* pseudo-task for the idle loop */
static uint8_t idle_stack[4096] __attribute__((aligned(16)));
static int     tasks_on;
static uint32_t idle_ticks_v;      /* ticks burned in the idle loop */
static volatile int need_resched;
/* preempt nesting depth: >0 inside a kernel critical section; the tick and
 * syscall-exit paths defer rescheduling until it drops back to 0.  Single core,
 * so a plain int suffices (no atomic). */
static volatile int preempt_depth_v;

void preempt_disable(void) { preempt_depth_v++; }
void preempt_enable(void)  { if (preempt_depth_v > 0) preempt_depth_v--; }
int  preempt_depth(void)   { return preempt_depth_v; }

/* one 8 KiB kernel stack per ring3 slot, in .bss */
static uint8_t task_kstacks[MAX_TASKS - 1][8192] __attribute__((aligned(16)));

/* v2.5: the big static ce_bounce[CE_MAX_IMAGE+32] (256 KiB .bss) is gone;
 * task_spawn_ce now walks the FAT chain directly into the mapped user
 * pages using a small cluster buffer (see task_spawn_ce). */

/* per-task directory listing snapshot for the ls syscalls */
typedef struct { char name[24]; uint32_t size; uint8_t isdir; } ls_ent_t;
#define LS_MAX 64
static ls_ent_t ls_buf[MAX_TASKS][LS_MAX];

/* ---- E3: per-task syscall staging buffers ------------------------------
 *
 * A syscall that can block mid-call (task_block / task_sleep_ticks) switches
 * to another task while still holding its kernel snapshot.  A function-level
 * static buffer is then shared across tasks: the second task's snapshot
 * clobbers the first one's bytes (real corruption, not a theoretical risk).
 * These slots are indexed by tid, mirroring ls_buf[].  Only paths that can
 * reach a blocking point get a private buffer; non-blocking string/network
 * helpers keep their existing static buffers (rationale in the E3 report).
 */
#define E3_WR_CHUNK   257
#define E3_RL_MAX     256
#define E3_FR_MAX     16384
#define E3_FW_CHUNK   4096
#define E3_PIPE_SLOT  4096
#define E3_UR_MAX     2048
static char e3_wr_buf[MAX_TASKS][E3_WR_CHUNK];   /* SYS_WRITE snapshot      */
static char e3_rl_buf[MAX_TASKS][E3_RL_MAX];    /* SYS_READLINE snapshot   */
static char e3_fr_buf[MAX_TASKS][E3_FR_MAX];     /* SYS_FILE_READ snapshot  */
static char e3_fw_buf[MAX_TASKS][E3_FW_CHUNK];  /* SYS_FILE_WRITE snapshot */
static char e3_pw_buf[MAX_TASKS][E3_PIPE_SLOT];  /* SYS_PIPE_WRITE snapshot */
static char e3_pr_buf[MAX_TASKS][E3_PIPE_SLOT];  /* SYS_PIPE_READ snapshot  */
static char e3_ur_buf[MAX_TASKS][E3_UR_MAX];    /* SYS_NET_UDP_RECV payload*/
static char e3_ur_ip[MAX_TASKS][24];            /* SYS_NET_UDP_RECV ip     */

#ifdef CATOS_BENCH
/* ---- spawn/exit sub-step profiling (bench diagnostics only) ------------
 * Accumulators split the wait_child() exit window into: child ring3 +
 * syscalls until SYS_EXIT, each task_cleanup() sub-step, the parent wake,
 * and the parent-side block->wake wait.  Read out one [perf] line per exit.
 */
static uint64_t g_sp_resume_tsc[MAX_TASKS];
static struct {
    uint64_t user;        /* child switched-in -> SYS_EXIT entry            */
    uint64_t cleanup;     /* whole task_cleanup()                           */
    uint64_t cr3;         /* switch CR3 back to kdir                        */
    uint64_t destroy;     /* task_space_destroy()                           */
    uint64_t vma;         /* VMA node list free                             */
    uint64_t pipe;        /* pipe_task_cleanup()                            */
    uint64_t console;     /* console release                                */
    uint64_t banner;      /* exit banner vga_write                          */
    uint64_t wake;        /* autoreap + parent wake                         */
    uint64_t wait_parent; /* parent: task_wait_child block -> wake          */
    uint64_t sys[64];     /* per-syscall kernel time (ring3 callers only)   */
    uint64_t wr_copy;     /* SYS_WRITE: user-string snapshot phase          */
    uint64_t wr_paint;    /* SYS_WRITE: console / ring output phase         */
    uint32_t exits;
} g_sp;
extern uint64_t g_sp_pt_free, g_sp_pt2_free, g_sp_tab_free;
extern uint32_t g_sp_frames;
extern uint64_t g_sp_scroll_cycles;
extern uint32_t g_sp_scroll_calls, g_sp_scroll_bytes;

/* Light-axis syscall kernel-segment probe.  Armed only by bench_light.c
 * around the ring3 benchrt probe; production builds omit this entirely.
 * Bucket map mirrors extapp/benchrt.c:
 *   0 = SYS_GETTID (nr 34), 1 = SYS_WRITE (nr 0), 2 = SYS_FILE_READ (nr 39).
 * perf_sc_kern[k] = summed rdtsc delta from dispatcher entry to return,
 * i.e. the kernel handler segment only (trap/iret live outside this span). */
int      perf_sc_collect = 0;
uint64_t perf_sc_kern[3] = {0, 0, 0};
uint32_t perf_sc_count[3] = {0, 0, 0};
/* file_read syscall boundary segments: pre = u2k_str + validate_uaddr +
 * perm check; copyout = copy_to_user back to the caller.  The middle
 * fs_read_at body is split out in fs.c (perf_fs_resolve/chain/ide/mem). */
uint64_t perf_fr_pre = 0, perf_fr_copyout = 0;
#endif

static void idle_main(void);

/* #243 b39: task 0 (ring0 shell + GUI main loop) dedicated kernel stack.
 * Previously task 0 ran on the 16 KiB boot stack while its kstack_top was 0. */
static uint8_t task0_kstack_buf[32768] __attribute__((aligned(16)));
uint32_t task0_kstack_top_get(void) {
    return (uint32_t)(task0_kstack_buf + sizeof(task0_kstack_buf));
}

task_t *task_current(void) { return cur_task; }
task_t *task_by_tid(int tid) {
    if (tid < 0 || tid >= MAX_TASKS) return 0;
    return tasks[tid].state != T_UNUSED ? &tasks[tid] : 0;
}
int tasks_ready(void) { return tasks_on; }
uint32_t task_uptime_ms(void) { return timer_ticks * 10; }
int console_owner_tid(void);
void console_wake_all(void);

void tasks_init(void) {
    for (int i = 0; i < MAX_TASKS; i++) tasks[i].state = T_UNUSED;
    /* task 0 = the shell: ring0, running on the boot stack */
    tasks[0].tid = 0;
    tasks[0].state = T_RUNNING;
    tasks[0].uid = UID_ROOT;
    tasks[0].gid = 0;
    tasks[0].caps = CAP_ALL;    /* boot shell = root, all capabilities */
    tasks[0].ring0 = 1;
    tasks[0].resume_frame = 0;
    tasks[0].parent = 0;
    tasks[0].proc = 0; tasks[0].is_thread = 0; tasks[0].detached = 0;
    tasks[0].tls_va = 0; tasks[0].thr_stack_va = 0; tasks[0].thread_ret = 0;
    tasks[0].waiter = 0; tasks[0].kstack_va = 0;
    tasks[0].space.pt = 0;
    tasks[0].space.dir = 0;
    tasks[0].vm = 0;                           /* ring0: no user VMA list */
    tasks[0].name[0] = 's'; tasks[0].name[1] = 'h'; tasks[0].name[2] = 'e';
    tasks[0].name[3] = 'l'; tasks[0].name[4] = 'l'; tasks[0].name[5] = 0;
    cur_task = &tasks[0];
    tasks[0].kstack_top = task0_kstack_top_get();

    /* the idle pseudo-task: ring0, parked on its own stack.  ksp MUST be
     * initialized - the first schedule_to(&idle) loads it directly into
     * esp, and a zero ksp would unwind the real-mode IVT as a stack. */
    idle_task_v.tid = -1;
    idle_task_v.state = T_READY;
    idle_task_v.uid = UID_ROOT;
    idle_task_v.gid = 0;
    idle_task_v.caps = CAP_ALL;
    idle_task_v.ring0 = 1;
    idle_task_v.resume_frame = 0;
    idle_task_v.kstack_top = (uint32_t)idle_stack + sizeof(idle_stack);
    /* hand-built cpu_switch_to frame: pop edi/esi/ebx/ebp (zeros) then
     * ret -> idle_main.  Without this the first park into idle would
     * "return" from an empty stack. */
    *(uint32_t *)(idle_task_v.kstack_top - 4) = (uint32_t)idle_main;
    idle_task_v.ksp = idle_task_v.kstack_top - 20;
    idle_task_v.space.pt = 0;
    idle_task_v.space.dir = 0;
    idle_task_v.vm = 0;                           /* ring0: no user VMA list */
    idle_task_v.name[0] = 'i'; idle_task_v.name[1] = 'd'; idle_task_v.name[2] = 'l';
    idle_task_v.name[3] = 'e'; idle_task_v.name[4] = 0;

    tasks_on = 1;
}

/* ---- scheduler core ---------------------------------------------------- */

static task_t *pick_ready(void) {
    int start = cur_task ? cur_task->tid : 0;
    for (int k = 1; k <= MAX_TASKS; k++) {
        int i = (start + k) % MAX_TASKS;
        if (tasks[i].state == T_READY) return &tasks[i];
    }
    return 0;
}

static void tls_apply(task_t *t);
static int  thread_create(task_t *parent, uint32_t entry, uint32_t arg);
static void thread_exit_current(int retval) __attribute__((noreturn));
static int  thread_join(task_t *caller, int tid);
static int  thread_detach(int tid);

/* enter `next` from ring0 context; never call from an ISR.
 * NOTE: this is intentionally NOT noreturn - the cpu_switch_to path
 * returns when this task is rescheduled later, and GCC must keep the
 * callers' return paths alive (a noreturn here made the rescheduled
 * task return into optimized-away frames -> jump to garbage). */
static void schedule_to(task_t *next) {
    task_t *prev = cur_task;
    /* v2.92.3 b43 根因修复：next==prev 自调度（task_yield 在只有自己可运行时
     * pick_ready 回绕返回自己）此前仍会走 cpu_switch_to(&prev->ksp, next->ksp)。
     * C 实参在调用前求值：load_esp 取到的是上次被切出时的旧栈指针，而该帧槽
     * 已被后续正常调用复写（run-03 VK:BAD ra=00000001）。这里直接原地返回，
     * 不进入切换；真正的任务间切换仍完整执行下方 b43/PF 校验。 */
    if (next == prev) {
        next->state = T_RUNNING;
        return;
    }
    /* #243 b39 方案①真正版: 任务0(shell/GUI 主循环)不再跑在 boot 主栈上,
     * 改为在 tasks_init() 分配的专属内核栈 task0_kstack 上运行(见 kernel.c),
     * 因此协作式 cpu_switch_to 的保存帧与任务内核栈不再交叉。原 b36/b37/b38
     * 的"主栈上下文跳过切换"守卫会让其它任务饿死, 已移除. */
    cur_task = next;
#ifdef CATOS_BENCH
    if (next->tid >= 0 && next->tid < MAX_TASKS)
        g_sp_resume_tsc[next->tid] = perf_now();
#endif
    next->state = T_RUNNING;
    next->switches++;
    tls_apply(next);              /* Stage 3A-3: point GS_BASE at its TLS block */
    fpu_on_switch();              /* Stage 1: lazy FPU, incoming task traps #NM */
#if CATOS_SPAWN_TRACE
    {
        ser_write("[SCHED] tid="); ser_hex("", next->tid);
        ser_hex(" ring0=", next->ring0); ser_hex(" rframe=", next->resume_frame);
        ser_hex(" ksp=", next->ksp);
        if (next->resume_frame && !next->ring0) {
            int_frame_t *df = (int_frame_t *)next->ksp;
            ser_hex(" eip=", df->eip); ser_hex(" cs=", df->cs);
            ser_hex(" gs=", df->gs); ser_hex(" ds=", df->ds); ser_hex(" ss=", df->ss);
        }
        ser_write("\n");
    }
#endif
    if (next->ring0 || !next->resume_frame) {
        prev->resume_frame = 0;          /* cooperative frame */
        if (!next->ring0) {
            tss_set_kstack(next->kstack_top);  /* its next trap must land
                                                  on ITS kernel stack    */
            cpu_cr3_write(next->space.dir);    /* and its USER pages must
                                                  map when it returns to
                                                  ring3 (e.g. after an
                                                  exit reset cr3 to kdir) */
        }
#if CATOS_PF_KSP_GUARD
        {
            /* 复核-B §24.6.1:  incoming cooperative frame sanity check.
             * Read-only; on mismatch print one COM1 line, then continue. */
            uint32_t gks = next->ksp;
            int g_ks_ok = (gks >= 0x011d78a0u && gks < 0x011db8a0u) ||
                          (gks >= 0x011f0000u && gks < 0x011fc000u) ||   /* b30: 主内核栈 */
                          (gks >= 0x01300000u && gks < 0x0133f000u);    /* b30: 全部 task_kstacks */
            if (g_ks_ok) {
                uint32_t g_edi = *(uint32_t *)(gks + 0x00);
                uint32_t g_esi = *(uint32_t *)(gks + 0x04);
                uint32_t g_ebx = *(uint32_t *)(gks + 0x08);
                uint32_t g_ebp = *(uint32_t *)(gks + 0x0c);
                uint32_t g_ra  = *(uint32_t *)(gks + 0x10);
                uint32_t g_w14 = *(uint32_t *)(gks + 0x14);
                int ra_ok = g_ra >= 0x01000000u && g_ra < 0x01b00000u;
                int ebp_ok = (g_ebp >= 0x011d78a0u && g_ebp < 0x011db8a0u) ||
                             (g_ebp >= 0x011f58a0u && g_ebp < 0x011f98a0u) ||
                             (g_ebp >= 0x01300000u && g_ebp < 0x0133f000u);
                if (!ra_ok || !ebp_ok) {
                    ser_write("PF:KS ksp="); ser_hex("", gks);
                    ser_hex(" edi=", g_edi); ser_hex(" esi=", g_esi);
                    ser_hex(" ebx=", g_ebx); ser_hex(" ebp=", g_ebp);
                    ser_hex(" ra=", g_ra); ser_hex(" w14=", g_w14);
                    ser_hex(" tid=", next->tid);
                    ser_hex(" rf=", next->resume_frame);
                    ser_hex(" cur=", cur_task->tid);
                    ser_hex(" slot=", (uint32_t)&next->ksp);
                    ser_write("\n");
                    /* v2.91.1 P1 (#243): 协作帧非法 -> 拒绝切换并回 idle(ring0) 继续，
                     * 不执行野 ret；坏任务转 T_READY 等待下次被调度重试。 */
                    ser_write("PF:KSREFUSE tid="); ser_hex("", next->tid);
                    ser_hex(" cur=", prev ? prev->tid : 0xffffffffu);
                    ser_write("\n");
                    next->state = T_READY;
                    if (prev && prev != next) { cur_task = prev; prev->state = T_RUNNING; }
                    return;
                }
            } else {
                ser_write("PF:KS bad-ksp="); ser_hex("", gks);
                ser_hex(" tid=", next->tid);
                ser_hex(" rf=", next->resume_frame);
                ser_hex(" cur=", cur_task->tid);
                ser_hex(" slot=", (uint32_t)&next->ksp);
                ser_write("\n");
                ser_write("PF:KSREFUSE tid="); ser_hex("", next->tid);
                ser_hex(" cur=", prev ? prev->tid : 0xffffffffu);
                ser_write("\n");
                next->state = T_READY;
                if (prev && prev != next) { cur_task = prev; prev->state = T_RUNNING; }
                return;
            }
        }
#endif
        /* #243 b43 切换前校验: 即将恢复的协商帧 +0x10 必须是内核代码地址;
         * 不是则留证并拒绝切换(坏帧不执行野 ret)。 */
        {
            uint32_t nk = next->ksp;
            if (nk) {
                uint32_t ra = *(uint32_t *)(nk + 0x10);
                if (ra < 0x01000000u || ra >= 0x011f0000u) {
                    ser_write("VK:BAD next="); ser_hex("", (uint32_t)next->tid);
                    ser_hex(" prev=", prev ? (uint32_t)prev->tid : 0xffffffffu);
                    ser_hex(" nk=", nk); ser_hex(" ra=", ra);
                    ser_hex(" st=", next->state); ser_hex(" rf=", next->resume_frame);
                    ser_hex(" cur=", cur_task ? (uint32_t)cur_task->tid : 0xffffffffu);
                    ser_write("\n");
                    for (int i = -8; i < 16; i++)
                        ser_hex(" w=", *(uint32_t *)(nk + (uint32_t)(i * 4)));
                    ser_write("\n");
                    next->state = T_READY;
                    if (prev && prev != next) { cur_task = prev; prev->state = T_RUNNING; }
                    return;
                }
            }
        }
        cpu_switch_to(&prev->ksp, next->ksp);
        /* returned => we are `prev`, rescheduled onto our old stack */
#if CATOS_PF_KSP_GUARD
        {
            uint32_t rks = prev->ksp;
            int r_ok = (rks >= 0x011d78a0u && rks < 0x011db8a0u) ||
                       (rks >= 0x011f58a0u && rks < 0x011f98a0u) ||
                       (rks >= 0x01300000u && rks < 0x0133f000u);
            if (r_ok) {
                uint32_t rra = *(uint32_t *)(rks + 0x10);
                if (!(rra >= 0x01000000u && rra < 0x01b00000u)) {
                    ser_write("PF:SWAP after-return bad-ra="); ser_hex("", rra);
                    ser_hex(" ksp=", rks); ser_hex(" tid=", prev->tid);
                    ser_hex(" slot=", (uint32_t)&prev->ksp);
                    ser_write("\n");
                }
            } else {
                ser_write("PF:SWAP after-return bad-ksp="); ser_hex("", rks);
                ser_hex(" tid=", prev->tid); ser_write("\n");
            }
        }
#endif
        return;
    }
    /* park ourselves, then enter ring3 through its saved frame */
    /* v2.5 fix: the park path stores `prev` as a COOPERATIVE context
     * (cpu_switch_park_and_resume pushes callee-saved regs), so `prev`
     * must resume through cpu_switch_to, not through its old ISR frame. */
    prev->resume_frame = 0;
    cpu_switch_park_and_resume(&prev->ksp, next->ksp,
                               next->ring0 ? paging_kdir() : next->space.dir,
                               next->kstack_top);
}

static void schedule_to(task_t *next);

/* the idle entry: entered via a hand-built mini-frame the first time the
 * scheduler parks into idle (cpu_switch_to pops 4 regs + ret -> here).
 * Wakes on any interrupt (hlt), then hands the CPU to whoever is ready. */
static void idle_main(void) {
    for (;;) {

        need_resched = 0;
        if (net_up()) net_poll();
        cpu_idle_halt();                  /* wait for timer / keyboard */
        for (;;) {
            task_t *n = pick_ready();
            if (!n) break;
            schedule_to(n);               /* parks us; returns rescheduled */
        }
    }
}

static void reschedule(void) {
    task_t *n = pick_ready();
    if (n) { schedule_to(n); return; }
    /* nothing runnable: park into idle until an interrupt wakes someone */
    idle_task_v.state = T_READY;
    schedule_to(&idle_task_v);
    /* resumed: caller retries / continues */
}

/* ---- #59: per-task stdout ring (background jobs) ---------------------- */
void task_log_append(task_t *t, const char *buf, uint32_t len) {
    if (!t || !buf) return;
    for (uint32_t i = 0; i < len; i++) {
        uint16_t next = (uint16_t)((t->log_head + 1u) % (uint16_t)sizeof(t->log_buf));
        if (next == t->log_tail) {              /* ring full: drop oldest */
            t->log_tail = (uint16_t)((t->log_tail + 1u) % (uint16_t)sizeof(t->log_buf));
            t->log_lost++;
        }
        t->log_buf[t->log_head] = (uint8_t)buf[i];
        t->log_head = next;
    }
}

int task_log_pending(task_t *t) {
    if (!t) return 0;
    int n = (int)t->log_head - (int)t->log_tail;
    if (n < 0) n += (int)sizeof(t->log_buf);
    return n;
}

int task_log_drain(task_t *t, char *out, int max, uint32_t *lost) {
    if (!t || !out || max <= 0) return 0;
    int n = 0;
    while (n < max && t->log_tail != t->log_head) {
        out[n++] = (char)t->log_buf[t->log_tail];
        t->log_tail = (uint16_t)((t->log_tail + 1u) % (uint16_t)sizeof(t->log_buf));
    }
    if (lost) { *lost = t->log_lost; t->log_lost = 0; }
    return n;
}

/* v2.92.3 b43 回归自检（shell `vkprobe`）：
 * A) 自调度：把当前任务 ksp 指向 +0x10=1 的伪帧，直接 schedule_to(cur)，
 *    应原地返回且不改 ksp（旧实现会以旧 ksp 作 load_esp 跳进坏帧）。
 * B) 真坏切换：临时把 idle 任务 ksp 指向同样伪帧并调度它，b43 守卫必须
 *    打印 VK:BAD 并拒绝切换（cur 保持当前任务、目标回到 T_READY）。
 * 返回 0=PASS，非 0=FAIL。 */
int task_vk_selftest(void) {
    static uint32_t badframe[8] __attribute__((aligned(16)));
    for (int i = 0; i < 8; i++) badframe[i] = 0;
    badframe[4] = 0x00000001u;       /* +0x10: 非法 RA（run-03 同款） */
    task_t *me = cur_task;
    if (!me || !tasks_on) { ser_write("VKPROBE FAIL no-cur\n"); return 1; }
    int fail = 0;
    uint32_t save_ksp = me->ksp, save_rf = me->resume_frame;
    uint8_t save_st = me->state;

    ser_write("VKPROBE self-begin ksp="); ser_hex("", save_ksp); ser_write("\n");
    me->ksp = (uint32_t)&badframe[0];
    me->resume_frame = 0;
    schedule_to(me);                 /* 应直接返回 */
    if (me->ksp != (uint32_t)&badframe[0]) { fail |= 1; ser_write("VKPROBE self-ksp-changed\n"); }
    me->ksp = save_ksp; me->resume_frame = save_rf; me->state = save_st;
    if (!fail) ser_write("VKPROBE self-ok\n");

    uint32_t save_ik = idle_task_v.ksp;
    uint8_t save_is = idle_task_v.state;
    idle_task_v.ksp = (uint32_t)&badframe[0];
    idle_task_v.state = T_READY;
    ser_write("VKPROBE bad-begin\n");
    schedule_to(&idle_task_v);       /* 守卫应打印 VK:BAD 并拒绝 */
    int refused = (cur_task == me && idle_task_v.state == T_READY);
    idle_task_v.ksp = save_ik; idle_task_v.state = save_is;
    if (!refused) { fail |= 2; ser_write("VKPROBE bad-not-refused\n"); }
    else ser_write("VKPROBE bad-refused\n");
    ser_write(fail ? "VKPROBE RESULT=FAIL\n" : "VKPROBE RESULT=PASS\n");
    return fail;
}

void task_yield(void) {
    if (!tasks_on) return;
    if (!pick_ready()) return;
    cur_task->state = T_READY;
    reschedule();
}

void task_block(int state) {
    cur_task->state = state;
    reschedule();
}

void task_sleep_ticks(uint32_t ticks) {
    if (!tasks_on) { volatile uint32_t n = ticks * 20000u; while (n--) {} return; }
    cur_task->wake_tick = timer_ticks + ticks;
    task_block(T_SLEEPING);
}


static uint32_t maybe_ctr;
volatile uint32_t g_in_syscall = 0;   /* v2.5.1: no yield from ISR context */
void task_maybe_yield(void) {
    if (!tasks_on) return;
    if (g_in_syscall) return;                 /* ISR: pure busy-wait, do not reschedule */
    if (++maybe_ctr < 60000u) return;
    maybe_ctr = 0;
    task_yield();
}

/* timer IRQ hook (IF off): wake sleepers */
void task_tick_wake(void) {
    if (!tasks_on) return;
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == T_SLEEPING &&
            (int32_t)(timer_ticks - tasks[i].wake_tick) >= 0)
            { tasks[i].state = T_READY; need_resched = 1; }
    }
}

/* timer stub hook: returns the esp of the frame to return into */
uint32_t sched_timer_tick(int_frame_t *f) {
    /* this ISR owns the EOI - it must go out BEFORE any iret path (a
     * missing EOI leaves IRQ0 in service -> immediate re-entry on iret
     * -> stack death spiral) */
    outb(0x20, 0x20);                    /* master EOI for IRQ0 */
    timer_ticks++;
    /* IRQ0 is routed here (cpu.s _irq_0), NOT through isr_irq, so the
     * per-tick hooks that live in isr_irq's case 0 must be driven from
     * here instead -- otherwise they are silently dead code:
     *   svga_tick():  VMware SVGA II FIFO UPDATE (25 Hz, self-throttled);
     *                 without it the SVGA framebuffer never refreshes.
     *   con_tick():   BLINK phase toggle + software-cursor repaint; without
     *                 it the cursor never blinks and blink-attr text is
     *                 frozen.  (#108 v2.21) */
    svga_tick();
    con_tick();
    usb_poll();                  /* v2.26 UHCI/HID keyboard polling (10ms gate) */
    locktest_tick_hook();        /* J7: ISR-context wq wake hook (probe only) */
    /* CPU accounting for `top`: every tick is charged to whoever is on
     * the CPU when it fires (the idle pseudo-task absorbs idle time) */
    if (cur_task && cur_task != &idle_task_v) cur_task->cpu_ticks++;
    else idle_ticks_v++;
    task_tick_wake();
    if (!tasks_on) return (uint32_t)f;
    task_t *c = cur_task;
    /* preempt only when the timer interrupted ring3 user code directly and no
     * kernel critical section is holding off preemption. */
    if (!c || c->ring0 || c == &idle_task_v || (f->cs & 3) != 3 ||
        preempt_depth_v > 0) {
        need_resched = 1;
        return (uint32_t)f;
    }
    task_t *pick = 0;
    for (int k = 1; k <= MAX_TASKS && !pick; k++) {
        task_t *t = &tasks[(c->tid + k) % MAX_TASKS];
        if (t != c && t->state == T_READY && !t->ring0 && t->resume_frame)
            pick = t;
    }
    if (!pick) return (uint32_t)f;
    /* park the interrupted task: its frame is on its own kernel stack */
    c->ksp = (uint32_t)f;
    c->resume_frame = 1;
    c->state = T_READY;
    cur_task = pick;
    pick->state = T_RUNNING;
    pick->switches++;
    tls_apply(pick);
    cpu_cr3_write(pick->space.dir);
    tss_set_kstack(pick->kstack_top);
    return pick->ksp;                     /* stub swaps esp -> resumes pick */
}

/* ---- fault / exit ------------------------------------------------------- */

static void pipe_task_cleanup(task_t *t);   /* v2.5 (defined later) */

/* ---- vma helpers (declared in vma.c) ---------------------------------- */
extern vma_t *vma_new(uint32_t start, uint32_t end, uint8_t kind, uint8_t writable);
extern void   vma_free(vma_t *v);
extern int    uaddr_in_vma(task_t *t, uint32_t addr);
extern int    validate_uaddr(task_t *t, uint32_t addr, uint32_t len);
extern int    copy_to_user(task_t *t, void *dst, const void *src, uint32_t len);
extern int    copy_from_user(task_t *t, void *dst, const void *src, uint32_t len);
static void task_cleanup(task_t *t) {
    /* free the user address space (safe: t never runs again).  We may be
     * running on the dying task's kernel stack - only its USER frames are
     * freed here; the kernel stack is reused when the slot respawns. */
#ifdef CATOS_BENCH
    uint64_t _ca = perf_now();
#endif
    cpu_cr3_write(paging_kdir());         /* never walk a dying directory */
#ifdef CATOS_BENCH
    uint64_t _cb = perf_now(); g_sp.cr3 += _cb - _ca;
#endif
    /* Stage 2B: drop this task's file-cache refs and scrub its shared file
     * PTEs BEFORE task_space_destroy walks the PT, so a cached shared frame
     * is not freed out from under the cache. */
    fcache_cleanup_task(t);
    /* Stage 2C-3: detach shared-library mappings BEFORE task_space_destroy
     * walks the PT, so a pooled read-only RO frame is scrubbed (PTE dropped)
     * rather than freed out from under the shared pool. */
    dl_close_all(t);
    if (t->space.pt) task_space_destroy(&t->space);
    t->space.pt = 0;
    t->space.dir = 0;
#ifdef CATOS_BENCH
    uint64_t _cc = perf_now(); g_sp.destroy += _cc - _cb;
#endif
    /* Free the VMA list nodes (each node is a kzalloc_frame'd block;
     * the actual pages mapped inside them are freed via task_space_destroy). */
    while (t->vm) { vma_t *v = t->vm; t->vm = v->next; vma_free(v); }
#ifdef CATOS_BENCH
    uint64_t _cd = perf_now(); g_sp.vma += _cd - _cc;
#endif
    pipe_task_cleanup(t);                 /* v2.5: release pipe ends */
    fpu_task_cleanup(t);                  /* Stage 1: drop FPU ownership */
    cvchan_task_cleanup(t);               /* v2.81: force-reclaim canvas channel */
    decl_task_cleanup(t);                 /* P3: reclaim declarative subtree */
#ifdef CATOS_BENCH
    uint64_t _ce = perf_now(); g_sp.pipe += _ce - _cd;
#endif
    if (console_owner_tid() == t->tid) console_wake_release(t->tid);
#ifdef CATOS_BENCH
    uint64_t _cf = perf_now(); g_sp.console += _cf - _ce;
    g_sp.cleanup += _cf - _ca;
#endif
}

/* #180: release the VMA node list.  task_space_destroy frees the mapped
 * frames but NOT the kzalloc_frame'd VMA nodes; a failed spawn that
 * skipped this leaked nodes onto the slot, and the next reuse either
 * orphaned the old chain or walked stale frames on it. */
static void task_free_vma_list(task_t *t) {
    while (t->vm) { vma_t *v = t->vm; t->vm = v->next; vma_free(v); }
}

/* nobody is waiting for this task (background job): reclaim its slot
 * right away instead of leaking a zombie until the table fills up */
static void maybe_autoreap(task_t *t) {
    if (!t->parent || t->parent->state != T_WAIT_CHILD)
        t->state = T_UNUSED;
}

void task_die_fault(int_frame_t *f) {
    task_t *t = cur_task;
#if CATOS_SPAWN_TRACE
    ser_write("\n[FAULT]"); ser_hex(" intno=", f->intno);
    ser_hex(" eip=", f->eip); ser_hex(" cr2=", cpu_cr2_read());
    ser_hex(" cs=", f->cs); ser_hex(" ss=", f->ss); ser_write("\n");
#endif
    w("\n[task "); wdec(t->tid); w(" '"); w(t->name);
    uint32_t cr2 = cpu_cr2_read();
    const char *why = (f->intno == 14) ? "page fault" : "fault";
    if (f->intno == 14 && cr2 >= USER_STACK_GUARD &&
        cr2 < USER_STACK_GUARD + 0x1000u)
        why = "STACK OVERFLOW";
    w("' killed: "); w(why); w(" at eip=");
    whex(f->eip); w(" cr2="); whex(cr2); w("]\n");
    task_cleanup(t);
    t->exit_code = -1;
    t->exit_sig = POSIX_SIGKILL;          /* fault-terminated: signaled */
    t->state = T_ZOMBIE;
    maybe_autoreap(t);                    /* v2.52: reap before waking parent */
    if (t->parent && t->parent->state == T_WAIT_CHILD) t->parent->state = T_READY;
    reschedule();
    __builtin_unreachable();
}

void task_exit_current(int code) {
    task_t *t = cur_task;
#ifdef CATOS_BENCH
    uint64_t _e0 = perf_now();
    if (t->tid >= 0 && t->tid < MAX_TASKS)
        g_sp.user += _e0 - g_sp_resume_tsc[t->tid];
#endif
    task_cleanup(t);
    t->exit_code = code;
    t->exit_sig = 0;                 /* normal exit, not signal-terminated */
    t->state = T_ZOMBIE;
    if (t->parent && !t->parent->pending_sig) t->parent->pending_sig = SIGCHLD;  /* posix-1206: child exit notice */
    /* 正式串口留证：ring3 CE 进程正常退出回打一行 `[CE] exited pid=.. code=.. name=..`，
     * 与 task_spawn_ce() 的 `[CE] spawn pid=..` 按 pid 配对；ring0 内核任务不打，避免刷屏。 */
    if (!t->ring0) {
        ser_write("[CE] exited pid="); sd_dec(t->tid);
        ser_write(" code="); sd_dec(code);
        ser_write(" name="); ser_write(t->name); ser_write("\n");
    }
#ifdef CATOS_BENCH
    uint64_t _e1 = perf_now();
#endif
    w("[task "); wdec(t->tid); w(" '"); w(t->name); w("' exit(");
    wdec(code); w(")]\n");
#ifdef CATOS_BENCH
    uint64_t _e2 = perf_now(); g_sp.banner += _e2 - _e1;
#endif
    /* v2.52 fix: reap BEFORE waking the parent.  Waking first flipped the
     * parent to T_READY, so maybe_autoreap() saw "nobody waits" and reaped
     * the zombie out from under a shell blocked in task_wait_child*(),
     * which then waited on a T_UNUSED slot forever. */
    maybe_autoreap(t);
    if (t->parent && t->parent->state == T_WAIT_CHILD) {
        t->parent->state = T_READY;
    }
#ifdef CATOS_BENCH
    uint64_t _e3 = perf_now(); g_sp.wake += _e3 - _e2;
    g_sp.exits++;
    {
        static uint64_t s_user=0, s_cleanup=0, s_destroy=0, s_wake=0,
            s_wait=0, s_wr=0, s_time=0, s_alloc=0, s_free=0,
            s_copy=0, s_paint=0, s_scy=0;
        static uint32_t s_frames=0, s_scall=0, s_sbytes=0;
        perf_begin("spawn.exit");
        perf_kv("tid", (uint32_t)t->tid);
        perf_kv64("user", g_sp.user - s_user);
        perf_kv64("cleanup", g_sp.cleanup - s_cleanup);
        perf_kv64("destroy", g_sp.destroy - s_destroy);
        perf_kv64("wake", g_sp.wake - s_wake);
        perf_kv64("wait", g_sp.wait_parent - s_wait);
        perf_kv("frames", g_sp_frames - s_frames);
        perf_end();
        perf_begin("spawn.sys");
        /* enum order (defined below): WRITE=0 TIME_STR=4 ALLOC=11 FREE=12 */
        perf_kv64("wr", g_sp.sys[0] - s_wr);
        perf_kv64("copy", g_sp.wr_copy - s_copy);
        perf_kv64("paint", g_sp.wr_paint - s_paint);
        perf_kv64("time", g_sp.sys[4] - s_time);
        perf_kv64("alloc", g_sp.sys[11] - s_alloc);
        perf_kv64("free", g_sp.sys[12] - s_free);
        perf_end();
        s_user=g_sp.user; s_cleanup=g_sp.cleanup; s_destroy=g_sp.destroy;
        s_wake=g_sp.wake; s_wait=g_sp.wait_parent;
        s_wr=g_sp.sys[0]; s_time=g_sp.sys[4];
        s_alloc=g_sp.sys[11]; s_free=g_sp.sys[12];
        s_copy=g_sp.wr_copy; s_paint=g_sp.wr_paint;
        perf_begin("spawn.scroll");
        perf_kv64("cyc", g_sp_scroll_cycles - s_scy);
        perf_kv("calls", g_sp_scroll_calls - s_scall);
        perf_kv("bytes", g_sp_scroll_bytes - s_sbytes);
        perf_end();
        s_scy=g_sp_scroll_cycles; s_scall=g_sp_scroll_calls;
        s_sbytes=g_sp_scroll_bytes;
        s_frames=g_sp_frames;
    }
#endif
    reschedule();
    __builtin_unreachable();
}

int task_kill(int tid, int by_uid) {
    task_t *t = task_by_tid(tid);
    if (!t || t == cur_task) return -1;
    /* v2.13: root, the owner, or a caller with CAP_KILL */
    if (by_uid != UID_ROOT && t->uid != by_uid &&
        !(user_caps_of(by_uid) & CAP_KILL)) return -2;  /* not yours */
    if (t->state == T_ZOMBIE) return 0;
    task_cleanup(t);                      /* switches cr3 to the kernel dir */
    t->exit_code = -9;
    t->exit_sig = POSIX_SIGKILL;          /* killed: report signaled, not exit */
    t->state = T_ZOMBIE;
    if (t->parent && !t->parent->pending_sig) t->parent->pending_sig = SIGCHLD;  /* posix-1206: child death notice */
    maybe_autoreap(t);                    /* v2.52: reap before waking parent */
    if (t->parent && t->parent->state == T_WAIT_CHILD) t->parent->state = T_READY;
    /* the killer keeps the CPU: switch cr3 back to our own space */
    if (cur_task->space.dir)
        cpu_cr3_write(cur_task->space.dir);
    w("[kill: tid "); wdec(tid); w(" ("); w(t->name); w(")]\n");
    return 0;
}

/* J7: ISR-safe wakeup from a waitqueue / keyboard wait.  Only flips the
 * state to READY and marks a pending reschedule; never sleeps/schedules/allocs. */
void task_wakeup(int tid) {
    task_t *t = task_by_tid(tid);
    if (!t) return;
    if (t->state == T_WAIT_WQ || t->state == T_WAIT_KB) {
        t->state = T_READY;
        need_resched = 1;
    }
}

/* J7: reap a zombie r0 task whose stack is the static per-slot kstack. */
int task_reap_zombie(int tid) {
    task_t *t = task_by_tid(tid);
    if (!t || t->state != T_ZOMBIE) return -1;
    t->kstack_top = 0;
    t->ksp = 0;
    t->resume_frame = 0;
    t->waiter = 0;
    t->state = T_UNUSED;
    return 0;
}

void task_wait_child(task_t *child) {
#ifdef CATOS_BENCH
    uint64_t _w0 = perf_now();
#endif
    while (child->state == T_ZOMBIE || child->state == T_UNUSED ? 0 : 1)
        task_block(T_WAIT_CHILD);
    child->state = T_UNUSED;              /* reaped */
#ifdef CATOS_BENCH
    g_sp.wait_parent += perf_now() - _w0;
#endif
}

/* v2.52: wait until the child exits (reaped, 0) or stops (1).  A stopped
 * child is left in T_STOPPED so `fg`/`bg` can resume it later. */
int task_wait_child_or_stop(task_t *child) {
    while (child->state != T_ZOMBIE && child->state != T_STOPPED &&
           child->state != T_UNUSED)
        task_block(T_WAIT_CHILD);
    if (child->state == T_ZOMBIE) {
        child->state = T_UNUSED;          /* reaped */
        return 0;
    }
    return 1;
}

/* v2.52 minimal signal delivery for job control.
 *   SIGCONT  : wake a stopped job back to READY
 *   SIGTSTP  : suspend a running/runnable job (release the console)
 *   SIGINT/TERM: terminate (minimal mapping onto the existing kill path)
 *   SIGCHLD  : informational; parent re-checks its children on wake
 */
int task_signal(int tid, int sig) {
    task_t *t = task_by_tid(tid);
    if (!t || t->state == T_UNUSED) return -1;
    if (t->state == T_ZOMBIE) return 0;
    switch (sig) {
    case SIGCONT:
        if (t->state == T_STOPPED) {
            t->state = T_READY;
            t->pending_sig = 0;
            need_resched = 1;
        }
        return 0;
    case SIGTSTP:
        if (t->state == T_STOPPED) return 0;
        /* v2.52: only a runnable/sleeping job can be suspended cleanly.
         * A job blocked in T_WAIT_KB / T_WAIT_CHILD resumed via SIGCONT
         * would return from task_block() into "a key/child arrived" code
         * paths that no longer hold, feeding the app a bogus key. */
        if (t->state != T_READY && t->state != T_RUNNING &&
            t->state != T_SLEEPING) return -3;
        t->pending_sig = sig;
        t->state = T_STOPPED;
        if (console_owner_tid() == t->tid) console_wake_release(t->tid);
        /* wake a waiting parent so the shell can observe the stopped job */
        if (t->parent && t->parent->state == T_WAIT_CHILD)
            t->parent->state = T_READY;
        return 0;
    case SIGINT:
    case SIGTERM:
        task_kill(tid, UID_ROOT);
        return 0;
    case SIGCHLD:
        return 0;
    default:
        return -2;
    }
}

int task_count(void) {
    int n = 0;
    for (int i = 0; i < MAX_TASKS; i++)
        if (tasks[i].state != T_UNUSED) n++;
    return n;
}

void task_ps_print(void) {
    static const char *names[] = {
        "UNUSED", "READY ", "RUN   ", "SLEEP ", "KB    ", "CHILD ", "ZOMBIE",
        "STOP  ", "WQ    ",
    };
    w("TID  UID   RING  STATE   NAME\n");
    for (int i = 0; i < MAX_TASKS; i++) {
        if (tasks[i].state == T_UNUSED) continue;
        wdec(i); w(i < 10 ? "    " : "   ");
        wdec(tasks[i].uid); w(tasks[i].uid < 10 ? "    " : "   ");
        w(tasks[i].ring0 ? "0    " : "3    ");
        w(names[tasks[i].state <= T_STOPPED ? tasks[i].state : 0]); w("  ");
        w(tasks[i].name); w("\n");
    }
    w("--- "); wdec(task_count()); w(" task(s), uptime ");
    wdec((int)(task_uptime_ms() / 1000)); w("s ---\n");
}

/* ---- console input ownership ------------------------------------------- */

static volatile int console_owner = TID_SHELL;

/* J7: keyboard waitqueue.  Enqueue + mark T_WAIT_KB happen under the same
 * cli segment, so a key ISR firing between the two cannot lose the wakeup. */
static wq_t kb_wait_wq;
static int  kb_wait_wq_ready;

static void kb_block(void) {
    uint32_t irq = lock_irq_save();
    wq_add(&kb_wait_wq, cur_task->tid);
    cur_task->state = T_WAIT_KB;
    lock_irq_restore(irq);
    task_block(T_WAIT_KB);
}

void kb_wait_block(void) { kb_block(); }

int console_try_own(void) {
    if (console_owner == cur_task->tid) return 1;
    if (console_owner < 0) { console_owner = cur_task->tid; return 1; }
    return 0;
}

int console_owned_by_current(void) { return console_owner == cur_task->tid; }

void console_release(void) {
    if (console_owner == cur_task->tid) console_owner = -1;
}

int console_owner_tid(void) { return console_owner; }

void console_wake_all(void) {
    if (!kb_wait_wq_ready) { wq_init(&kb_wait_wq); kb_wait_wq_ready = 1; }
    /* ISR-safe: wq_wake_all only unlinks + marks READY; no sleep/schedule/alloc. */
    wq_wake_all(&kb_wait_wq);
}

void console_wake_release(int tid) {
    if (console_owner == tid) console_owner = -1;
}

/* ---- vsyscall page ------------------------------------------------------
 * Hand-assembled ring3 thunks: load cdecl args into ebx/ecx/edx/esi,
 * syscall number into eax, int 0x80, ret.  The table at VS_TABLE has the
 * exact member order of catos_api_t, so UNMODIFIED .ce binaries work:
 * their api->fn(...) call lands in a thunk -> int 0x80 -> the kernel.
 */

/* page layout (4096 bytes): generic thunks first (37 x <=32 B = 1184 B,
 * so the exit stub must NOT sit at 0x300 - the first build overflowed the
 * thunk emission into it and a `return 0` from ce_main jumped into
 * thunk code that never exits). */
#define VSYSCALL_BASE   USER_VSYSCALL      /* 0x2080000 */
/* v2.9 layout: thunks 0x000..0x7FF (2 KiB, ~85 syscalls), API pointer
 * table 0x800..0xBFF (256 slots), ls thunk 0xC00, ls scratch 0xD00+,
 * and the ce_main return trampoline at the very END of the page 0xF00.
 * Old .ce binaries reference NONE of these addresses directly: the
 * kernel pushes VS_EXIT_STUB and writes VS_TABLE into the image's api
 * slot at spawn time.  So moving them is binary-compatible. */
#define VS_EXIT_STUB    (VSYSCALL_BASE + 0xF00)
#define VS_LS_THUNK     (VSYSCALL_BASE + 0xC00)
#define VS_TABLE        (VSYSCALL_BASE + 0x800)
/* Segment A generic thunks occupy 0x000..0x7FF.  Once that fills, the
 * remaining thunks are laid in the gap right after the API table, before the
 * ls thunk at 0xC00.  VS_TABLE offset 0x800 is a fixed ABI constant
 * (CATOS_VS_TABLE) and must NOT move; only the trailing thunks relocate. */
#define VS_THUNK_A_END  0x800u
#define VS_LS_H         (VSYSCALL_BASE + 0xD00)
#define VS_LS_NAME      (VSYSCALL_BASE + 0xD20)
#define VS_LS_SIZE      (VSYSCALL_BASE + 0xD40)

/* SYS_WRITE streaming limits (v2.9): 256-byte stack chunk, 64 KiB cap. */
#define SYS_WRITE_CHUNK 256
#define SYS_WRITE_MAX   65536u

enum {
    SYS_WRITE = 0, SYS_PUTC, SYS_CLS, SYS_READLINE, SYS_TIME_STR,
    SYS_FS_READY, SYS_LS, SYS_TOUCH, SYS_MKDIR, SYS_CAT, SYS_SAVE,
    SYS_ALLOC, SYS_FREE, SYS_EXIT,
    SYS_PRINT_INT, SYS_PRINT_HEX, SYS_SET_FG, SYS_DELAY,
    SYS_ATOI, SYS_STRLEN, SYS_STRCMP, SYS_STRCPY, SYS_GETCH,
    SYS_FILE_EXISTS, SYS_FSIZE,
    SYS_NET_INIT, SYS_NET_UP, SYS_HTTP_GET,
    SYS_NET_DNS, SYS_NET_UDP_SEND, SYS_NET_UDP_RECV, SYS_NET_PING,
    SYS_NET_IP,
    SYS_GETUID, SYS_GETTID, SYS_KILL, SYS_YIELD,
    SYS_HW_NUM, SYS_HW_STR,                  /* v2.4 hardware properties */
    /* v2.5: big files / pipes / processes (appended at the END so old
     * binaries indexing only the first 33 api slots keep working) */
    SYS_FILE_READ, SYS_FILE_WRITE, SYS_FILE_DELETE,
    SYS_PIPE_CREATE, SYS_PIPE_WRITE, SYS_PIPE_READ, SYS_PIPE_CLOSE,
    SYS_SPAWN, SYS_WAIT,
    SYS_BRK,
    /* v2.7: display front-end.  Append-only: old binaries keep their
     * slot indices.  NOTE: there is intentionally NO drawing syscall. */
    SYS_DISPLAY_MODE, SYS_DISPLAY_INFO, SYS_SET_STYLE,
    /* v2.8: truecolour text + user-definable palette.  Append-only.
     * NOTE: 55 thunks occupy ~1216 bytes.  v2.9 gave the thunk area the
     * whole first 2 KiB (up to VS_TABLE at 0x800), i.e. room for ~85
     * syscalls, by moving the exit trampoline to the page tail. */
    SYS_SET_STYLE_RGB, SYS_SET_PALETTE, SYS_PALETTE,
    /* v2.10: anonymous mmap in the extension arena (PDE 9).  Append-only. */
    SYS_MMAP, SYS_MUNMAP,
    /* v2.11: SB16 PCM audio.  Append-only; 61 thunks still fit in the
     * 2 KiB thunk area (the guard in build_vsyscall_page() enforces it). */
    SYS_SND_INFO, SYS_SND_PLAY, SYS_SND_STOP, SYS_SND_TONE,
    /* v2.12: 24bpp truecolour drawing.  Append-only; 64 thunks still fit
     * in the 2 KiB area.  The three calls take 1/1/1 arguments: the
     * multi-field descriptors are copied from user space by the kernel
     * (the generic thunk only forwards ebx/ecx/edx/esi, not edi). */
    SYS_GFX_INFO, SYS_GFX_RECT, SYS_GFX_BLIT,
    /* v2.14: non-blocking keyboard poll.  Append-only; 65 thunks still
     * fit in the 2 KiB thunk area.  Takes 0 arguments; never blocks. */
    SYS_POLLKEY,
    /* #60 (v2.21): line addressing for TUI programs.  Append-only; a full
     * screen repaint after cls() flickers because the blank frame is
     * visible.  With gotoxy a program rewrites only the lines that changed
     * (dirty-region redraw).  66 thunks still fit in the 2 KiB area. */
    SYS_GOTOXY,
    /* P1 (v2.69): generic mouse state for user-mode desktop event loops.
     * The reference CDE needed mouse_x/y/buttons; CatOS CE ABI had none.
     * These are pure snapshots of the existing PS/2 driver state. */
    SYS_MOUSE_X, SYS_MOUSE_Y, SYS_MOUSE_BUTTONS,
    /* v2.81: isolated canvas channel.  Append-only: old binaries keep their
     * slot indices.  The ONLY legal pixel exit for a CE desktop app. */
    SYS_CV_CREATE, SYS_CV_PRESENT, SYS_CV_DESTROY,
    /* P3 CE 声明式 ABI（append-only，槽 72..76） */
    SYS_DECL_COMMIT, SYS_DECL_EVENT_POLL,
    SYS_DECL_IMAGE_LOAD, SYS_DECL_IMAGE_FREE, SYS_DECL_TEXT_WIDTH,
    /* cap2: decl channel v2（append-only，槽 77..79；旧号不动） */
    SYS_DECL_CAPS, SYS_DECL_COMMIT2, SYS_DECL_EVENT_POLL2,
    /* Stage 2B: file-backed mapping (append-only, slots 80..82).
     * Reserved; dispatch returns -8 ENOSYS pending the fd handle table. */
    SYS_FILE_MMAP, SYS_MPROTECT, SYS_MUNMAP_SHARED,
    /* Stage 2A: CSO1 fixed-base shared object (append-only, slots 83..85). */
    SYS_DLOPEN, SYS_DLSYM, SYS_DLCLOSE,
    /* Stage 3A: user threads (append-only, slots 86..89).  The ABI surface
     * is reserved this stage; the shared-address-space thread path still
     * needs the process/thread ownership split (see docs/developer/93-设计规格/kernel/threading.md), so
     * the dispatch returns -8 ENOSYS for now. */
    SYS_THREAD_CREATE, SYS_THREAD_EXIT, SYS_THREAD_JOIN, SYS_THREAD_DETACH,
    /* Stage 2B: CE fd handle table (append-only, slots 90..94). */
    SYS_FD_OPEN, SYS_FD_CLOSE, SYS_FD_READ, SYS_FD_WRITE, SYS_FD_LSEEK,
    SYS_FCACHE_STAT,
    /* Stage 3 block 3: per-task scheduler switch counter (slot 96, no args). */
    SYS_THREAD_SWITCHES,
    /* Stage 3 block 4: minimal locale (slots 97..98). */
    SYS_SETLOCALE, SYS_LOCALE_QUERY,
    /* Stage 3 block 4b: LC_CTYPE classification (slot 99). */
    SYS_LOCALE_CTYPE,
    /* posix-1206: minimal process-compat layer (append-only; slots 100..102).
     * Old binaries index only the prefix above and keep working unchanged. */
    SYS_POSIX_FORK,
    SYS_POSIX_EXEC,
    SYS_POSIX_WAITPID,
    /* v2.84 audio-v3: unified PCM playback (append-only; slots 103..105). */
    SYS_SND_PLAY_EX, SYS_SND_CAPS, SYS_SND_VOLUME,
    SYS_CLOCK_MS,   /* v2.96 G3: monotonic uptime-ms, slot 106 (append-only) */
    SYS_COUNT
};
#define SYS_LS_NEXT 1000

typedef struct { uint8_t *p; } emit_t;

static void e8(emit_t *e, uint8_t b) { *e->p++ = b; }
static void e32(emit_t *e, uint32_t v) {
    *e->p++ = (uint8_t)v; *e->p++ = (uint8_t)(v >> 8);
    *e->p++ = (uint8_t)(v >> 16); *e->p++ = (uint8_t)(v >> 24);
}

static void generic_thunk(emit_t *e, uint32_t idx, int nargs) {
    /* The old ring0 ABI was a plain cdecl call: programs keep EBX/ESI/EDI
     * (callee-saved) live ACROSS api calls - e.g. the api table pointer
     * itself usually sits in EBX for the whole ce_main.  The thunk must
     * therefore save/restore every register it uses for argument passing
     * (only EAX, the cdecl return register, may be clobbered). */
    e8(e,0x53);                          /* push ebx         */
    e8(e,0x51);                          /* push ecx         */
    e8(e,0x52);                          /* push edx         */
    e8(e,0x56);                          /* push esi         */
    /* cap2: a 5-argument call (blk_commit2) also forwards EDI as arg5; the
     * extra push only exists on that thunk, so the 1..4-arg thunk byte
     * layout stays unchanged. */
    int npush = 4;
    if (nargs >= 5) { e8(e,0x57); npush = 5; }   /* push edi */
    uint32_t base = 4u * (uint32_t)(npush + 1); /* ret slot + pushes */
    if (nargs >= 1) { e8(e,0x8B); e8(e,0x5C); e8(e,0x24); e8(e,base + 0); } /* mov ebx,[esp+..] */
    if (nargs >= 2) { e8(e,0x8B); e8(e,0x4C); e8(e,0x24); e8(e,base + 4); } /* mov ecx,[esp+..] */
    if (nargs >= 3) { e8(e,0x8B); e8(e,0x54); e8(e,0x24); e8(e,base + 8); } /* mov edx,[esp+..] */
    if (nargs >= 4) { e8(e,0x8B); e8(e,0x74); e8(e,0x24); e8(e,base + 12); } /* mov esi,[esp+..] */
    if (nargs >= 5) { e8(e,0x8B); e8(e,0x7C); e8(e,0x24); e8(e,base + 16); } /* mov edi,[esp+..] */
    e8(e,0xB8); e32(e, idx);             /* mov eax, idx     */
    e8(e,0xCD); e8(e,0x80);              /* int 0x80         */
    if (nargs >= 5) e8(e,0x5F);          /* pop edi          */
    e8(e,0x5E);                          /* pop esi          */
    e8(e,0x5A);                          /* pop edx          */
    e8(e,0x59);                          /* pop ecx          */
    e8(e,0x5B);                          /* pop ebx          */
    e8(e,0xC3);                          /* ret              */
}

static void build_vsyscall_page(uint8_t *page) {
    emit_t e; e.p = page;

    /* exit trampoline at +0xF00: a ce_main() that plain `return`s lands
     * here (the dummy return address pushed at spawn).  Moving it to the
     * tail frees 0x500..0x7FF for future generic thunks. */
    e.p = page + 0xF00;
    e8(&e,0x89); e8(&e,0xC3);            /* mov ebx,eax: ce_main() return -> SYS_EXIT code */
    e8(&e,0xB8); e32(&e,SYS_EXIT);       /* mov eax,SYS_EXIT */
    e8(&e,0xCD); e8(&e,0x80);

    /* generic thunks 0x000.. : argc per catos_api_t member */
    static const uint8_t nargs[SYS_COUNT] = {
        /*0*/1, /*1*/1, /*2*/0, /*3*/2, /*4*/1,
        /*5*/0, /*6*/3, /*7*/1, /*8*/1, /*9*/3, /*10*/3,
        /*11*/1, /*12*/1, /*13*/1,
        /*14*/1, /*15*/1, /*16*/1, /*17*/1,
        /*18*/1, /*19*/1, /*20*/2, /*21*/2, /*22*/0,
        /*23*/1, /*24*/1,
        /*25*/0, /*26*/0, /*27*/3,
        /*28*/2, /*29*/4, /*30*/4, /*31*/1, /*32*/1,
        /*33*/0, /*34*/0, /*35*/2, /*36*/0,
        /*37*/1, /*38*/3,
        /*39*/4, /*40*/4, /*41*/1,             /* file read/write/delete */
        /*42*/0, /*43*/3, /*44*/3, /*45*/1,     /* pipe create/write/read/close */
        /*46*/3, /*47*/1,                       /* spawn / wait */
        /*48*/1,                               /* brk */
        /*49*/1, /*50*/1, /*51*/3,             /* display mode/info/style */
        /*52*/3, /*53*/2, /*54*/1,             /* rgb style / palette set/get */
        /*55*/4, /*56*/2,                       /* mmap / munmap */
        /*57*/1, /*58*/3, /*59*/0, /*60*/2,     /* snd_info/play/stop/tone */
        /*61*/1, /*62*/1, /*63*/1,               /* gfx_info/rect/blit */
        /*64*/0,                                 /* pollkey */
        /*65*/2,                                 /* gotoxy(x,y) -- was missing,
             * implicitly 0: thunk never forwarded ebx/ecx so gotoxy saw
             * stale args.  Fixed v2.69. */
        /*66*/0, /*67*/0, /*68*/0,               /* mouse_x/y/buttons: no args */
        /*69*/3, /*70*/1, /*71*/1,               /* canvas create/present/destroy */
        /*72*/4, /*73*/2, /*74*/1, /*75*/1, /*76*/1, /* decl commit/poll/load/free/textw */
        /*77*/0, /*78*/5, /*79*/2,                 /* cap2 caps/commit2/poll2 */
        /*80*/4, /*81*/3, /*82*/2,                 /* file_mmap / mprotect / munmap_shared */
        /*83*/1, /*84*/2, /*85*/1,                 /* dlopen / dlsym / dlclose */
        /*86*/2, /*87*/1, /*88*/1, /*89*/1,       /* thread_create/exit/join/detach */
        /*90*/2, /*91*/1, /*92*/3, /*93*/3, /*94*/3, /* open/close/read/write/lseek */
        /*95*/2,                                    /* fcache_stat(what,arg) */
        /*96*/0,                                    /* thread_switches() */
        /*97*/2, /*98*/4, /*99*/1,                /* setlocale / locale_query / locale_ctype */
        /*100*/0, /*101*/3, /*102*/3,            /* posix fork / exec / waitpid */
        /*103*/4, /*104*/0, /*105*/1, /*106*/0,  /* snd_play_ex/caps/volume + clock_ms */    };
    uint32_t taddr[SYS_COUNT];
    /* Overflow segment: thunks that do not fit segment A go into the gap
     * right after the API table (16-byte aligned), before the ls thunk. */
    uint32_t overflow_base = VS_THUNK_A_END +
            (((uint32_t)SYS_COUNT * 4u + 0xFu) & ~0xFu);
    uint32_t segA_end = 0;
    e.p = page;
    for (uint32_t i = 0; i < SYS_COUNT; i++) {
        if (i == (uint32_t)SYS_FD_OPEN) e.p = page + overflow_base;
        taddr[i] = VSYSCALL_BASE + (uint32_t)(e.p - page);
        generic_thunk(&e, i, nargs[i]);
        if (i + 1 == (uint32_t)SYS_FD_OPEN) segA_end = (uint32_t)(e.p - page);
    }
    /* Guard: segment A must stay clear of the fixed table at 0x800; the
     * overflow segment must stay clear of the ls thunk at 0xC00. */
    if (segA_end > VS_THUNK_A_END ||
        (uint32_t)(e.p - page) > 0xC00u) {
        con_write("vsyscall: thunk overflow - system halted\n");
        for (;;) __asm__ volatile("hlt");
    }

    /* ls thunk at +0xC00: ls(path, cb, ud) via LS_OPEN + LS_NEXT loop */
    e.p = page + 0xC00;
    {
        e8(&e,0x53); e8(&e,0x52);                                 /* push ebx; push edx */
        e8(&e,0x8B); e8(&e,0x5C); e8(&e,0x24); e8(&e,0x0C);       /* mov ebx,[esp+0C] */
        e8(&e,0xB8); e32(&e,SYS_LS); e8(&e,0xCD); e8(&e,0x80);    /* LS_OPEN(path)   */
        e8(&e,0x85); e8(&e,0xC0);                                 /* test eax,eax    */
        int js_pos  = (int)(e.p - page); e8(&e,0x7C); e8(&e,0x00);/* js fail (patch) */
        e8(&e,0xA3); e32(&e,VS_LS_H);                             /* mov [h],eax     */
        int loop_pos = (int)(e.p - page);
        e8(&e,0xB8); e32(&e,SYS_LS_NEXT);                         /* mov eax,NEXT    */
        e8(&e,0x8B); e8(&e,0x1D); e32(&e,VS_LS_H);                /* mov ebx,[h]     */
        e8(&e,0xCD); e8(&e,0x80);
        e8(&e,0x85); e8(&e,0xC0);                                 /* test eax,eax    */
        int jle_pos = (int)(e.p - page); e8(&e,0x7E); e8(&e,0x00);/* jle done (patch)*/
        e8(&e,0xFF); e8(&e,0x74); e8(&e,0x24); e8(&e,0x14);       /* push [esp+14] ud*/
        e8(&e,0xFF); e8(&e,0x35); e32(&e,VS_LS_SIZE);             /* push [size]     */
        e8(&e,0x68); e32(&e,VS_LS_NAME);                          /* push name       */
        e8(&e,0x52);                                              /* push edx (dir)  */
        e8(&e,0xFF); e8(&e,0x54); e8(&e,0x24); e8(&e,0x20);       /* call [esp+20] cb*/
        e8(&e,0x83); e8(&e,0xC4); e8(&e,0x10);                    /* add esp,16      */
        e8(&e,0xEB);
        e8(&e,(uint8_t)(loop_pos - ((int)(e.p - page) + 1)));     /* jmp loop        */
        int done_pos = (int)(e.p - page);
        e8(&e,0x5A); e8(&e,0x5B); e8(&e,0xB8); e32(&e,0);         /* pop edx; pop ebx; mov eax,0 */
        e8(&e,0xC3);
        int fail_pos = (int)(e.p - page);
        e8(&e,0x5A); e8(&e,0x5B); e8(&e,0xB8); e32(&e,0xFFFFFFFFu);
        e8(&e,0xC3);
        page[js_pos  + 1] = (uint8_t)(fail_pos - (js_pos  + 2));
        page[jle_pos + 1] = (uint8_t)(done_pos - (jle_pos + 2));
    }
    taddr[SYS_LS] = VS_LS_THUNK;          /* api->ls -> special thunk */

    /* api pointer table at +0x800 (order == catos_api_t members: the
     * first 33 are the classic api, then v2.3 task extensions 33-38
     * (getuid at 33), then 9 v2.5 big-file/pipe/process slots 39-47) */
    e.p = page + 0x800;
    for (int i = 0; i < SYS_COUNT; i++) e32(&e, taddr[i]);
}

/* ---- permissions (security pillar) --------------------------------------
 * Moved to user.c (v2.13): the persistent /etc/passwd user database, the
 * /etc/acl owner/group/other table and the capability bitmask live there.
 * fs_perm_check(path, uid, gid, need) is declared in task.h. */

/* ---- user memory helpers ------------------------------------------------ */

/* Copy a NUL-terminated string out of user space into a kernel buffer.
 *
 * P0-6: the old version validated the WHOLE `max`-byte window up front
 * and then dereferenced the user pointer directly.  Both were wrong:
 *
 *  1) validating `max` bytes (FS_PATH_MAX = 160) rejects strings that
 *     sit near the end of their VMA, even though the string itself is
 *     perfectly valid.  argv strings live exactly there -- task_spawn_ce()
 *     parks them at USER_STACK_TOP - 0x10 - len -- so EVERY syscall that
 *     takes a user string failed for ring3 programs: "run /bin/go.ce
 *     /BIN/TEST.GO" returned "cannot read script" even though the file
 *     was on disk.  The same bug hit file_read/file_write/save, the
 *     network calls (url/host/ip) and SYS_SPAWN's argv copy.
 *
 *  2) dereferencing a user pointer from ring0 reads the KERNEL's address
 *     space at that virtual address, which only works for regions the
 *     kernel happens to have mapped (the CE image is identity-mapped, the
 *     user stack is not).
 *
 * So: validate through the VMA/page tables and copy in chunks instead of
 * touching the user address directly from ring0.
 */
/* Copy a NUL-terminated string out of user space into a kernel buffer.
 *
 * E3: the copy goes through copy_from_user(), which validates the VMA range
 * and walks the task's own page tables; ring0 never dereferences the user
 * pointer directly.  Chunks stay inside one page so a string sitting at the
 * end of its VMA is not forced to demand a page the caller never mapped.
 * Semantics preserved: at most max-1 bytes, NUL-terminated; a validation
 * failure returns -1 and NUL-terminates the partial copy.
 */
static int u2k_str(char *dst, const char *us, int max) {
    task_t *t = cur_task;
    if (!dst || !us || max < 1) return -1;
    uint32_t u = (uint32_t)us;
    int i = 0;
    while (i < max - 1) {
        uint32_t a = u + (uint32_t)i;
        uint32_t page_rem = 4096u - (a & 0xFFFu);
        int want = (max - 1) - i;
        uint32_t n = page_rem > (uint32_t)want ? (uint32_t)want : page_rem;
        char tmp[256];
        if (n > sizeof(tmp)) n = sizeof(tmp);
        if (copy_from_user(t, tmp, (const void *)a, n) != 0) { dst[i] = 0; return -1; }
        uint32_t k = 0;
        while (k < n) {
            dst[i] = tmp[k];
            if (!tmp[k]) return 0;
            i++; k++;
        }
    }
    dst[max - 1] = 0;
    return 0;
}

/* write through the task's page table (page by page, kernel alias) */
static void k2u_copy(task_space_t *s, uint32_t dst, const void *src, uint32_t len) {
    uint8_t *sp = (uint8_t *)src;
    while (len) {
        uint32_t pa = task_virt_to_phys(s, dst & ~0xFFFu);
        if (!pa) {
            pa = (uint32_t)kzalloc_frame();
            task_map_page(s, dst & ~0xFFFu, pa, 1);
        }
        uint32_t off = dst & 0xFFF;
        uint32_t n = 4096 - off; if (n > len) n = len;
        uint8_t *d = (uint8_t *)(pa + off);
        for (uint32_t i = 0; i < n; i++) d[i] = sp[i];
        dst += n; sp += n; len -= n;
    }
}

/* ---- per-task heap (SYS_ALLOC / SYS_FREE) -------------------------------- */
/*
 * v2.6: the heap VMA is created lazily on the first SYS_ALLOC call via
 * heap_vma_init().  Before that, t->heap_end points past the image/bss
 * and must not be used without initialization.  The hard cap
 * USER_HEAP_MAX remains as a safety net; a brk() syscall (P1) will
 * replace it with a quota-based RLIMIT_AS check.
 */
typedef struct heap_hdr { uint32_t size; uint32_t next; } heap_hdr_t;

/* Locate the task's heap VMA, if it has been created yet.  The heap VMA
 * is the anonymous region anchored exactly at USER_HEAP_BASE; matching
 * on `start` (rather than "any anonymous VMA") keeps it distinct from
 * the stack VMA, which lives in the same address space. */
static vma_t *heap_vma_of(task_t *t) {
    for (vma_t *v = t->vm; v; v = v->next)
        if (v->kind == VMA_ANON && v->start == USER_HEAP_BASE) return v;
    return 0;
}

/* True when `a` lies inside the task's heap VMA. */
static int heap_vma_has(task_t *t, uint32_t a) {
    vma_t *h = heap_vma_of(t);
    return h && a >= h->start && a < h->end;
}

/* P0-2: map EVERY page the byte range [start, start+len) touches.
 *
 * The old heap_ensure() mapped only the single page containing the
 * requested address, so a payload that crossed a page boundary faulted
 * on its second page (cr2=0x02101007) and the task was killed.  The
 * original project fixed this with heap_ensure_range(); the v2.6 VMA
 * refactor dropped the function and only kept the single-page version.
 *
 * The range is validated against the heap VMA (not against any VMA):
 * the stack VMA lives in the same address space and a heap range must
 * never be allowed to reach it.
 */
static int heap_ensure_range(task_t *t, uint32_t start, uint32_t len) {
    if (len == 0) return 0;
    uint32_t last = (start + len - 1) & ~0xFFFu;
    for (uint32_t a = start & ~0xFFFu; ; a += 0x1000u) {
        if (!heap_vma_has(t, a)) return -1;
        if (!task_page_is_user(&t->space, a)) {
            uint32_t f = (uint32_t)kzalloc_frame();
            if (!f) return -1;
            if (task_map_page(&t->space, a, f, 1) != 0) {
                frame_free(f);
                return -1;
            }
        }
        if (a >= last) break;
    }
    return 0;
}

/* Map the single page containing `vaddr`.  Thin wrapper over
 * heap_ensure_range() so there is exactly one mapping implementation. */
static int heap_ensure(task_t *t, uint32_t vaddr) {
    if (!heap_vma_has(t, vaddr)) return -1;
    return heap_ensure_range(t, vaddr & ~0xFFFu, 1);
}

/* freelist head kept in the kernel, shared by all threads of one process.
 * Worker threads reference the main thread's slot: the heap arena (space /
 * vm / heap_end) is already shared by pointer in thread_create(), so the
 * free-list head must be process-shared too -- a block freed by one worker
 * has to be reachable from the other worker's allocation scan. */
static uint32_t heap_free_root[MAX_TASKS];

/* Walk the parent chain back to the main thread; its slot is the process
 * root index.  Legacy single-thread tasks are their own owner. */
static task_t *heap_owner(task_t *t) {
    while (t->is_thread && t->parent) t = t->parent;
    return t;
}

/* called once on the first SYS_ALLOC to carve out the heap VMA.
 *
 * P0-1: the old guard was `if (t->vm) return 0;`, which is ALWAYS true
 * for a ring3 task -- task_spawn_ce() already built the image/vsyscall/
 * stack VMAs into t->vm before the task ever ran.  So the heap VMA was
 * never created, heap_ensure()'s vma_contains() test always failed, and
 * api->alloc() returned NULL for every request.  A CE program that
 * relied on alloc() (notably cc.ce, the self-hosted C compiler) silently
 * fell back to a small static buffer and could only handle tiny inputs.
 *
 * The VMA must be INSERTED, never assigned: t->vm already holds the
 * image/vsyscall/stack VMAs and overwriting it would drop all three.
 */
static int heap_vma_init(task_t *t) {
    if (heap_vma_of(t)) return 0;   /* heap VMA already present */
    vma_t *v = vma_new(USER_HEAP_BASE, USER_HEAP_BASE + USER_HEAP_MAX,
                        VMA_ANON, 1);
    if (!v) return -1;
    t->vm = vma_insert(t->vm, v);   /* keeps image/vsyscall/stack */
    return 0;
}

static void *sys_alloc(task_t *t, uint32_t size) {
    if (size == 0) size = 1;
    size = (size + 7u) & ~7u;
    if (heap_vma_init(t) != 0) return 0;
    if (heap_ensure(t, t->heap_end + sizeof(heap_hdr_t) + 8) != 0) return 0;
    heap_hdr_t *base = (heap_hdr_t *)t->heap_end;
    if (base->size == 0) {               /* first alloc: claim whole arena */
        base->size = USER_HEAP_MAX - (t->heap_end - USER_HEAP_BASE)
                     - sizeof(heap_hdr_t);
        base->next = 0;
        heap_free_root[heap_owner(t)->tid] = t->heap_end;
    }
    uint32_t *pp = &heap_free_root[heap_owner(t)->tid];
    while (*pp) {
        heap_hdr_t *h = (heap_hdr_t *)*pp;
        if (h->size >= size) {
            if (h->size >= size + sizeof(heap_hdr_t) + 8) {
                heap_hdr_t *rest = (heap_hdr_t *)((uint8_t *)h + sizeof(heap_hdr_t) + size);
                /* map the remainder's header BEFORE writing it: rest may
                 * land on the next page boundary. */
                if (heap_ensure_range(t, (uint32_t)rest, sizeof(heap_hdr_t)) != 0) return 0;
                rest->size = h->size - size - sizeof(heap_hdr_t);
                rest->next = h->next;
                *pp = (uint32_t)rest;
                h->size = size;
            } else {
                *pp = h->next;
                /* P0-2 sibling fix (#66): the whole block is consumed
                 * here, so `h` must record the size actually handed
                 * out.  The original project has this line
                 * (Catos_Better_better/src/task.c:704); it was lost in
                 * the v2.6 port.  Without it, sys_free() pushes the
                 * block back onto the freelist carrying its OLD (larger)
                 * size, so the next allocation of that block believes
                 * it owns more bytes than the user was given -> out of
                 * bounds write. */
                h->size = size;
            }
            /* P0-2: the payload may span several pages.  Map them all
             * before handing the block to the user -- mapping only the
             * first page made a cross-page allocation fault (cr2=0x02101007)
             * and kill the task. */
            if (heap_ensure_range(t, (uint32_t)((uint8_t *)h + sizeof(heap_hdr_t)),
                                  size) != 0) return 0;
            return (void *)((uint8_t *)h + sizeof(heap_hdr_t));
        }
        pp = &h->next;
    }
    return 0;
}

/* Write a 4-byte heap-header field at user VA `va+off` through the task's
 * own page tables (physical alias); ring0 must not store through the raw
 * user virtual address directly. */
static void heap_hdr_put32(task_t *t, uint32_t va, uint32_t off, uint32_t v) {
    uint32_t pa = task_virt_to_phys(&t->space, va & ~0xFFFu);
    if (!pa) return;
    *(uint32_t *)(pa + (va & 0xFFFu) + off) = v;
}

static void sys_free(task_t *t, void *p) {
    uint32_t a = (uint32_t)p;
    if (!vma_contains(t->vm, a)) return;
    if (a < USER_HEAP_BASE + sizeof(heap_hdr_t)) return;
    uint32_t h = a - sizeof(heap_hdr_t);
    /* E3: validate the header span through the VMA/page tables before any
     * access.  A stale or guessed pointer into an unbacked heap page must
     * not take an unrecoverable ring0 #PF; the freelist link is `next`
     * (offset 4 of heap_hdr_t), written via the physical alias. */
    if (validate_uaddr(t, h, sizeof(heap_hdr_t)) != 0) return;
    heap_hdr_put32(t, h, (uint32_t)offsetof(heap_hdr_t, next),
                   heap_free_root[heap_owner(t)->tid]);
    heap_free_root[heap_owner(t)->tid] = h;
}

/* ---- ls snapshot ---------------------------------------------------------- */

struct ls_fill { ls_ent_t *ents; int n; };
static void ls_fill_cb(int is_dir, const char *name, uint32_t size, void *ud) {
    struct ls_fill *f = (struct ls_fill *)ud;
    if (f->n >= LS_MAX) return;
    int i;
    for (i = 0; name[i] && i < 23; i++) f->ents[f->n].name[i] = name[i];
    f->ents[f->n].name[i] = 0;
    f->ents[f->n].size = size;
    f->ents[f->n].isdir = (uint8_t)is_dir;
    f->n++;
}

/* ---- v2.5 pipes: kernel FIFOs for CE-to-CE communication --------------
 * handle = 0x100 + slot.  Blocking semantics: PIPE_WRITE waits for free
 * space, PIPE_READ waits for data; a closed peer end makes the blocked
 * side return.  Shell redirection uses a task's out_pipe / in_pipe. */
#define PIPE_MAX 8
#define PIPE_BUF 4096
typedef struct {
    uint8_t  buf[PIPE_BUF];
    uint16_t head, tail, len;
    uint8_t  open_w, open_r;
    uint8_t  used;
    task_t  *wait_r;      /* reader blocked waiting for data   */
    task_t  *wait_w;      /* writer blocked waiting for space  */
} pipe_t;
static pipe_t pipes[PIPE_MAX];


static pipe_t *pipe_by_handle(int h) {
    int idx = h - 0x100;
    if (idx < 0 || idx >= PIPE_MAX) return 0;
    return pipes[idx].used ? &pipes[idx] : 0;
}

static void pipe_wake_reader(pipe_t *pp);
static void pipe_wake_writer(pipe_t *pp);

static void pipe_task_cleanup(task_t *t) {
    if (t->out_pipe >= 0) {
        pipe_t *p = pipe_by_handle(t->out_pipe);
        if (p) { p->open_w = 0; pipe_wake_reader(p); }
        t->out_pipe = -1;
    }
    if (t->in_pipe >= 0) {
        pipe_t *p = pipe_by_handle(t->in_pipe);
        if (p) { p->open_r = 0; pipe_wake_writer(p); }
        t->in_pipe = -1;
    }
    for (int i = 0; i < PIPE_MAX; i++)
        if (pipes[i].used && !pipes[i].open_w && !pipes[i].open_r) {
            pipes[i].used = 0; pipes[i].len = 0;
            pipes[i].wait_r = 0; pipes[i].wait_w = 0;
        }
}

/* ring0 helpers for the shell: create a pipe and wire a task's ends */
int kpipe_create(void) {
    int idx = -1;
    for (int i = 0; i < PIPE_MAX; i++) if (!pipes[i].used) { idx = i; break; }
    if (idx < 0) return -1;
    for (int k = 0; k < (int)sizeof(pipe_t); k++) ((uint8_t *)&pipes[idx])[k] = 0;
    pipes[idx].used = 1;
    pipes[idx].open_w = 1;
    pipes[idx].open_r = 1;
    return 0x100 + idx;
}

void kpipe_assign_out(int tid, int h) {
    task_t *t = task_by_tid(tid);
    if (t) t->out_pipe = h;
}

void kpipe_assign_in(int tid, int h) {
    task_t *t = task_by_tid(tid);
    if (t) t->in_pipe = h;
}

/* Ring0 pipe block counters: every blocking wait inside the FIFO helpers
 * increments g_pipe_sleeps so the bench can report the sleep/wake share.
 * g_pipe_wait_cycles accumulates TSC cycles spent blocked (wakeup latency
 * included); g_pipe_copy_cycles accumulates cycles spent in the FIFO byte
 * copy loops.  Both are zeroed nowhere; the bench snapshots deltas. */
static uint32_t g_pipe_sleeps;
static uint64_t g_pipe_wait_cycles;
static uint64_t g_pipe_copy_cycles;
uint32_t kpipe_sleeps(void) { return g_pipe_sleeps; }
uint64_t kpipe_wait_cycles(void) { return g_pipe_wait_cycles; }
uint64_t kpipe_copy_cycles(void) { return g_pipe_copy_cycles; }

/* perf(pipe) block/wake primitives.  A blocked side parks on the peer's
 * condition: the writer waits for free space, the reader waits for data.
 * The peer signals after it appends bytes / drains bytes / closes its end.
 *
 * Scheduling: task_block() puts the caller in T_WAIT_PIPE and runs the
 * normal round-robin pick_ready() -- other READY tasks keep being
 * scheduled, the blocked task is not holding any lock and does not spin.
 * Wakeup only flips the waiter back to T_READY; the peer keeps its own
 * run until it blocks/yields/exits, so there is no direct handoff and no
 * deadlock (a writer blocks only when full, a reader only when empty, so
 * the two can never wait on each other simultaneously). */
static void pipe_wake_reader(pipe_t *pp) {
    task_t *w = pp->wait_r;
    if (!w) return;
    pp->wait_r = 0;
    if (w->state == T_WAIT_PIPE) w->state = T_READY;
}

static void pipe_wake_writer(pipe_t *pp) {
    task_t *w = pp->wait_w;
    if (!w) return;
    pp->wait_w = 0;
    if (w->state == T_WAIT_PIPE) w->state = T_READY;
}

static void pipe_wait_writer(pipe_t *pp) {
    g_pipe_sleeps++;
    uint64_t t0 = perf_now();
    pp->wait_w = cur_task;
    task_block(T_WAIT_PIPE);
    g_pipe_wait_cycles += perf_now() - t0;
    pp->wait_w = 0;
}

static void pipe_wait_reader(pipe_t *pp) {
    g_pipe_sleeps++;
    uint64_t t0 = perf_now();
    pp->wait_r = cur_task;
    task_block(T_WAIT_PIPE);
    g_pipe_wait_cycles += perf_now() - t0;
    pp->wait_r = 0;
}

int kpipe_write(int h, const void *data, int len) {
    pipe_t *pp = pipe_by_handle(h);
    if (!pp || len < 0) return -1;
    const uint8_t *ud = (const uint8_t *)data;
    int wrote = 0;
    while (wrote < len) {
        if (!pp->open_r) return -1;                 /* reader gone */
        int free = PIPE_BUF - 1 - pp->len;
        if (free <= 0) { pipe_wait_writer(pp); continue; }
        int n = len - wrote; if (n > free) n = free;
        uint64_t c0 = perf_now();
        for (int k = 0; k < n; k++) {
            pp->buf[pp->tail] = ud[wrote + k];
            pp->tail = (uint16_t)((pp->tail + 1) % PIPE_BUF);
        }
        g_pipe_copy_cycles += perf_now() - c0;
        pp->len = (uint16_t)(pp->len + n);
        wrote += n;
        pipe_wake_reader(pp);
    }
    return 0;
}

int kpipe_read(int h, void *buf, int max) {
    pipe_t *pp = pipe_by_handle(h);
    if (!pp || max < 0) return -1;
    uint8_t *ub = (uint8_t *)buf;
    int got = 0;
    while (got < max) {
        while (pp->len == 0) {
            if (!pp->open_w) return got;            /* writer closed = EOF */
            pipe_wait_reader(pp);
        }
        uint64_t c0 = perf_now();
        while (got < max && pp->len > 0) {
            ub[got++] = pp->buf[pp->head];
            pp->head = (uint16_t)((pp->head + 1) % PIPE_BUF);
            pp->len = (uint16_t)(pp->len - 1);
        }
        g_pipe_copy_cycles += perf_now() - c0;
        pipe_wake_writer(pp);
    }
    return got;
}

void kpipe_close_write(int h) {
    pipe_t *pp = pipe_by_handle(h);
    if (!pp) return;
    pp->open_w = 0;
    pipe_wake_reader(pp);          /* EOF: unblock a reader waiting for data */
}

void kpipe_close_read(int h) {
    pipe_t *pp = pipe_by_handle(h);
    if (!pp) return;
    pp->open_r = 0;
    pipe_wake_writer(pp);          /* reader gone: unblock a full-pipe writer */
}

/* ---- the syscall dispatcher ---------------------------------------------- */

static int sys_touch_uid(const char *upath, int uid, int gid) {
    char p[FS_PATH_MAX];
    if (u2k_str(p, upath, sizeof(p)) != 0) return -3;
    if (fs_perm_check(p, uid, gid, PERM_WRITE) != 0) return -13;      /* EACCES */
    uint32_t c, s;
    int existed = fs_resolve_file(p, &c, &s) == 0;
    int r = fs_touch(p);
    if (r == FS_OK && !existed) acl_set(p, uid, gid, 0644);
    return r;
}

static int sys_mkdir_uid(const char *upath, int uid, int gid) {
    char p[FS_PATH_MAX];
    if (u2k_str(p, upath, sizeof(p)) != 0) return -3;
    if (fs_perm_check(p, uid, gid, PERM_WRITE) != 0) return -13;
    int r = fs_mkdir(p);
    if (r == FS_OK) acl_set(p, uid, gid, 0755);
    return r;
}

static int sys_save_uid(const char *upath, const char *udata, uint32_t size,
                        int uid, int gid) {
    char p[FS_PATH_MAX];
    static char buf[FS_DATA_MAX];
    if (size > FS_DATA_MAX) return -7;
    if (u2k_str(p, upath, sizeof(p)) != 0) return -3;
    /* Issue #78: copy through the task's page tables.  copy_from_user()
     * validates and faults in every page of [udata, udata+size). */
    if (copy_from_user(task_current(), buf, udata, size) != 0) return -3;
    if (fs_perm_check(p, uid, gid, PERM_WRITE) != 0) return -13;
    uint32_t c, s;
    int existed = fs_resolve_file(p, &c, &s) == 0;
    int r = fs_write_text(p, buf, size);
    if (r == FS_OK && !existed) acl_set(p, uid, gid, 0644);
    return r;
}

static void preempt_at_syscall_exit(int_frame_t *f) {
    /* the frame on this kernel stack doubles as the saved context; the
     * task resumes via cpu_frame_resume into ring3 later, with the
     * syscall return value already stored in frame->eax */
    if (preempt_depth_v > 0) return;          /* still inside a critical section */
    task_t *pick = 0;
    for (int k = 1; k <= MAX_TASKS && !pick; k++) {
        task_t *tt = &tasks[(cur_task->tid + k) % MAX_TASKS];
        if (tt != cur_task && tt->state == T_READY && !tt->ring0 && tt->resume_frame)
            pick = tt;
    }
    if (!pick) { need_resched = 0; return; }
    task_t *me = cur_task;
    me->ksp = (uint32_t)f;
    me->resume_frame = 1;
    me->state = T_READY;
    cur_task = pick;
    pick->state = T_RUNNING;
    pick->switches++;
    tls_apply(pick);
    cpu_frame_resume(pick->ksp, pick->space.dir, pick->kstack_top);
}

/* ---- L3: Linux i386 int 0x80 ABI syscall dispatch ----------------------
 * Classic i386 Linux numbers: eax=nr, ebx/ecx/edx/esi/edi/ebp args,
 * return in eax (-errno on failure).  Unknown numbers stay -ENOSYS and
 * never touch the CatOS syscall slot table.  The full implemented table,
 * layouts and limits live in
 * docs/developer/93-设计规格/kernel/linux-elf-l3-syscalls-2026-12-24.md. */

/* errno (classic i386) */
#define LX_EPERM    1
#define LX_ENOENT   2
#define LX_EIO      5
#define LX_EBADF    9
#define LX_ENOMEM   12
#define LX_EACCES   13
#define LX_EFAULT   14
#define LX_EMFILE   24
#define LX_EINVAL   22
#define LX_ENOTTY   25
#define LX_ENOSYS   38

static int lx_fd_slot(int fd) {
    if (fd < LX_FD_BASE || fd >= LX_FD_MAX) return -1;
    return fd - LX_FD_BASE;
}

#if CATOS_RX_TRACE
/* Read-only fd-slot state dump for the Links HTTP trace round.  Nothing here
 * alters slot state; kept under the RX_TRACE guard so release builds omit it. */
static void lx_rx_trace_fd(task_t *t, const char *tag, int fd) {
    int s = lx_fd_slot(fd);
    ser_write("[rx] "); ser_write(tag);
    ser_hex(" fd=", (uint32_t)fd);
    if (s < 0) { ser_write(" slot=-1\n"); return; }
    ser_hex(" s=", (uint32_t)s);
    ser_hex(" u=", t->lx_used[s]);
    ser_hex(" wr=", t->lx_wr[s]);
    ser_hex(" sk=", t->lx_sock[s]);
    ser_hex(" pi=", t->lx_pipe[s]);
    ser_hex(" px=", t->lx_pidx[s]);
    ser_write("\n");
}
static void lx_rx_trace_args(const char *tag, uint32_t a0, uint32_t a1, uint32_t a2) {
    ser_write("[rx] "); ser_write(tag);
    ser_hex(" b=", a0); ser_hex(" c=", a1); ser_hex(" d=", a2); ser_write("\n");
}
#endif

/* Fill the i386 Linux `struct stat64` layout consumed by musl/glibc i386
 * (120 B): st_dev@0(8), __st_ino_truncated@12, st_mode@16, st_nlink@20,
 * st_uid@24, st_gid@28, st_rdev@32(8), st_size@44(8), st_blksize@52,
 * st_blocks@56(8), st_atim@64(16), st_mtim@80(16), st_ctim@96(16),
 * st_ino@112(8).  (The old 64 B layout put st_mode at offset 8, so Links
 * saw neither S_IFDIR nor S_IFREG -> "Unknown file type", exit 1.) */
static int lx_stat_fill(task_t *t, uint32_t size, int is_dir, uint32_t ubuf) {
    if (!ubuf) return -LX_EFAULT;
    uint32_t st[30];
    memset(st, 0, sizeof(st));
    uint32_t mode = is_dir ? 0x41EDu : 0x81A4u;  /* S_IFDIR|0755 / S_IFREG|0644 */
    st[3] = 1u;                                   /* __st_ino_truncated (off 12) */
    st[4] = mode;                                 /* st_mode (off 16) */
    st[5] = 1u;                                   /* st_nlink (off 20) */
    st[6] = (uint32_t)t->uid;                     /* st_uid (24) */
    st[7] = (uint32_t)t->gid;                     /* st_gid (28) */
    st[11] = size;                                /* st_size lo (off 44) */
    st[13] = 4096u;                               /* st_blksize (52) */
    st[14] = (size + 511u) / 512u;                /* st_blocks lo (56) */
    st[28] = 1u;                                  /* st_ino lo (112) */
    return copy_to_user(t, (void *)ubuf, st, sizeof(st));
}

static int lx_stat_path(task_t *t, const char *path, uint32_t ubuf) {
    uint32_t clus = 0, size = 0;
    if (fs_resolve_file(path, &clus, &size) != 0) return -LX_ENOENT;
    return lx_stat_fill(t, size, fs_is_dir(path), ubuf);
}

static int lx_socket(task_t *t) {
    for (int i = 0; i < LX_FD_SLOTS; i++) {
        if (t->lx_used[i]) continue;
        t->lx_used[i] = 1; t->lx_wr[i] = 1; t->lx_sock[i] = 1;
        t->lx_pipe[i] = 0; t->lx_pidx[i] = 0;
        t->lx_off[i] = 0; t->lx_path[i][0] = 0;
        return LX_FD_BASE + i;
    }
    return -LX_EMFILE;
}

static int lx_connect(task_t *t, int fd, uint32_t uaddr) {
    int s = lx_fd_slot(fd);
    if (s < 0 || !t->lx_sock[s]) return -LX_EBADF;
    if (!uaddr) return -LX_EFAULT;
    uint8_t sa[16];
    if (copy_from_user(t, sa, (const void *)uaddr, 16) != 0) return -LX_EFAULT;
    uint16_t port = (uint16_t)((sa[2] << 8) | sa[3]);
    uint8_t ip[4] = { sa[4], sa[5], sa[6], sa[7] };
    int cr = net_tcp_connect(ip, port);
    return cr == 0 ? 0 : -LX_ENOSYS;
}

static int lx_sendto(task_t *t, int fd, uint32_t ubuf, int len) {
    int s = lx_fd_slot(fd);
    if (s < 0 || !t->lx_sock[s]) return -LX_EBADF;
    if (!ubuf || len < 0) return -LX_EFAULT;
    char *buf = e3_fw_buf[t->tid];
    if (len > (int)sizeof(e3_fw_buf[0])) len = (int)sizeof(e3_fw_buf[0]);
    if (copy_from_user(t, buf, (const void *)ubuf, (uint32_t)len) != 0) return -LX_EFAULT;
    net_tcp_send((uint8_t *)buf, len);
    return len;
}

static int lx_recvfrom(task_t *t, int fd, uint32_t ubuf, int len) {
    int s = lx_fd_slot(fd);
    if (s < 0 || !t->lx_sock[s]) return -LX_EBADF;
    if (!ubuf || len < 0) return -LX_EFAULT;
    char *buf = e3_fr_buf[t->tid];
    if (len > (int)sizeof(e3_fr_buf[0])) len = (int)sizeof(e3_fr_buf[0]);
    int n = net_tcp_recv((uint8_t *)buf, len, 50);
    if (n > 0 && copy_to_user(t, (void *)ubuf, buf, (uint32_t)n) != 0) return -LX_EFAULT;
    /* Clean peer FIN (EOF) maps to a 0 read, the Linux EOF convention; other
     * failures (RST/error) keep their negative errno. */
    if (n < 0 && net_tcp_eof()) return 0;
    return n;
}

/* Pipe / socketpair buffer I/O helpers, shared by plain read/write and the
 * sendmsg/recvmsg scatter paths.  Read drains the read-end pidx; write appends
 * to the write-end pidx (the stashed off[] slot for a mode-3 pair). */
static int lx_pipe_read(task_t *t, int s, uint32_t ubuf, int len) {
    int idx = t->lx_pidx[s];
    int avail = (int)t->lx_plen[idx] - (int)t->lx_poff[idx];
    if (avail <= 0) return -11;                  /* -EAGAIN */
    if (len < 0) return -LX_EINVAL;
    if (len > avail) len = avail;
    if (len > 0 && copy_to_user(t, (void *)ubuf,
            &t->lx_pbuf[idx][t->lx_poff[idx]], (uint32_t)len) != 0)
        return -LX_EFAULT;
    t->lx_poff[idx] = (uint16_t)(t->lx_poff[idx] + len);
    if (t->lx_poff[idx] >= t->lx_plen[idx]) { t->lx_plen[idx] = 0; t->lx_poff[idx] = 0; }
    return len;
}

static int lx_pipe_write(task_t *t, int s, uint32_t ubuf, int len) {
    int idx = (t->lx_pipe[s] == 3) ? (int)t->lx_off[s] : t->lx_pidx[s];
    if (len < 0) return -LX_EINVAL;
    uint8_t tmp[64];
    int done = 0;
    while (done < len) {
        int room = LX_PIPE_CAP - (int)t->lx_plen[idx];
        if (room <= 0) break;
        int chunk = len - done;
        if (chunk > room) chunk = room;
        if (chunk > (int)sizeof(tmp)) chunk = (int)sizeof(tmp);
        if (copy_from_user(t, tmp, (const void *)(ubuf + (uint32_t)done), (uint32_t)chunk) != 0)
            return done ? done : -LX_EFAULT;
        for (int k = 0; k < chunk; k++)
            t->lx_pbuf[idx][t->lx_plen[idx] + k] = tmp[k];
        t->lx_plen[idx] = (uint16_t)(t->lx_plen[idx] + (uint16_t)chunk);
        done += chunk;
    }
    return done;
}

/* sendmsg/recvmsg msghdr layout (i386, 32-bit):
 *   msg_name(0) msg_namelen(4) msg_iov(8) msg_iovlen(12)
 *   msg_control(16) msg_controllen(20) msg_flags(24).
 * The socket stack keeps one shared TCP context (UDP datagrams go through the
 * dedicated CE UDP syscalls, not an fd-bound socket), so the peer address is
 * not tracked and ancillary control data is neither copied nor returned; the
 * name/control/flags fields are still unpacked and range-checked so a guest
 * passing a truncated or oversized msghdr gets EINVAL/EFAULT instead of a
 * silent garbage read.  The scatter iovec routes to the plain sendto/recvfrom
 * helpers (same per-segment snapshot buffer as write/read). */
#define MH_NAME        0u
#define MH_NAMELEN     4u
#define MH_IOV         8u
#define MH_IOVLEN      12u
#define MH_CONTROL     16u
#define MH_CONTROLLEN  20u
#define MH_FLAGS       24u
#define MH_MAX_CTL     256u

static int lx_msghdr_unpack(task_t *t, uint32_t umsg,
                            uint32_t *iov, uint32_t *iovlen) {
    if (!umsg) return -LX_EFAULT;
    uint32_t name, namelen, control, controllen, flags;
    if (copy_from_user(t, &name, (const void *)(umsg + MH_NAME), 4) != 0) return -LX_EFAULT;
    if (copy_from_user(t, &namelen, (const void *)(umsg + MH_NAMELEN), 4) != 0) return -LX_EFAULT;
    if (copy_from_user(t, iov, (const void *)(umsg + MH_IOV), 4) != 0) return -LX_EFAULT;
    if (copy_from_user(t, iovlen, (const void *)(umsg + MH_IOVLEN), 4) != 0) return -LX_EFAULT;
    if (copy_from_user(t, &control, (const void *)(umsg + MH_CONTROL), 4) != 0) return -LX_EFAULT;
    if (copy_from_user(t, &controllen, (const void *)(umsg + MH_CONTROLLEN), 4) != 0) return -LX_EFAULT;
    if (copy_from_user(t, &flags, (const void *)(umsg + MH_FLAGS), 4) != 0) return -LX_EFAULT;
    /* sockaddr_in family(2)+port(2)+addr(4)+zero(8) = 16; a name pointer
     * with a shorter or absurd length can't describe a valid socket address. */
    if (name && (namelen < 2u || namelen > 16u)) return -LX_EINVAL;
    if (control && controllen > MH_MAX_CTL) return -LX_EINVAL;
    if (*iovlen > 16u) return -LX_EINVAL;
    (void)flags;   /* OOB/PEEK/DONTWAIT etc.: not acted on by this stack */
    return 0;
}

static int lx_sendmsg(task_t *t, int fd, uint32_t umsg) {
    int s = lx_fd_slot(fd);
    if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
    int is_pipe_w = (t->lx_pipe[s] == 2 || t->lx_pipe[s] == 3);
    if (!t->lx_sock[s] && !is_pipe_w) return -LX_EBADF;
    uint32_t iov, iovlen;
    int rc = lx_msghdr_unpack(t, umsg, &iov, &iovlen);
    if (rc != 0) return rc;
    int total = 0;
    for (uint32_t i = 0; i < iovlen; i++) {
        uint32_t e = iov + i * 8u;
        uint32_t base, len;
        if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
        if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
        if (len == 0) continue;
        int n = t->lx_sock[s] ? lx_sendto(t, fd, base, (int)len)
                              : lx_pipe_write(t, s, base, (int)len);
        if (n < 0) return n;
        total += n;
    }
    return total;
}

static int lx_recvmsg(task_t *t, int fd, uint32_t umsg) {
    int s = lx_fd_slot(fd);
    if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
    int is_pipe_r = (t->lx_pipe[s] == 1 || t->lx_pipe[s] == 3);
    if (!t->lx_sock[s] && !is_pipe_r) return -LX_EBADF;
    uint32_t iov, iovlen;
    int rc = lx_msghdr_unpack(t, umsg, &iov, &iovlen);
    if (rc != 0) return rc;
    int total = 0;
    for (uint32_t i = 0; i < iovlen; i++) {
        uint32_t e = iov + i * 8u;
        uint32_t base, len;
        if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
        if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
        if (len == 0) continue;
        int n = t->lx_sock[s] ? lx_recvfrom(t, fd, base, (int)len)
                              : lx_pipe_read(t, s, base, (int)len);
        if (n < 0) return n;
        total += n;
        if (n < (int)len) break;
    }
    /* No peer address is tracked on the shared TCP context: report a zero
     * source sockaddr length and zero message flags back to the caller. */
    {
        uint32_t name, control, flags;
        if (copy_from_user(t, &name, (const void *)(umsg + MH_NAME), 4) == 0 && name) {
            uint32_t z = 0;
            (void)copy_to_user(t, (void *)(umsg + MH_NAMELEN), &z, 4);
        }
        if (copy_from_user(t, &control, (const void *)(umsg + MH_CONTROL), 4) == 0 && control) {
            uint32_t z = 0;
            (void)copy_to_user(t, (void *)(umsg + MH_CONTROLLEN), &z, 4);
        }
        if (copy_from_user(t, &flags, (const void *)(umsg + MH_FLAGS), 4) == 0) {
            uint32_t z = 0;
            (void)copy_to_user(t, (void *)(umsg + MH_FLAGS), &z, 4);
        }
    }
    return total;
}

static int lx_getsockopt(task_t *t, uint32_t uoptval, uint32_t uoptlen) {
    /* SO_ERROR etc.: report a zero int (our connect blocks to established,
     * so there is no pending error).  Zeroing the optval buffer matters:
     * Links' connected() reads the uninitialized err otherwise and retries. */
    if (uoptval) { uint32_t z = 0; copy_to_user(t, (void *)uoptval, &z, 4); }
    if (uoptlen) { uint32_t l = 4; copy_to_user(t, (void *)uoptlen, &l, 4); }
    return 0;
}

static int lx_file_read(task_t *t, int s, uint32_t ubuf, int len) {
    if (!ubuf || len < 0) return -LX_EFAULT;
    if (len > 16384) len = 16384;
    char *fbuf = e3_fr_buf[t->tid];
    int n = fs_read_at(t->lx_path[s], fbuf, (int)t->lx_off[s], len);
    if (n < 0) return -LX_EIO;
    if (n > 0 && copy_to_user(t, (void *)ubuf, fbuf, (uint32_t)n) != 0)
        return -LX_EFAULT;
    t->lx_off[s] += (uint32_t)n;
    return n;
}

static int lx_file_write(task_t *t, int s, uint32_t ubuf, int len) {
    if (!ubuf || len < 0) return -LX_EFAULT;
    if (len > 16384) len = 16384;
    char *wbuf = e3_fw_buf[t->tid];
    if (copy_from_user(t, wbuf, (const void *)ubuf, (uint32_t)len) != 0)
        return -LX_EFAULT;
    int mode = t->lx_off[s] ? 1 : 0;
    if (fs_write_raw_mode(t->lx_path[s], wbuf, (uint32_t)len, mode) != 0)
        return -LX_EIO;
    t->lx_off[s] += (uint32_t)len;
    return len;
}

static int lx_vga_write(task_t *t, uint32_t ubuf, int len) {
    if (!ubuf || len < 0) return -LX_EFAULT;
    if (len > 65536) len = 65536;
    char b[256];
    int total = 0;
    while (total < len) {
        int n = len - total;
        if (n > (int)sizeof(b)) n = (int)sizeof(b);
        if (copy_from_user(t, b, (const void *)(ubuf + (uint32_t)total),
                           (uint32_t)n) != 0)
            return total ? total : -LX_EFAULT;
#if CATOS_RX_TRACE
        ser_write("[tx] vga len="); ser_hex("", (uint32_t)len);
        for (int i = 0; i < n && i < 64; i++) ser_hex(" ", b[i]);
        ser_write("\n");
#endif
        vga_write_n(b, n, 1);
        total += n;
    }
    return total;
}

/* i386 rlimit resources (asm-generic/resource.h).  The kernel has no real
 * accounting; report benign fixed limits so libc startup (prlimit64/getrlimit)
 * does not bail out with ENOSYS. */
#define LX_RLIM_INFINITY 0xFFFFFFFFu
static void lx_rlimit_pair(int res, uint64_t *cur, uint64_t *max) {
    uint64_t c = 0xFFFFFFFFFFFFFFFFULL, m = 0xFFFFFFFFFFFFFFFFULL;
    if (res == 3) { c = 8u * 1024u * 1024u; m = 0xFFFFFFFFFFFFFFFFULL; }  /* RLIMIT_STACK */
    else if (res == 7) { c = 1024u; m = 4096u; }                         /* RLIMIT_NOFILE */
    else if (res == 5) { c = 256u; m = 4096u; }                          /* RLIMIT_CORE? no: RLIMIT_NPROC=6 */
    else if (res == 6) { c = 1024u; m = 4096u; }                         /* RLIMIT_NPROC */
    else if (res == 4) { c = 0xFFFFFFFFFFFFFFFFULL; m = 0xFFFFFFFFFFFFFFFFULL; }
    else if (res == 12 || res == 13) { c = 8192u; m = 8192u; }           /* RLIMIT_NICE/RTPRIO-ish */
    *cur = c; *max = m;
}

/* Minimal pipe(2): two fds sharing one tiny in-kernel buffer.  Enough for
 * libc/Links self-pipe signal handling; read on empty returns -EAGAIN. */
static int lx_pipe_new(task_t *t, uint32_t ufds) {
    int ia = -1, ib = -1, pi = -1;
    for (int i = 0; i < LX_FD_SLOTS; i++) {
        if (t->lx_used[i]) continue;
        if (ia < 0) ia = i;
        else { ib = i; break; }
    }
    if (ib < 0) return -LX_EMFILE;
    for (int k = 0; k < LX_PIPES; k++) if (!t->lx_pused[k]) { pi = k; break; }
    if (pi < 0) return -LX_EMFILE;
    t->lx_pused[pi] = 1; t->lx_plen[pi] = 0; t->lx_poff[pi] = 0;
    t->lx_used[ia] = 1; t->lx_wr[ia] = 0; t->lx_sock[ia] = 0;
    t->lx_pipe[ia] = 1; t->lx_pidx[ia] = (uint8_t)pi; t->lx_off[ia] = 0; t->lx_path[ia][0] = 0;
    t->lx_used[ib] = 1; t->lx_wr[ib] = 1; t->lx_sock[ib] = 0;
    t->lx_pipe[ib] = 2; t->lx_pidx[ib] = (uint8_t)pi; t->lx_off[ib] = 0; t->lx_path[ib][0] = 0;
    int fds[2];
    fds[0] = LX_FD_BASE + ia; fds[1] = LX_FD_BASE + ib;
#if CATOS_RX_TRACE
    ser_write("[rx] pipe fds="); ser_hex("", fds[0]); ser_hex(" /", fds[1]); ser_write("\n");
#endif
    if (copy_to_user(t, (void *)ufds, fds, 8) != 0) return -LX_EFAULT;
    return 0;
}

/* socketpair(2): local full-duplex pair.  The pair owns two independent tiny
 * buffers, one per direction: slot ia reads pa / writes pb, slot ib reads pb /
 * writes pa.  The read-end pidx lives in lx_pidx[]; the write-end pidx for a
 * mode-3 pair is stashed in the spare lx_off[] slot (file-offset field unused
 * by pipes), so no extra per-slot struct field is needed.  Read and write
 * room / readiness are judged on their own buffer.  domain/type/protocol
 * arguments are accepted and ignored. */
static int lx_socketpair_new(task_t *t, uint32_t ufds) {
    int ia = -1, ib = -1, pa = -1, pb = -1;
    for (int i = 0; i < LX_FD_SLOTS; i++) {
        if (t->lx_used[i]) continue;
        if (ia < 0) ia = i;
        else { ib = i; break; }
    }
    if (ib < 0) return -LX_EMFILE;
    for (int k = 0; k < LX_PIPES; k++) {
        if (t->lx_pused[k]) continue;
        if (pa < 0) pa = k;
        else { pb = k; break; }
    }
    if (pb < 0) { t->lx_pused[pa] = 0; return -LX_EMFILE; }
    t->lx_pused[pa] = 1; t->lx_plen[pa] = 0; t->lx_poff[pa] = 0;
    t->lx_pused[pb] = 1; t->lx_plen[pb] = 0; t->lx_poff[pb] = 0;
    t->lx_used[ia] = 1; t->lx_wr[ia] = 1; t->lx_sock[ia] = 0;
    t->lx_pipe[ia] = 3; t->lx_pidx[ia] = (uint8_t)pa; t->lx_off[ia] = (uint32_t)pb;
    t->lx_path[ia][0] = 0;
    t->lx_used[ib] = 1; t->lx_wr[ib] = 1; t->lx_sock[ib] = 0;
    t->lx_pipe[ib] = 3; t->lx_pidx[ib] = (uint8_t)pb; t->lx_off[ib] = (uint32_t)pa;
    t->lx_path[ib][0] = 0;
    int fds[2];
    fds[0] = LX_FD_BASE + ia; fds[1] = LX_FD_BASE + ib;
    if (copy_to_user(t, (void *)ufds, fds, 8) != 0) return -LX_EFAULT;
    return 0;
}

/* Release slot s with the same semantics as close(6): reset the TCP socket
 * only when no other slot still aliases the same socket context, drop the
 * pipe buffer only when no other slot still references the same pidx, then
 * clear the slot fields.  Caller has already validated the slot is in range
 * and used. */
static void lx_close_slot(task_t *t, int s) {
    if (t->lx_sock[s]) {
        int other = 0;
        for (int j = 0; j < LX_FD_SLOTS; j++)
            if (j != s && t->lx_used[j] && t->lx_sock[j]) { other = 1; break; }
        if (!other) net_tcp_reset();
    }
    if (t->lx_pipe[s]) {
        int pr = t->lx_pidx[s];
        int pw = (t->lx_pipe[s] == 3) ? (int)t->lx_off[s] : -1;
        t->lx_pipe[s] = 0; t->lx_pidx[s] = 0; t->lx_off[s] = 0;
        /* A mode-3 pair buffer may be aliased via either end's read pidx or
         * the other end's stashed write pidx; scan both before freeing. */
        for (int pi = pr; ; pi = pw) {
            int still = 0;
            for (int j = 0; j < LX_FD_SLOTS; j++) {
                if (!t->lx_used[j] || j == s || !t->lx_pipe[j]) continue;
                if (t->lx_pidx[j] == pi ||
                    (t->lx_pipe[j] == 3 && (int)t->lx_off[j] == pi)) still = 1;
            }
            if (!still) { t->lx_pused[pi] = 0; t->lx_plen[pi] = 0; t->lx_poff[pi] = 0; }
            if (pw < 0 || pi == pw) break;
        }
    }
    t->lx_used[s] = 0; t->lx_off[s] = 0;
    t->lx_wr[s] = 0; t->lx_sock[s] = 0;
}

/* Duplicate the live metadata of source slot src into destination slot dst.
 * Fields copied: used/wr/sock/pipe/pidx/off plus the path string.  The path
 * is copied with a freestanding loop (no libc memcpy); dst must be an
 * unused or already-released slot.  The two slots then alias the same
 * socket/pipe/file by value; last-reference release is handled in
 * lx_close_slot (no other slot aliases the socket/pipe context before reset). */
static void lx_copy_slot(task_t *t, int src, int dst) {
    t->lx_used[dst] = t->lx_used[src];
    t->lx_wr[dst]   = t->lx_wr[src];
    t->lx_sock[dst] = t->lx_sock[src];
    t->lx_pipe[dst] = t->lx_pipe[src];
    t->lx_pidx[dst] = t->lx_pidx[src];
    t->lx_off[dst]   = t->lx_off[src];
    int q = 0;
    while (t->lx_path[src][q] && q < 158) { t->lx_path[dst][q] = t->lx_path[src][q]; q++; }
    t->lx_path[dst][q] = 0;
}

/* Per-slot readiness snapshot for poll/select.  The netstack still serves a
 * single shared TCP context, so socket slots read the global active/rxlen
 * state; pipe slots are judged on their own buffer.  Unused slots and plain
 * files report neither readable nor writable, so stale bits in the user
 * fdset get cleared instead of being advertised as ready. */
static void lx_slot_ready(task_t *t, int s, int *rd, int *wr) {
    *rd = 0; *wr = 0;
    if (!t->lx_used[s]) return;
    if (t->lx_sock[s]) {
        /* Readable while the receive buffer holds anything, or once the peer
         * FIN/half-close has been recorded (EOF): buffered-but-unread bytes
         * and the final EOF must both surface to poll/select so the guest can
         * issue the closing read that returns 0.  A never-connected or RST
         * socket is not reported readable. */
        *rd = net_tcp_rxlen() > 0 || net_tcp_eof();
        *wr = net_tcp_active();
    } else if (t->lx_pipe[s] == 1 || t->lx_pipe[s] == 3) {
        int pi = t->lx_pidx[s];
        *rd = ((int)t->lx_plen[pi] - (int)t->lx_poff[pi]) > 0;
        if (t->lx_pipe[s] == 3) {
            int pw = (int)t->lx_off[s];
            *wr = ((int)t->lx_plen[pw] < LX_PIPE_CAP);
        }
    } else if (t->lx_pipe[s] == 2) {
        int pi = t->lx_pidx[s];
        *wr = ((int)t->lx_plen[pi] < LX_PIPE_CAP);
    }
}

static int linux_syscall_dispatch(task_t *t, int_frame_t *f) {
    uint32_t nr = f->eax;
    uint32_t a0 = f->ebx, a1 = f->ecx, a2 = f->edx;
    uint32_t a3 = f->esi, a4 = f->edi, a5 = f->ebp;
    (void)a4; (void)a5;
#if CATOS_RX_TRACE
    /* Entry breadcrumb for the fd/socket syscall families under trace. */
    switch (nr) {
    case 3: case 4: case 5: case 6: case 42: case 331:
    case 41: case 63: case 330: case 102: case 359: case 362:
    case 369: case 371: case 370: case 372: case 145: case 146:
    case 168: case 142: case 82: case 295:
        ser_write("[rx] enter nr="); ser_hex("", nr);
        ser_hex(" b=", a0); ser_hex(" c=", a1); ser_hex(" d=", a2); ser_write("\n");
        break;
    }
#endif
    switch (nr) {
    case 1:    /* exit */
    case 252:  /* exit_group */
        task_exit_current((int)a0);
        return 0;
    case 3: {  /* read(fd, buf, len) */
        int fd = (int)a0;
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "read", fd);
#endif
        if (fd == 0) return 0;
        int s = lx_fd_slot(fd);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        if (t->lx_sock[s]) return lx_recvfrom(t, fd, a1, (int)a2);
        if (t->lx_pipe[s] == 1 || t->lx_pipe[s] == 3)
            return lx_pipe_read(t, s, a1, (int)a2);
        if (t->lx_pipe[s] != 0) return -LX_EBADF;
        return lx_file_read(t, s, a1, (int)a2);
    }
    case 4: {  /* write(fd, buf, len) */
        int fd = (int)a0;
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "write", fd);
#endif
        if (fd == 1 || fd == 2) return lx_vga_write(t, a1, (int)a2);
        int s = lx_fd_slot(fd);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        if (t->lx_sock[s]) return lx_sendto(t, fd, a1, (int)a2);
        if (t->lx_pipe[s] == 2 || t->lx_pipe[s] == 3)
            return lx_pipe_write(t, s, a1, (int)a2);
        if (t->lx_pipe[s] != 0) return -LX_EBADF;
        if (!t->lx_wr[s]) return -LX_EBADF;
        return lx_file_write(t, s, a1, (int)a2);
    }
    case 5: {  /* open(path, flags, mode) */
        int flags = (int)a1;
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a0, sizeof(p)) != 0) return -LX_EFAULT;
#if CATOS_RX_TRACE
        ser_write("[rx] open path="); ser_write(p); ser_write("\n");
#endif
        int acc = flags & 3;                    /* 0=rd, 1=wr, 2=rw */
        int need = (acc == 0) ? PERM_READ : PERM_WRITE;
        if (fs_perm_check(p, t->uid, t->gid, need) != 0) return -LX_EACCES;
        for (int i = 0; i < LX_FD_SLOTS; i++) {
            if (t->lx_used[i]) continue;
            int q = 0; while (p[q] && q < 158) { t->lx_path[i][q] = p[q]; q++; }
            t->lx_path[i][q] = 0;
            t->lx_off[i] = 0; t->lx_wr[i] = (acc != 0) ? 1 : 0;
            t->lx_sock[i] = 0; t->lx_pipe[i] = 0; t->lx_pidx[i] = 0; t->lx_used[i] = 1;
            if (t->lx_wr[i] && (flags & 512))      /* O_TRUNC */
                fs_write_raw_mode(t->lx_path[i], "", 0, 0);
#if CATOS_RX_TRACE
            lx_rx_trace_fd(t, "open->", LX_FD_BASE + i);
#endif
            return LX_FD_BASE + i;
        }
        return -LX_EMFILE;
    }
    case 6: {  /* close(fd) */
        int s = lx_fd_slot((int)a0);
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "close", (int)a0);
#endif
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        lx_close_slot(t, s);
        return 0;
    }
    case 42: case 331: { /* pipe / pipe2(int fds[2]) */
        return lx_pipe_new(t, a0);
    }
    case 41: {  /* dup(oldfd) */
        int s = lx_fd_slot((int)a0);
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "dup", (int)a0);
#endif
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        int d = -1;
        for (int i = 0; i < LX_FD_SLOTS; i++) {
            if (i == s) continue;              /* never reuse the source slot */
            if (!t->lx_used[i]) { d = i; break; }
        }
        if (d < 0) return -LX_EMFILE;
        lx_copy_slot(t, s, d);
        return LX_FD_BASE + d;
    }
    case 63: {  /* dup2(oldfd, newfd) */
        int s = lx_fd_slot((int)a0);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        int nfd = (int)a1;
        if (nfd == (int)a0) return nfd;        /* same fd: success, no-op */
        int d = lx_fd_slot(nfd);
        if (d < 0) return -LX_EBADF;
        if (t->lx_used[d]) lx_close_slot(t, d); /* release the old target first */
        lx_copy_slot(t, s, d);
        return nfd;
    }
    case 330: { /* dup3(oldfd, newfd, flags) */
        int nfd = (int)a1;
        if ((int)a0 == nfd) return -LX_EINVAL;
        int s = lx_fd_slot((int)a0);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        int d = lx_fd_slot(nfd);
        if (d < 0) return -LX_EBADF;
        /* flags (O_CLOEXEC etc.) are ignored this round: the slot table has
         * no close-on-exec flag to mirror yet. */
        if (t->lx_used[d]) lx_close_slot(t, d);
        lx_copy_slot(t, s, d);
        return nfd;
    }
    case 19: { /* lseek(fd, off, whence) */
        int s = lx_fd_slot((int)a0);
        int off = (int)a1, wh = (int)a2;
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        int nob;
        if (wh == 0) nob = off;
        else if (wh == 1) nob = (int)t->lx_off[s] + off;
        else return -LX_EINVAL;
        if (nob < 0) return -LX_EINVAL;
        t->lx_off[s] = (uint32_t)nob;
        return nob;
    }
    case 140: { /* _llseek(fd, off_hi, off_lo, result, whence) */
        int s = lx_fd_slot((int)a0);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        uint32_t res = t->lx_off[s];
        if (a3 && copy_to_user(t, (void *)a3, &res, 4) != 0) return -LX_EFAULT;
        return 0;
    }
    case 13: {  /* time(NULL) */
        return (int)(uptime_ms() / 1000u);
    }
    case 78: {  /* gettimeofday(tv, tz) */
        if (!a0) return 0;
        uint32_t ms = uptime_ms();
        uint32_t tv[2] = { ms / 1000u, (ms % 1000u) * 1000u };
        if (copy_to_user(t, (void *)a0, tv, 8) != 0) return -LX_EFAULT;
        return 0;
    }
    case 265: case 403: {  /* clock_gettime / clock_gettime64(clk, ts) */
        if (!a1) return -LX_EFAULT;
        uint32_t ms = uptime_ms();
        uint32_t ts[2] = { ms / 1000u, (ms % 1000u) * 1000000u };
        if (copy_to_user(t, (void *)a1, ts, 8) != 0) return -LX_EFAULT;
        return 0;
    }
    case 122: { /* uname(buf) */
        if (!a0) return -LX_EFAULT;
        char blk[390];
        memset(blk, 0, sizeof(blk));
        /* each field 65 B: sysname/nodename/release/version/machine/domain */
        const char *fields[5] = { "Linux", "CatOS", "2.92", "CatOS L3", "i386" };
        for (int k = 0; k < 5; k++) {
            const char *s = fields[k]; int q = 0;
            while (s[q] && q < 64) { blk[k * 65 + q] = s[q]; q++; }
        }
        if (copy_to_user(t, (void *)a0, blk, sizeof(blk)) != 0) return -LX_EFAULT;
        return 0;
    }
    case 355: { /* getrandom(buf, len, flags) */
        if (!a0 || (int)a1 < 0) return -LX_EFAULT;
        int len = (int)a1; if (len > 64) len = 64;
        uint8_t b[64];
        uint32_t x = timer_ticks ^ 0x9E3779B9u;
        for (int i = 0; i < len; i++) {
            x = x * 1664525u + 1013904223u;
            b[i] = (uint8_t)(x >> 16);
        }
        if (copy_to_user(t, (void *)a0, b, (uint32_t)len) != 0) return -LX_EFAULT;
        return len;
    }
    case 20:   /* getpid */
        return t->tid;
    case 64:   /* getppid */
        return 0;
    case 24: case 49:   /* getuid / geteuid */
        return t->uid;
    case 47: case 50:   /* getgid / getegid */
        return t->gid;
    case 33: {  /* access(path, mode) */
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a0, sizeof(p)) != 0) return -LX_EFAULT;
        if (fs_perm_check(p, t->uid, t->gid, PERM_READ) != 0) return -LX_EACCES;
        return 0;
    }
    case 183: { /* getcwd(buf, size) */
        if (!a0 || (int)a1 <= 0) return -LX_EFAULT;
        char p[FS_PATH_MAX];
        fs_pwd(p, sizeof(p));
        uint32_t L = 0; while (p[L] && L < FS_PATH_MAX - 1) L++;
        if (L >= a1) return -LX_EINVAL;
        if (copy_to_user(t, (void *)a0, p, L + 1) != 0) return -LX_EFAULT;
        return (int)L;
    }
    case 106: case 107: { /* stat / lstat(path, buf) */
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a0, sizeof(p)) != 0) return -LX_EFAULT;
        return lx_stat_path(t, p, a1);
    }
    case 108: { /* fstat(fd, buf) */
        int s = lx_fd_slot((int)a0);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        if (t->lx_sock[s]) return lx_stat_fill(t, 0, 0, a1);
        uint32_t clus = 0, size = 0;
        if (fs_resolve_file(t->lx_path[s], &clus, &size) != 0) return -LX_ENOENT;
        return lx_stat_fill(t, size, 0, a1);
    }
    case 195: case 196: case 197: { /* stat64/lstat64/fstat64: minimal size fill */
        char p[FS_PATH_MAX];
        int fd = (int)a0;
        uint32_t ubuf = a1;
        if (nr == 197) {
            int s = lx_fd_slot(fd);
            if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
            if (t->lx_sock[s]) return lx_stat_fill(t, 0, 0, ubuf);
            uint32_t clus = 0, size = 0;
            if (fs_resolve_file(t->lx_path[s], &clus, &size) != 0) return -LX_ENOENT;
            return lx_stat_fill(t, size, 0, ubuf);
        }
        if (u2k_str(p, (const char *)a0, sizeof(p)) != 0) return -LX_EFAULT;
        return lx_stat_path(t, p, ubuf);
    }
    case 295: { /* openat(dirfd, path, flags, mode): ignore dirfd */
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) return -LX_EFAULT;
        int flags = (int)a2;
        int acc = flags & 3;
        int need = (acc == 0) ? PERM_READ : PERM_WRITE;
        if (fs_perm_check(p, t->uid, t->gid, need) != 0) return -LX_EACCES;
        for (int i = 0; i < LX_FD_SLOTS; i++) {
            if (t->lx_used[i]) continue;
            int q = 0; while (p[q] && q < 158) { t->lx_path[i][q] = p[q]; q++; }
            t->lx_path[i][q] = 0;
            t->lx_off[i] = 0; t->lx_wr[i] = (acc != 0) ? 1 : 0;
            t->lx_sock[i] = 0; t->lx_used[i] = 1;
            return LX_FD_BASE + i;
        }
        return -LX_EMFILE;
    }
    case 145: { /* readv(fd, iov, iovcnt) */
        int fd = (int)a0;
        int s = lx_fd_slot(fd);
        int iovcnt = (int)a2;
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        if (iovcnt < 0 || iovcnt > 16) return -LX_EINVAL;
        if (t->lx_sock[s]) {
            /* readv on a socket: scatter the stream into the iovec. */
            int total = 0;
            for (int i = 0; i < iovcnt; i++) {
                uint32_t e = a1 + (uint32_t)i * 8u;
                uint32_t base, len;
                if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
                if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
                if (len == 0) continue;
                int n = lx_recvfrom(t, fd, base, (int)len);
                if (n < 0) return n;
                total += n;
                if (n < (int)len) break;
            }
            return total;
        }
        int total = 0;
        for (int i = 0; i < iovcnt; i++) {
            uint32_t e = a1 + (uint32_t)i * 8u;
            uint32_t base, len;
            if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
            if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
            if (len == 0) continue;
            int n = lx_file_read(t, s, base, (int)len);
            if (n < 0) return n;
            total += n;
            if (n < (int)len) break;
        }
        return total;
    }
    case 146: { /* writev(fd, iov, iovcnt) */
        int fd = (int)a0;
        int iovcnt = (int)a2;
        if (iovcnt < 0 || iovcnt > 16) return -LX_EINVAL;
        if (fd == 1 || fd == 2) {
            int total = 0;
            for (int i = 0; i < iovcnt; i++) {
                uint32_t e = a1 + (uint32_t)i * 8u;
                uint32_t base, len;
                if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
                if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
                if (len == 0) continue;
                int n = lx_vga_write(t, base, (int)len);
                if (n < 0) return n;
                total += n;
            }
            return total;
        }
        int s = lx_fd_slot(fd);
        if (s < 0 || !t->lx_used[s]) return -LX_EBADF;
        if (t->lx_sock[s]) {
            /* writev on a socket: gather the iovec onto the shared TCP context. */
            int total = 0;
            for (int i = 0; i < iovcnt; i++) {
                uint32_t e = a1 + (uint32_t)i * 8u;
                uint32_t base, len;
                if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
                if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
                if (len == 0) continue;
                int n = lx_sendto(t, fd, base, (int)len);
                if (n < 0) return n;
                total += n;
            }
            return total;
        }
        if (!t->lx_wr[s]) return -LX_EBADF;
        int total = 0;
        for (int i = 0; i < iovcnt; i++) {
            uint32_t e = a1 + (uint32_t)i * 8u;
            uint32_t base, len;
            if (copy_from_user(t, &base, (const void *)e, 4) != 0) return -LX_EFAULT;
            if (copy_from_user(t, &len, (const void *)(e + 4u), 4) != 0) return -LX_EFAULT;
            if (len == 0) continue;
            int n = lx_file_write(t, s, base, (int)len);
            if (n < 0) return n;
            total += n;
        }
        return total;
    }
    case 192: case 90: {  /* mmap2 / mmap(addr, len, prot, flags, fd, off) */
        uint32_t len = a1;
        int writable = ((int)a2 & 2) ? 1 : 0;
        if (len == 0) return -LX_EINVAL;
        uint32_t base = vma_lx_mmap_anon(t, len, writable);
        if (!base) return -LX_ENOMEM;
        if (((int)a3 & 0x10) &&
            (a0 < USER_MMAP_BASE ||
             a0 + ((len + 0xFFFu) & ~0xFFFu) > USER_MMAP_END)) {
            vma_lx_munmap(t, base, len);
            return -LX_EINVAL;
        }
        return (int)base;
    }
    case 91: {  /* munmap(addr, len) */
        int r = vma_lx_munmap(t, a0, a1);
        return r;
    }
    case 125: { /* mprotect(addr, len, prot): no enforcement, validate zone */
        if (a0 < USER_MMAP_BASE || a0 + ((a1 + 0xFFFu) & ~0xFFFu) > USER_MMAP_END)
            return -LX_EINVAL;
        return 0;
    }
    case 180: { /* pread64(fd, buf, count, offset) */
        int s = lx_fd_slot((int)a0);
        if (s < 0 || !t->lx_used[s] || t->lx_sock[s]) return -LX_EBADF;
        if (!a1 || (int)a2 < 0) return -LX_EFAULT;
        char *fbuf = e3_fr_buf[t->tid];
        int n = fs_read_at(t->lx_path[s], fbuf, (int)a3, (int)a2);
        if (n < 0) return -LX_EIO;
        if (n > 0 && copy_to_user(t, (void *)a1, fbuf, (uint32_t)n) != 0)
            return -LX_EFAULT;
        return n;
    }
    case 118: case 119: case 267:  /* fsync / fdatasync: no-op */
        return 0;
    case 85:   /* readlink: no symlinks on FAT */
        return -LX_EINVAL;
    case 39: case 296: /* mkdir / mkdirat: config dir ("/bin/.links") — report OK */
        return 0;
    case 15: case 306: /* chmod / fchmodat: no-op */
        return 0;
    case 243: { /* set_thread_area(struct user_desc *): entry_number/base/limit/flags.
                  * Register the TLS block; the GS descriptor base is rewritten
                  * now (runtime call) and again on the next context switch. */
        if (!a0) return -LX_EFAULT;
        uint32_t d[4];
        if (copy_from_user(t, d, (const void *)a0, 16) != 0) return -LX_EFAULT;
        ser_write("[lx] set_thread_area ptr="); ser_hex("", a0);
        ser_hex(" ent=", d[0]); ser_hex(" base=", d[1]);
        ser_hex(" lim=", d[2]); ser_hex(" flg=", d[3]); ser_write("\n");
        /* Linux i386 reserves GDT entries 6..8 for TLS (GDT_ENTRY_TLS_MIN=6);
         * musl/glibc build the selector as (entry_number<<3)|3 and load it
         * into %gs themselves.  CatOS puts SEL_TLS (0x33 == entry 6) at
         * GDT[6], so report entry 6.  (Returning 3 made musl load 0x1b =
         * CatOS ring3 code segment, base 0 -> %gs:0 fault cr2=0.) */
        if (d[0] == 0xFFFFFFFFu) d[0] = 6;
        if (d[0] != 6) return -LX_EINVAL;
        t->tls_va = d[1];
        gdt_tls_set_base(d[1]);
        if (copy_to_user(t, (void *)a0, d, 16) != 0) return -LX_EFAULT;
        return 0;
    }
    case 258: { /* set_tid_address(addr) */
        t->lx_tid_clear = a0;
        return t->tid;
    }
    case 311:  /* set_robust_list: no-op */
        return 0;
    case 174: { /* rt_sigaction(sig, act, oldact, setsize): no-op */
        return 0;
    }
    case 175:  /* rt_sigprocmask(how, set, oldset, setsize): no-op */
        return 0;
    case 75: case 191: { /* getrlimit / ugetrlimit(resource, struct rlimit*) */
        uint64_t c, m;
        lx_rlimit_pair((int)a0, &c, &m);
        uint32_t rl[2];
        rl[0] = (c > LX_RLIM_INFINITY) ? LX_RLIM_INFINITY : (uint32_t)c;
        rl[1] = (m > LX_RLIM_INFINITY) ? LX_RLIM_INFINITY : (uint32_t)m;
        if (copy_to_user(t, (void *)a1, rl, 8) != 0) return -LX_EFAULT;
        return 0;
    }
    case 340: { /* prlimit64(pid, resource, new_rlim, old_rlim) */
        if (a3) {
            uint64_t c, m, rl[2];
            lx_rlimit_pair((int)a1, &c, &m);
            rl[0] = c; rl[1] = m;
            if (copy_to_user(t, (void *)a3, rl, 16) != 0) return -LX_EFAULT;
        }
        return 0;
    }
    case 54:   /* ioctl(fd, cmd, arg) */
        return -LX_ENOTTY;
    case 55: case 221:  /* fcntl / fcntl64: minimal no-op */
        return 0;
    case 168: { /* poll(fds, nfds, timeout) */
        int nfds = (int)a1;
        if (nfds < 0 || nfds > 16) return -LX_EINVAL;
        /* Drain pending NIC RX before evaluating readiness: otherwise incoming
         * frames sit in the e1000 ring and never reach tcp.rcv_buf while the
         * caller blocks in poll.  net_poll() keeps its <=4-frame RX throttle. */
        if (net_up()) net_poll();
        uint32_t ready = 0;
        for (int i = 0; i < nfds; i++) {
            uint32_t e = a0 + (uint32_t)i * 8u;
            uint32_t fd = 0; uint16_t ev = 0;
            if (copy_from_user(t, &fd, (void *)e, 4) != 0) return -LX_EFAULT;
            if (copy_from_user(t, &ev, (void *)(e + 4u), 2) != 0) return -LX_EFAULT;
            int s = lx_fd_slot((int)fd);
            uint16_t rev = 0;
            if (s >= 0 && t->lx_used[s]) {
                int srd, swr;
                lx_slot_ready(t, s, &srd, &swr);
                if (swr && (ev & 4)) rev |= 4;          /* POLLOUT */
                if (srd && (ev & 1)) rev |= 1;         /* POLLIN  */
            }
            if (copy_to_user(t, (void *)(e + 6u), &rev, 2) != 0) return -LX_EFAULT;
            if (rev) ready++;
        }
        return (int)ready;
    }
    case 142: case 82: { /* _newselect / select: n, rfds, wfds, efds, timeout */
        int n = (int)a0;
        uint32_t ready = 0;
#if CATOS_RX_TRACE
        {
            uint32_t r0 = 0, w0 = 0;
            if (a1) copy_from_user(t, &r0, (const void *)a1, 4);
            if (a2) copy_from_user(t, &w0, (const void *)a2, 4);
            ser_write("[rx] select n="); ser_hex("", (uint32_t)n);
            ser_hex(" r=", r0); ser_hex(" w=", w0); ser_write("\n");
        }
#endif
        /* Drain pending NIC RX before evaluating readiness (same pacing as
         * the poll case; net_poll() keeps its <=4-frame RX throttle). */
        if (net_up()) net_poll();
        for (int s = 0; s < LX_FD_SLOTS; s++) {
            int fd = LX_FD_BASE + s;
            if (fd >= n) break;
            int srd, swr;
            lx_slot_ready(t, s, &srd, &swr);
            uint32_t bit = 1u << (fd % 32);
            if (a1) {
                uint32_t waddr = a1 + (uint32_t)(fd / 32) * 4u;
                uint32_t w = 0;
                if (copy_from_user(t, &w, (void *)waddr, 4) == 0 && (w & bit)) {
                    if (srd) ready++;
                    else { w &= ~bit; copy_to_user(t, (void *)waddr, &w, 4); }
                }
            }
            if (a2) {
                uint32_t waddr = a2 + (uint32_t)(fd / 32) * 4u;
                uint32_t w = 0;
                if (copy_from_user(t, &w, (void *)waddr, 4) == 0 && (w & bit)) {
                    if (swr) ready++;
                    else { w &= ~bit; copy_to_user(t, (void *)waddr, &w, 4); }
                }
            }
        }
#if CATOS_RX_TRACE
        {
            uint32_t r0 = 0, w0 = 0;
            if (a1) copy_from_user(t, &r0, (const void *)a1, 4);
            if (a2) copy_from_user(t, &w0, (const void *)a2, 4);
            ser_write("[rx] select -> ready="); ser_hex("", ready);
            ser_hex(" r=", r0); ser_hex(" w=", w0); ser_write("\n");
        }
#endif
        return (int)ready;
    }
    case 240: { /* futex(addr, op, val, ...): single-threaded no-op */
        return 0;
    }
    case 359: { /* socket(domain, type, prot) */
        return lx_socket(t);
    }
    case 360: { /* socketpair(domain, type, protocol, sv[2]) */
        return lx_socketpair_new(t, a3);
    }
    case 364:  /* accept4(fd, addr, len, flags) */
        return -LX_ENOSYS;
    case 370:  /* sendmsg(fd, msg, flags) */
        return lx_sendmsg(t, (int)a0, a1);
    case 372:  /* recvmsg(fd, msg, flags) */
        return lx_recvmsg(t, (int)a0, a1);
    case 361:  /* bind */
    case 363:  /* listen */
    case 367:  /* getsockname */
    case 368:  /* getpeername */
    case 373:  /* shutdown */
    case 366:  /* setsockopt */
        return 0;
    case 365:  /* getsockopt(fd, level, optname, optval, optlen) */
        return lx_getsockopt(t, a3, a4);
    case 362: { /* connect(fd, sockaddr, addrlen) */
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "connect", (int)a0);
#endif
        return lx_connect(t, (int)a0, a1);
    }
    case 369: { /* sendto(fd, buf, len, flags, dest, addrlen) */
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "sendto", (int)a0);
#endif
        return lx_sendto(t, (int)a0, a1, (int)a2);
    }
    case 371: { /* recvfrom(fd, buf, len, flags, src, addrlen) */
#if CATOS_RX_TRACE
        lx_rx_trace_fd(t, "recvfrom", (int)a0);
#endif
        return lx_recvfrom(t, (int)a0, a1, (int)a2);
    }
    case 102: { /* socketcall(call, args_ptr) */
        uint32_t call = a0;
        if (!a1) return -LX_EFAULT;
        uint32_t av[6];
        if (copy_from_user(t, av, (const void *)a1, 24) != 0) return -LX_EFAULT;
#if CATOS_RX_TRACE
        ser_write("[rx] socketcall call="); ser_hex("", call);
        ser_hex(" v0=", av[0]); ser_hex(" v1=", av[1]); ser_hex(" v2=", av[2]); ser_write("\n");
#endif
        switch (call) {
        case 1:  /* socket(domain, type, prot) */
            return lx_socket(t);
        case 3:  /* connect(fd, addr, len) */
#if CATOS_RX_TRACE
            lx_rx_trace_fd(t, "sc-connect", (int)av[0]);
#endif
            return lx_connect(t, (int)av[0], av[1]);
        case 9:  /* send(fd, buf, len, flags) */
        case 11: /* sendto(fd, buf, len, flags, dest, len) */
#if CATOS_RX_TRACE
            lx_rx_trace_fd(t, "sc-send", (int)av[0]);
#endif
            return lx_sendto(t, (int)av[0], av[1], (int)av[2]);
        case 10: /* recv(fd, buf, len, flags) */
        case 12: /* recvfrom(fd, buf, len, flags, src, len) */
#if CATOS_RX_TRACE
            lx_rx_trace_fd(t, "sc-recv", (int)av[0]);
#endif
            return lx_recvfrom(t, (int)av[0], av[1], (int)av[2]);
        case 2:  /* bind */
        case 4:  /* listen */
        case 6:  /* getsockname */
        case 7:  /* getpeername */
        case 13: /* shutdown */
        case 14: /* setsockopt */
            return 0;
        case 15: /* getsockopt(fd, level, optname, optval, optlen) */
            return lx_getsockopt(t, av[3], av[4]);
        case 5:  /* accept */
            return -LX_ENOSYS;
        case 8:  /* socketpair(domain, type, protocol, sv[2]) */
            return lx_socketpair_new(t, av[3]);
        default:
            return -LX_ENOSYS;
        }
    }
    case 45: { /* brk(addr): simple bump inside the per-task heap VMA */
        uint32_t want = a0;
        if (want == 0) return (int)t->heap_end;
        if (want < USER_HEAP_BASE ||
            want > USER_HEAP_BASE + USER_HEAP_MAX) return (int)t->heap_end;
        if (heap_vma_init(t) != 0) return (int)t->heap_end;
        if (want > t->heap_end) {
            if (heap_ensure_range(t, t->heap_end, want - t->heap_end) != 0)
                return (int)t->heap_end;
        }
        t->heap_end = want;
        return (int)want;
    }
    default:
        return -LX_ENOSYS;
    }
}

void isr_syscall(int_frame_t *f) {
    uint32_t nr = f->eax;
    uint32_t a1 = f->ebx, a2 = f->ecx, a3 = f->edx, a4 = f->esi, a5 = f->edi;
    task_t *t = cur_task;
    if (t->abi_linux) {
        int lret = linux_syscall_dispatch(t, f);
        /* L3 breadcrumb: persistent serial record of every Linux ABI syscall
         * and its return (replaces the 80x25 vga capture for per-call evidence). */
        ser_write("[lx] nr="); ser_hex("", nr);
        ser_write(" ret="); ser_hex("", (uint32_t)lret); ser_write("\n");
        f->eax = (uint32_t)lret;
        return;
    }
    /* v2.12: a syscall runs on the caller's CR3.  Mirror the VBE LFB's
     * supervisor-only PDEs into it so con_write()/gfx_* drawing from a
     * ring3 context does not #PF (see paging.c).  Cheap no-op otherwise. */
    if (!t->ring0 && t->space.dir) paging_sync_lfb_dir(t->space.dir);
    int uid = t->uid;
    int gid = t->gid;
    uint32_t caps = t->caps;
    /* capability gates for the privileged syscall families (v2.13) */
    int net_ok  = (uid == UID_ROOT) || (caps & CAP_NET);
    int aud_ok  = (uid == UID_ROOT) || (caps & CAP_AUDIO);
    uint32_t ret = (uint32_t)-8;               /* ENOSYS */
    /* v2.5 fix: a fresh trap means our execution context now lives in the
     * frame on this kernel stack.  The spawn-time/first-entry frame and any
     * stale ISR frame pointer are no longer valid for a later frame-resume;
     * rescheduling from now on goes through the cooperative path or a new
     * preempt frame captured below. */
    t->resume_frame = 0;
    g_in_syscall++;
#if CATOS_SPAWN_TRACE
    ser_write("[SYSC] tid="); ser_hex("", t->tid); ser_hex(" nr=", nr); ser_write("\n");
#endif
#ifdef CATOS_BENCH
    uint64_t _s0 = perf_now();        /* spawn axis: per-syscall accounting  */
    uint64_t _sc_ent = perf_now();    /* light axis: dispatcher entry stamp  */
#endif

    switch (nr) {
    case SYS_WRITE: {
        /* v2.9: no 512-byte cap any more.  Read the user string in 256 B
         * chunks (64 KiB total cap).  #86: each chunk now goes through
         * copy_from_user(); no user pointer is dereferenced in ring0.
         * Keep the UTF-8 decoder alive between non-final chunks so a
         * hanzi split across a chunk boundary still renders correctly.
         * E3: the staging buffer is per-task; the pipe-full path sleeps
         * and switches tasks, so a shared static would be clobbered. */
        char *b = e3_wr_buf[t->tid];
        const char *s = (const char *)a1;
        uint32_t total = 0;
        int done = 0, err = 0;
        /* Issue #86: never dereference a user pointer from ring0.  Take a
         * kernel snapshot through copy_from_user(), which validates and
         * faults in the exact span.  Read at most to the end of the current
         * page: a NUL-terminated string may end exactly at a page boundary,
         * and reading past it would demand a page the caller never mapped. */
        while (total < SYS_WRITE_MAX && !done) {
            int i = 0;
#ifdef CATOS_BENCH
            uint64_t _w0 = perf_now();
#endif
            while (i < SYS_WRITE_CHUNK) {
                uint32_t a = (uint32_t)s + total + i;
                uint32_t n = 4096u - (a & 0xFFFu);
                uint32_t want = (uint32_t)(SYS_WRITE_CHUNK - i);
                if (n > want) n = want;
                if (copy_from_user(t, b + i, (const void *)a, n) != 0) {
                    err = -3; break;
                }
                int k = 0;
                while (k < (int)n) {
                    if (!b[i + k]) { done = 1; break; }
                    k++;
                }
                i += k;
                if (done) break;
            }
#ifdef CATOS_BENCH
            uint64_t _w1 = perf_now(); g_sp.wr_copy += _w1 - _w0;
#endif
            if (err || !i) break;
            /* v2.5 redirection: pipe target first, then file, else console */
            if (t->out_pipe >= 0) {
                pipe_t *pp = pipe_by_handle(t->out_pipe);
                if (!pp) { err = -1; break; }
                int wrote = 0;
                while (wrote < i) {
                    if (!pp->open_r) { err = -1; break; }
                    int free = PIPE_BUF - 1 - pp->len;
                    if (free <= 0) { pipe_wait_writer(pp); continue; }
                    int n = i - wrote; if (n > free) n = free;
                    for (int k = 0; k < n; k++) {
                        pp->buf[pp->tail] = b[wrote + k];
                        pp->tail = (uint16_t)((pp->tail + 1) % PIPE_BUF);
                    }
                    pp->len = (uint16_t)(pp->len + n);
                    wrote += n;
                    pipe_wake_reader(pp);
                }
                if (err) break;
            } else if (t->out_file[0]) {
                if (fs_perm_check(t->out_file, uid, gid, PERM_WRITE) != 0) {
                    err = -13; break;
                }
                /* first chunk honours truncate/append, later ones append */
                int mode = (t->out_append || total) ? 1 : 0;
                int r = fs_write_raw_mode(t->out_file, b,
                                          (uint32_t)i, mode);
                if (r != 0) { err = r; break; }
            } else {
                /* #59: a background job must not paint over the shell; its
                 * console output goes into the per-task ring instead. */
                if (t->bg_mode) task_log_append(t, b, (uint32_t)i);
                else            vga_write_n(b, i, done);
            }
#ifdef CATOS_BENCH
            g_sp.wr_paint += perf_now() - _w1;
#endif
            total += (uint32_t)i;
        }
        /* Hit the cap without a NUL: close any dangling UTF-8 sequence
         * instead of leaking decoder state into the next task's write. */
        if (!done) vga_write_n(b, 0, 1);
        ret = err ? (uint32_t)err : (uint32_t)total;
        break;
    }
    case SYS_PUTC:
        /* #59: single-char output from a background job is captured too */
        if (t->bg_mode) { char c = (char)a1; task_log_append(t, &c, 1); }
        else            vga_putc((char)a1);
        ret = 0; break;
    case SYS_CLS:
        /* a background job must never wipe the foreground console */
        if (!t->bg_mode) vga_clear();
        ret = 0; break;
    case SYS_READLINE: {
        char *b = e3_rl_buf[t->tid];
        char *ub = (char *)a1; int max = (int)a2;
        if (max <= 0) { ret = (uint32_t)-3; break; }
        if (max > 255) max = 255;
        /* Issue #78: validate the exact span we are going to write, not a
         * single byte, and copy through the task's page tables. */
        if (validate_uaddr(t, (uint32_t)ub, (uint32_t)max) != 0) { ret = (uint32_t)-3; break; }
        if (t->in_pipe >= 0) {
            /* v2.5: read one line from the pipe instead of the keyboard */
            pipe_t *pp = pipe_by_handle(t->in_pipe);
            if (!pp) { ret = (uint32_t)-1; break; }
            int bi = 0;
            for (;;) {
                while (pp->len == 0) {
                    if (!pp->open_w) break;          /* writer closed = EOF */
                    pipe_wait_reader(pp);
                }
                if (pp->len == 0) break;
                char c = pp->buf[pp->head];
                pp->head = (uint16_t)((pp->head + 1) % PIPE_BUF);
                pp->len = (uint16_t)(pp->len - 1);
                pipe_wake_writer(pp);
                b[bi++] = c;
                if (c == '\n' || bi >= max - 1) break;
            }
            b[bi] = 0;
            if (copy_to_user(t, ub, b, (uint32_t)bi + 1) != 0) {
                ret = (uint32_t)-3; break;
            }
            ret = 1;
            break;
        }
        while (!console_try_own()) kb_block();
        kb_readline(b, max);
        console_release();
        {
            int i = 0;
            for (;; i++) { char c = b[i]; if (i >= max - 1) c = 0; b[i] = c; if (!c) break; }
            if (copy_to_user(t, ub, b, (uint32_t)i + 1) != 0) {
                ret = (uint32_t)-3; break;
            }
        }
        ret = 1;
        break;
    }
    case SYS_TIME_STR: {
        char tmp[24];
        ce_time_str_fill(tmp);
        if (copy_to_user(t, (char *)a1, tmp, 20) != 0) { ret = (uint32_t)-3; break; }
        ret = 0; break;
    }
    case SYS_FS_READY: ret = fs_fs_ready(); break;
    case SYS_LS: {
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        if (fs_perm_check(p, uid, gid, PERM_READ) != 0) { ret = (uint32_t)-13; break; }
        /* snapshot the whole listing into this task's buffer */
        struct ls_fill lf; lf.ents = ls_buf[t->tid]; lf.n = 0;
        if (fs_foreach(p, ls_fill_cb, &lf) != 0) { ret = (uint32_t)-1; break; }
        t->ls_step = 0;
        t->ls_count = lf.n;             /* entry count for LS_NEXT */
        ret = 0;                           /* handle 0 (one ls at a time) */
        break;
    }
    case SYS_TOUCH: ret = (uint32_t)sys_touch_uid((const char *)a1, uid, gid); break;
    case SYS_MKDIR: ret = (uint32_t)sys_mkdir_uid((const char *)a1, uid, gid); break;
    case SYS_CAT: {
        char p[FS_PATH_MAX];
        static char b[4096];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        int max = (int)a3; if (max > 4096) max = 4096;
        if (max <= 0) { ret = (uint32_t)-3; break; }
        /* Issue #78: fault in the whole possible output span first, then
         * copy through the task's page tables.  Validating one byte and
         * storing n bytes used to kill the kernel on a ring3 buffer whose
         * second page was still not-present. */
        if (validate_uaddr(t, a2, (uint32_t)max) != 0) { ret = (uint32_t)-3; break; }
        if (fs_perm_check(p, uid, gid, PERM_READ) != 0) { ret = (uint32_t)-13; break; }
        int n = fs_read_text(p, b, max);
        if (n > 0 && copy_to_user(t, (char *)a2, b, (uint32_t)n) != 0) {
            ret = (uint32_t)-3; break;
        }
        ret = (uint32_t)n;
        break;
    }
    case SYS_SAVE: ret = (uint32_t)sys_save_uid((const char *)a1, (const char *)a2, a3, uid, gid); break;
    case SYS_ALLOC: ret = (uint32_t)sys_alloc(t, a1); break;
    case SYS_FREE:  sys_free(t, (void *)a1); ret = 0; break;
    case SYS_EXIT:  task_exit_current((int)a1);
    case SYS_PRINT_INT: wdec((int)a1); ret = 0; break;
    case SYS_PRINT_HEX: whex(a1); ret = 0; break;
    case SYS_SET_FG: con_set_fg((uint8_t)a1); ret = 0; break;
    case SYS_DELAY: task_sleep_ticks(a1 / 10 + 1); ret = 0; break;
    /* Issue #78: a NUL-terminated user string has no declared length, so
     * validating only its first byte leaves every later page unmapped.
     * u2k_str() validates byte by byte and reads through the task's page
     * tables; the string syscalls now operate on a kernel snapshot. */
    case SYS_ATOI: {
        char tmp[64];
        if (u2k_str(tmp, (const char *)a1, (int)sizeof(tmp)) != 0) { ret = 0; break; }
        int v = 0, neg = 0, i = 0;
        while (tmp[i] == ' ' || tmp[i] == '\t') i++;
        if (tmp[i] == '-') { neg = 1; i++; } else if (tmp[i] == '+') i++;
        while (tmp[i] >= '0' && tmp[i] <= '9') { v = v * 10 + (tmp[i] - '0'); i++; }
        ret = (uint32_t)(neg ? -v : v);
        break;
    }
    case SYS_STRLEN: {
        static char tmp[4097];
        if (u2k_str(tmp, (const char *)a1, (int)sizeof(tmp)) != 0) { ret = 0; break; }
        uint32_t n = 0; while (tmp[n] && n < 4096) n++;
        ret = n; break;
    }
    case SYS_STRCMP: {
        static char sa[4097], sb[4097];
        if (u2k_str(sa, (const char *)a1, (int)sizeof(sa)) != 0 ||
            u2k_str(sb, (const char *)a2, (int)sizeof(sb)) != 0) {
            ret = (uint32_t)-3; break;
        }
        uint32_t i = 0;
        while (sa[i] && sa[i] == sb[i] && i < 4096) i++;
        ret = (uint32_t)((unsigned char)sa[i] - (unsigned char)sb[i]);
        break;
    }
    case SYS_STRCPY: {
        char tmp[257];
        if (u2k_str(tmp, (const char *)a2, (int)sizeof(tmp)) != 0) { ret = (uint32_t)-3; break; }
        uint32_t i = 0; while (tmp[i] && i < 256) i++;
        if (copy_to_user(t, (char *)a1, tmp, i + 1) != 0) { ret = (uint32_t)-3; break; }
        ret = i;
        break;
    }
    case SYS_GETCH: {
        /* 阻塞等待键盘事件（不要求控制台所有权）；
           task_block 已让出 CPU，被键盘 IRQ 唤醒后直接重查队列。
           FIX(2026-10-27): 原代码 task_block 后 if(need_resched) reschedule()
           会把刚唤醒的任务又切走（need_resched 是键盘 ISR 设置的），
           在无抢占路径消费时导致 CE getch 永远读不到键。 */
        while (kb_peek() == 0) {
            kb_block();
        }
        int k = kb_getkey();
        /* v2.52: Ctrl-Z (0x1A) suspends the foreground job, mirroring the
         * tty-generated SIGTSTP.  Background jobs keep the raw byte.  The
         * ^Z itself is discarded: after SIGCONT the job loops back to
         * waiting for a real key instead of returning ENOSYS. */
        for (;;) {
            if (k != 26 || t->bg_mode) break;
            task_signal(t->tid, SIGTSTP);
            while (t->state == T_STOPPED) task_block(T_STOPPED);
            while (kb_peek() == 0) task_block(T_WAIT_KB);
            k = kb_getkey();
        }
        ret = (uint32_t)k;
        break;
    }
    case SYS_POLLKEY: {
        /* SAK 安全模式占用输入：CE 事件轮询双保险过滤，按键不下发给应用。 */
        if (gui_sak_active()) {
            ser_write("GUI:sak deny_app pid="); sd_dec((int)t->tid); ser_write("\n");
            ret = (uint32_t)-1;
            break;
        }
        /* v2.14: strictly non-blocking key read for games/animations.
         * kb_getkey_timed(0) decodes any pending scancodes and returns
         * -1 the moment the queue runs dry; with 0 ticks it can never
         * reach task_sleep_ticks(), so the call never yields the CPU. */
        ret = (uint32_t)kb_getkey_timed(0);
        break;
    }
    case SYS_GOTOXY: {
        /* #60: position the console cursor so a TUI can repaint one line
         * instead of cls()+redraw (dirty-region update, no flicker). */
        int x = (int)a1, y = (int)a2;
        int mc = con_info(CON_INFO_COLS), mr = con_info(CON_INFO_ROWS);
        if (mc <= 0 || mr <= 0) { ret = (uint32_t)CON_ENODEV; break; }
        if (x < 0 || y < 0 || x >= mc || y >= mr) { ret = (uint32_t)CON_EINVAL; break; }
        con_set_cursor((uint8_t)x, (uint8_t)y);
        ret = 0;
        break;
    }
    case SYS_MOUSE_X:
    case SYS_MOUSE_Y:
    case SYS_MOUSE_BUTTONS: {
        /* P1 (v2.69): snapshots of the live PS/2 pointer for user-mode
         * desktop event loops.  No framebuffer pointer is exposed; the CE
         * desk.ce reads these each poll tick and does its own hit-testing. */
        int mx = 0, my = 0; uint8_t btn = 0;
        mouse_get_state(&mx, &my, &btn);
        if (nr == SYS_MOUSE_X)          ret = (uint32_t)mx;
        else if (nr == SYS_MOUSE_Y)     ret = (uint32_t)my;
        else                            ret = (uint32_t)btn;
        break;
    }
    case SYS_FILE_EXISTS: {
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = 0; break; }
        uint32_t c, s;
        ret = fs_resolve_file(p, &c, &s) == 0 ? 1 : 0;
        break;
    }
    case SYS_FSIZE: {
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-1; break; }
        uint32_t c, s;
        if (fs_resolve_file(p, &c, &s) != 0) { ret = (uint32_t)-1; break; }
        ret = s;
        break;
    }
    case SYS_NET_INIT:
        if (!net_ok) { ret = (uint32_t)-13; break; }   /* CAP_NET */
        ret = net_init() < 0 ? (uint32_t)-1 : 0; break;
    case SYS_NET_UP:
        if (!net_ok) { ret = (uint32_t)-13; break; }
        ret = net_up(); break;
    case SYS_HTTP_GET: {
        if (!net_ok) { ret = (uint32_t)-13; break; }
        char url[160];
        static char b[8192];
        if (u2k_str(url, (const char *)a1, sizeof(url)) != 0) { ret = (uint32_t)-1; break; }
        int max = (int)a3; if (max > 8192) max = 8192;
        if (max <= 0) { ret = (uint32_t)-1; break; }
        /* Issue #78: fault in the whole output span, then copy via page
         * tables -- the response can be up to 8 KiB (two pages). */
        if (validate_uaddr(t, a2, (uint32_t)max) != 0) { ret = (uint32_t)-1; break; }
        int n = net_http_get(url, b, max);
        if (n > 0 && copy_to_user(t, (char *)a2, b, (uint32_t)n) != 0) {
            ret = (uint32_t)-1; break;
        }
        ret = (uint32_t)n;
        break;
    }
    case SYS_NET_DNS: {
        if (!net_ok) { ret = (uint32_t)-13; break; }
        char host[128];
        if (u2k_str(host, (const char *)a1, sizeof(host)) != 0) { ret = (uint32_t)-1; break; }
        uint8_t ip[4];
        if (net_dns_lookup(host, ip) != 0) { ret = (uint32_t)-1; break; }
        char o[16]; int oi = 0;
        for (int i = 0; i < 4; i++) {
            int d = ip[i]; char tb[4]; int ti = 0;
            if (d == 0) tb[ti++] = '0';
            while (d) { tb[ti++] = (char)('0' + d % 10); d /= 10; }
            while (ti) o[oi++] = tb[--ti];
            if (i < 3) o[oi++] = '.';
        }
        o[oi] = 0;
        /* Issue #78: build in kernel memory, then copy via page tables. */
        if (copy_to_user(t, (char *)a2, o, (uint32_t)oi + 1) != 0) {
            ret = (uint32_t)-1; break;
        }
        ret = 0;
        break;
    }
    case SYS_NET_UDP_SEND: {
        if (!net_ok) { ret = (uint32_t)-13; break; }
        char ip[128];
        static char b[1400];
        if (u2k_str(ip, (const char *)a1, sizeof(ip)) != 0) { ret = (uint32_t)-1; break; }
        if ((int)a4 <= 0 || (int)a4 > 1400) { ret = (uint32_t)-1; break; }
        /* Issue #78: the payload can cross a page; copy_from_user()
         * validates and faults in its full 1400-byte span. */
        if (copy_from_user(t, b, (const void *)a3, a4) != 0) {
            ret = (uint32_t)-1; break;
        }
        ret = (uint32_t)net_udp_send(ip, (uint16_t)a2, (const uint8_t *)b, a4);
        break;
    }
    case SYS_NET_UDP_RECV: {
        if (!net_ok) { ret = (uint32_t)-13; break; }
        /* blocking receive with ~2 s timeout; polls the NIC while waiting
         * (also fixes the old "udp: no reply" bug - the RX path never
         * polled the card) */
        char *ipb = e3_ur_ip[t->tid]; char *b = e3_ur_buf[t->tid];
        int max = (int)a4; if (max > 2048) max = 2048;
        /* Issue #78: the payload spans up to 2048 bytes; validate and
         * fault in that whole span before the kernel writes anything. */
        if (max <= 0 || validate_uaddr(t, a3, (uint32_t)max) != 0) {
            ret = (uint32_t)-1; break;
        }
        int port = 0;
        uint32_t deadline = timer_ticks + 200;
        for (;;) {
            if (net_up()) net_poll();
            int n = net_udp_recv(ipb, &port, (uint8_t *)b, max);
            if (n > 0) {
                char ips[24];
                int i;
                if (copy_to_user(t, (char *)a3, b, (uint32_t)n) != 0) {
                    ret = (uint32_t)-1; break;
                }
                for (i = 0; i < 23 && ipb[i]; i++) ips[i] = ipb[i];
                ips[i] = 0;
                /* ip / port are optional outputs: a caller passing 0 (or an
                 * unmapped pointer) still gets the payload, as before. */
                if (a1) (void)copy_to_user(t, (char *)a1, ips, (uint32_t)i + 1);
                if (a2) (void)copy_to_user(t, (char *)a2, &port, 4);
                ret = (uint32_t)n;
                break;
            }
            if ((int32_t)(timer_ticks - deadline) >= 0 || !tasks_on) { ret = 0; break; }
            task_sleep_ticks(1);
        }
        break;
    }
    case SYS_NET_PING: {
        if (!net_ok) { ret = (uint32_t)-13; break; }
        char ip[128];
        if (u2k_str(ip, (const char *)a1, sizeof(ip)) != 0) { ret = (uint32_t)-1; break; }
        ret = (uint32_t)net_ping(ip);
        break;
    }
    case SYS_NET_IP: {
        if (!net_ok) { ret = (uint32_t)-13; break; }
        char o[16];
        int oi = 0;
        for (int i = 0; i < 4; i++) {
            int d = net_our_ip[i]; char tb[4]; int ti = 0;
            if (d == 0) tb[ti++] = '0';
            while (d) { tb[ti++] = (char)('0' + d % 10); d /= 10; }
            while (ti) o[oi++] = tb[--ti];
            if (i < 3) o[oi++] = '.';
        }
        o[oi] = 0;
        /* Issue #78: build in kernel memory, copy via page tables. */
        if (copy_to_user(t, (char *)a1, o, (uint32_t)oi + 1) != 0) { ret = 0; break; }
        ret = 0;
        break;
    }
    case SYS_GETUID: ret = (uint32_t)uid; break;
    case SYS_GETTID: ret = (uint32_t)t->tid; break;
    case SYS_KILL:  ret = (uint32_t)task_kill((int)a1, uid); break;
    case SYS_YIELD: task_yield(); ret = 0; break;
    case SYS_HW_NUM:
        ret = (uint32_t)hw_num((int)a1);
        break;
    case SYS_HW_STR: {
        static char hb[4096];
        int max = (int)a3;
        if (max <= 0) { ret = (uint32_t)-1; break; }
        if (max > 4096) max = 4096;
        /* Issue #78: hw_str() writes up to `max` bytes into its buffer.
         * Run it on a kernel buffer, then copy the NUL-terminated result
         * through the task's page tables. */
        int n = hw_str((int)a1, hb, max);
        if (n < 0) { ret = (uint32_t)-1; break; }
        if (copy_to_user(t, (char *)a2, hb, (uint32_t)n + 1) != 0) {
            ret = (uint32_t)-1; break;
        }
        ret = (uint32_t)n;
        break;
    }
    case SYS_LS_NEXT: {                    /* LS_NEXT(handle): one entry */
        int h = (int)a1;
        if (h != 0) { ret = (uint32_t)-1; break; }
        int idx = t->ls_step;
        if (idx >= t->ls_count) { ret = 0; break; }   /* done */
        ls_ent_t *ent = &ls_buf[t->tid][idx];
        t->ls_step = idx + 1;
        k2u_copy(&t->space, VS_LS_NAME, ent->name, 24);
        k2u_copy(&t->space, VS_LS_SIZE, &ent->size, 4);
        f->edx = ent->isdir ? 1 : 0;
        ret = 1;
        break;
    }
    /* ---- v2.5: big files (offset read / mode write / delete) ---- */
    case SYS_FILE_READ: {
        char p[FS_PATH_MAX];
        char *fbuf = e3_fr_buf[t->tid];
#ifdef CATOS_BENCH
        uint64_t _fp0 = perf_now();
#endif
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        int max = (int)a3; if (max > 16384) max = 16384; if (max <= 0) { ret = (uint32_t)-3; break; }
        int off = (int)a4; if (off < 0) off = 0;
        /* Issue #78: this is the syscall that originally killed the kernel.
         * A 16 KiB read spans five lazily-mapped heap pages; validate the
         * full span, then copy through the task's page tables. */
        if (validate_uaddr(t, a2, (uint32_t)max) != 0) { ret = (uint32_t)-3; break; }
        if (fs_perm_check(p, uid, gid, PERM_READ) != 0) { ret = (uint32_t)-13; break; }
#ifdef CATOS_BENCH
        perf_fr_pre += perf_now() - _fp0;
#endif
        int n = fs_read_at(p, fbuf, off, max);
        if (n < 0) { ret = (uint32_t)-1; break; }
#ifdef CATOS_BENCH
        uint64_t _fc0 = perf_now();
#endif
        if (n > 0 && copy_to_user(t, (char *)a2, fbuf, (uint32_t)n) != 0) {
            ret = (uint32_t)-3; break;
        }
#ifdef CATOS_BENCH
        perf_fr_copyout += perf_now() - _fc0;
#endif
        ret = (uint32_t)n;
        break;
    }
    case SYS_FILE_WRITE: {
        char p[FS_PATH_MAX];
        int size = (int)a3, mode = (int)a4;
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        if (size < 0 || size > 16384) { ret = (uint32_t)-3; break; }
        if (mode != 0 && mode != 1) { ret = (uint32_t)-3; break; }
        if (fs_perm_check(p, uid, gid, PERM_WRITE) != 0) { ret = (uint32_t)-13; break; }
        /* Issue #86: fs_write_raw_mode() runs on the caller's CR3 and used to
         * receive the raw user pointer.  Snapshot it into a small kernel
         * buffer in chunks; mode 0 truncates on the first call, later
         * chunks append. */
        {
            char *wbuf = e3_fw_buf[t->tid];
            uint32_t off = 0;
            int r;
            if (size == 0) {
                r = fs_write_raw_mode(p, "", 0, mode);
            } else {
                r = 0;
                while (off < (uint32_t)size) {
                    uint32_t n = (uint32_t)size - off;
                    /* wbuf is a POINTER: sizeof(wbuf) == 4 on i386, so the
                     * old bound appended 4 bytes at a time -- a 16 KiB write
                     * became 4096 fs_write_raw_mode() calls, each doing its
                     * own FAT read-modify-write (R15: save_image 失联的另一
                     * 半).  Size the chunk from the per-tid array element. */
                    if (n > sizeof(e3_fw_buf[0])) n = (uint32_t)sizeof(e3_fw_buf[0]);
                    if (copy_from_user(t, wbuf,
                            (const void *)((uint32_t)a2 + off), n) != 0) {
                        r = -3; break;
                    }
                    r = fs_write_raw_mode(p, wbuf, n, off ? 1 : mode);
                    if (r != 0) break;
                    off += n;
                }
            }
            ret = r == 0 ? 0 : (uint32_t)r;
        }
        break;
    }
    case SYS_FILE_DELETE: {
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        if (fs_perm_check(p, uid, gid, PERM_WRITE) != 0) { ret = (uint32_t)-13; break; }
        ret = (uint32_t)fs_delete(p);
        break;
    }
    /* ---- v2.5: pipes ---- */
    case SYS_PIPE_CREATE: {
        int idx = -1;
        for (int i = 0; i < PIPE_MAX; i++) if (!pipes[i].used) { idx = i; break; }
        if (idx < 0) { ret = (uint32_t)-1; break; }
        for (int k = 0; k < (int)sizeof(pipe_t); k++) ((uint8_t *)&pipes[idx])[k] = 0;
        pipes[idx].used = 1;
        pipes[idx].open_w = 1;
        pipes[idx].open_r = 1;
        ret = (uint32_t)(0x100 + idx);
        break;
    }
    case SYS_PIPE_WRITE: {
        pipe_t *pp = pipe_by_handle((int)a1);
        int len = (int)a3;
        if (!pp || len < 0 || len > PIPE_BUF) { ret = (uint32_t)-1; break; }
        if (len == 0) { ret = 0; break; }
        /* E3: snapshot buffer is per-task; the full-pipe loop sleeps and
         * switches tasks, so a shared static would corrupt the writer's bytes. */
        char *pwb = e3_pw_buf[t->tid];
        if (copy_from_user(t, pwb, (const void *)a2, (uint32_t)len) != 0) {
            ret = (uint32_t)-3; break;
        }
        const char *ud = pwb;
        int wrote = 0, perr = 0;
        while (wrote < len) {
            if (!pp->open_r) { perr = -1; break; }       /* reader gone */
            int free = PIPE_BUF - 1 - pp->len;
            if (free <= 0) { pipe_wait_writer(pp); continue; }
            int n = len - wrote; if (n > free) n = free;
            for (int k = 0; k < n; k++) {
                pp->buf[pp->tail] = ud[wrote + k];
                pp->tail = (uint16_t)((pp->tail + 1) % PIPE_BUF);
            }
            pp->len = (uint16_t)(pp->len + n);
            wrote += n;
            pipe_wake_reader(pp);
        }
        ret = perr ? (uint32_t)perr : 0;
        break;
    }
    case SYS_PIPE_READ: {
        pipe_t *pp = pipe_by_handle((int)a1);
        int max = (int)a3;
        if (!pp || max < 0 || max > PIPE_BUF) { ret = (uint32_t)-1; break; }
        char *ub = (char *)a2;
        char *prb = e3_pr_buf[t->tid];
        if (validate_uaddr(t, (uint32_t)ub, (uint32_t)max) != 0) { ret = (uint32_t)-3; break; }
        if (max == 0) { ret = 0; break; }
        int got = 0;
        for (;;) {
            while (pp->len == 0) {
                if (!pp->open_w) goto pipe_rd_done;    /* writer closed = EOF */
                pipe_wait_reader(pp);
            }
            if (got >= max) break;
            prb[got++] = pp->buf[pp->head];
            pp->head = (uint16_t)((pp->head + 1) % PIPE_BUF);
            pp->len = (uint16_t)(pp->len - 1);
            pipe_wake_writer(pp);
            if (pp->len == 0) break;    /* drained what we have: return now */
        }
    pipe_rd_done:
        /* Issue #78: publish the payload through the task's page tables. */
        if (got > 0 && copy_to_user(t, ub, prb, (uint32_t)got) != 0) {
            ret = (uint32_t)-3; break;
        }
        ret = (uint32_t)got;
        break;
    }
    case SYS_PIPE_CLOSE: {
        pipe_t *pp = pipe_by_handle((int)a1);
        if (!pp) { ret = (uint32_t)-1; break; }
        if (t->out_pipe == (int)a1) { pp->open_w = 0; t->out_pipe = -1; }
        else if (t->in_pipe == (int)a1) { pp->open_r = 0; t->in_pipe = -1; }
        else { pp->open_w = 0; pp->open_r = 0; }
        pipe_wake_reader(pp);
        pipe_wake_writer(pp);
        if (!pp->open_w && !pp->open_r) {
            pp->used = 0; pp->len = 0;
            pp->wait_r = 0; pp->wait_w = 0;
        }
        ret = 0;
        break;
    }
    /* ---- v2.5: child processes with exit codes ---- */
    case SYS_SPAWN: {
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        int argc = (int)a2; uint32_t argv_u = (uint32_t)a3;
        if (argc < 0 || argc > CE_ARGC_MAX) { ret = (uint32_t)-3; break; }
        static char *kargv[CE_ARGC_MAX];
        static char kargv_buf[CE_ARGC_MAX][64];
        int bad = 0;
        for (int i = 0; i < argc; i++) {
            /* Issue #78: bound-check without uint32 wraparound, and read
             * the argv pointer array through the task's page tables --
             * uaddr_in_vma() only inspects the VMA list, it does not fault
             * in pages, so a raw load here could halt the kernel. */
            uint32_t off = (uint32_t)i * 4u;
            if (argv_u > USER_ARENA_END - 4u ||
                off > USER_ARENA_END - 4u - argv_u) { bad = 1; break; }
            uint32_t ent = argv_u + off;
            uint32_t aup;
            if (copy_from_user(t, &aup, (const void *)ent, 4) != 0) { bad = 1; break; }
            if (!uaddr_in_vma(t, aup)) { bad = 1; break; }
            if (u2k_str(kargv_buf[i], (const char *)aup, 64) != 0) { bad = 1; break; }
            kargv[i] = kargv_buf[i];
        }
        if (bad) { ret = (uint32_t)-3; break; }
        ret = (uint32_t)task_spawn_ce(p, argc, kargv, uid);
        break;
    }
    case SYS_WAIT: {
        int tid = (int)a1;
        task_t *ch = task_by_tid(tid);
        if (!ch || ch->state == T_UNUSED) { ret = (uint32_t)-1; break; }
        task_wait_child(ch);
        ret = (uint32_t)ch->exit_code;
        break;
    }
    /* ---- posix-1206: minimal fork/exec/waitpid compat (append-only) ---- */
    case SYS_POSIX_FORK:
        ret = (uint32_t)posix_fork(t, f);
        break;
    case SYS_POSIX_EXEC: {
        char p[FS_PATH_MAX];
        if (u2k_str(p, (const char *)a1, sizeof(p)) != 0) { ret = (uint32_t)-3; break; }
        int argc = (int)a2; uint32_t argv_u = (uint32_t)a3;
        if (argc < 0 || argc > CE_ARGC_MAX) { ret = (uint32_t)-3; break; }
        static char *kargv[CE_ARGC_MAX];
        static char kargv_buf[CE_ARGC_MAX][64];
        int bad = 0;
        for (int i = 0; i < argc; i++) {
            uint32_t off = (uint32_t)i * 4u;
            if (argv_u > USER_ARENA_END - 4u ||
                off > USER_ARENA_END - 4u - argv_u) { bad = 1; break; }
            uint32_t ent = argv_u + off;
            uint32_t aup;
            if (copy_from_user(t, &aup, (const void *)ent, 4) != 0) { bad = 1; break; }
            if (!uaddr_in_vma(t, aup)) { bad = 1; break; }
            if (u2k_str(kargv_buf[i], (const char *)aup, 64) != 0) { bad = 1; break; }
            kargv[i] = kargv_buf[i];
        }
        if (bad) { ret = (uint32_t)-3; break; }
        ret = (uint32_t)posix_exec_current(t, p, argc, kargv);
        break;
    }
    case SYS_POSIX_WAITPID:
        ret = (uint32_t)posix_waitpid(t, (int)a1, (uint32_t *)a2, (int)a3);
        break;
    case SYS_BRK: {
        /* brk(new_brk): set the heap break.
         * arg1 = new brk address (0 = query current).
         * Returns old brk on success, (uint32_t)-14 EFAULT on failure.
         * If the new brk is beyond USER_HEAP_BASE+USER_HEAP_MAX,
         * clamps to the cap (old brk returned unchanged). */
        {
            uint32_t old_brk = t->heap_end;
            uint32_t new_brk = a1;
            uint32_t limit = USER_HEAP_BASE + USER_HEAP_MAX;
            if (new_brk == 0) { ret = (uint32_t)old_brk; break; }
            if (new_brk < USER_HEAP_BASE) { ret = (uint32_t)old_brk; break; }
            if (new_brk > limit) new_brk = limit;   /* clamp to hard cap */
            if (new_brk == old_brk) { ret = (uint32_t)old_brk; break; }
            /* Ensure pages are mapped for the expanded region */
            if (new_brk > old_brk) {
                uint32_t p = (old_brk + 0xFFF) & ~0xFFFu;
                while (p < new_brk) {
                    if (!task_page_is_user(&t->space, p)) {
                        uint32_t f = (uint32_t)kzalloc_frame();
                        if (!f) { ret = (uint32_t)-12; break; }   /* ENOMEM */
                        if (task_map_page(&t->space, p, f, 1) != 0) {
                            frame_free(f);
                            ret = (uint32_t)-12; break;
                        }
                    }
                    p += 4096;
                }
                if (ret != (uint32_t)old_brk) break;
            }
            t->heap_end = new_brk;
            ret = (uint32_t)old_brk;
        }
        break;
    }
    /* ---- v2.7 display front-end -------------------------------------
     * The ONLY user-visible display surface is styled text.  No drawing
     * syscall exists here and the framebuffer is never mapped into a
     * ring3 page directory (PDE 0 is supervisor-only). */
    case SYS_DISPLAY_MODE: {
        int mode = (int)a1;
        if (mode == CON_MODE_QUERY) { ret = (uint32_t)con_get_mode(); break; }
        /* v2.81 gate: CE apps may not switch to the 24bpp truecolour mode.
         * Text / legacy 8/16bpp console front-ends stay allowed; only the
         * VBE24 pixel surface is closed to ring3. */
        if (mode == CON_MODE_VBE24) {
            sys_deny("display_mode", t->tid);
            ret = (uint32_t)E_EPERM;
            break;
        }
        int r = con_request_mode(mode, CON_ORIGIN_TASK);
        ret = (r == 0) ? (uint32_t)con_get_mode() : (uint32_t)r;
        break;
    }
    case SYS_DISPLAY_INFO:
        ret = (uint32_t)con_info((int)a1);
        break;
    case SYS_SET_STYLE:
        con_set_style((uint8_t)a1, (uint8_t)a2, (uint8_t)a3);
        ret = 0;
        break;
    /* ---- v2.8 truecolour text + user palette ------------------------ */
    case SYS_SET_STYLE_RGB:
        con_set_style_rgb(a1, a2, (uint8_t)a3);
        ret = 0;
        break;
    case SYS_SET_PALETTE:
        ret = (uint32_t)con_set_palette((uint8_t)a1, a2);
        break;
    case SYS_PALETTE:
        ret = con_palette((uint8_t)a1);
        break;
    case SYS_MMAP: {
        /* mmap(addr, len, prot, flags): anonymous mapping in the
         * extension arena.  addr must be 0 (kernel picks); prot bit0
         * = writable; flags reserved (must be 0).
         * Returns the user address (after an 8 KiB guard page), or
         * -22 EINVAL / -12 ENOMEM. */
        if (a1 != 0 || a2 == 0 || a2 > USER_EXT_SIZE || a4 != 0) {
            ret = (uint32_t)-22; break;
        }
        uint32_t va = vma_mmap_anon(t, a2, (int)(a3 & 1u));
        ret = va ? va : (uint32_t)-12;
        break;
    }
    case SYS_MUNMAP: {
        /* munmap(addr, len): unmap + free pages; the mapping must
         * have come from mmap() (ext arena, guard-aligned). */
        ret = (uint32_t)vma_munmap(t, a1, a2);
        break;
    }
    /* ---- v2.11: SB16 PCM audio ------------------------------------
     * The kernel owns the low-memory ISA DMA buffer; the caller's PCM
     * is copied in with the same VMA-backed validation used by every
     * other user-pointer syscall (copy_from_user -> validate_uaddr), so
     * a ring3 task can never make the kernel read arbitrary physical
     * memory or write outside the DMA window. */
    case SYS_SND_INFO:
        if (!aud_ok) { ret = (uint32_t)-13; break; }   /* CAP_AUDIO */
        ret = (uint32_t)snd_info((int)a1);
        break;
    case SYS_SND_PLAY: {
        if (!aud_ok) { ret = (uint32_t)-13; break; }
        int len = (int)a2;
        if (a1 == 0 || len <= 0 || len > (int)SND_DMA_BUF_SZ) {
            ret = (uint32_t)-22;                       /* EINVAL */
            break;
        }
        if (copy_from_user(t, snd_dma_buffer(), (const void *)a1,
                           (uint32_t)len) != 0) {
            ret = (uint32_t)-14;                       /* EFAULT */
            break;
        }
        ret = (uint32_t)snd_play(snd_dma_buffer(), (uint32_t)len, a3);
        break;
    }
    case SYS_SND_STOP:
        if (!aud_ok) { ret = (uint32_t)-13; break; }
        ret = (uint32_t)snd_stop();
        break;
    case SYS_SND_TONE:
        if (!aud_ok) { ret = (uint32_t)-13; break; }
        ret = (uint32_t)snd_tone(a1, a2);
        break;
    /* ---- v2.84: unified PCM (format + channels packed in a4) --------
     * fmt_ch = fmt | (ch << 8).  The kernel copies the caller's block into
     * the staging buffer (VMA-validated like every other user pointer) and
     * converts it to whatever the detected card needs. */
    case SYS_SND_PLAY_EX: {
        if (!aud_ok) { ret = (uint32_t)-13; break; }
        int fmt = (int)(a4 & 0xFFu);
        int ch  = (int)((a4 >> 8) & 0xFFu);
        int frames = (int)a2;
        if (fmt != 0 && fmt != 1) { ret = (uint32_t)-22; break; }
        if (ch != 1 && ch != 2)   { ret = (uint32_t)-22; break; }
        uint32_t bytes = (uint32_t)frames *
                         (uint32_t)(fmt ? 2 : 1) * (uint32_t)ch;
        if (a1 == 0 || frames <= 0 || bytes > SND_DMA_BUF_SZ) {
            ret = (uint32_t)-22; break;
        }
        if (copy_from_user(t, snd_dma_buffer(), (const void *)a1,
                           bytes) != 0) {
            ret = (uint32_t)-14; break;
        }
        ret = (uint32_t)snd_play_ex(snd_dma_buffer(), (uint32_t)frames,
                                    a3, (int)a4);
        break;
    }
    case SYS_SND_CAPS:
        if (!aud_ok) { ret = (uint32_t)-13; break; }
        ret = snd_caps();
        break;
    case SYS_SND_VOLUME:
        if (!aud_ok) { ret = (uint32_t)-13; break; }
        ret = (uint32_t)snd_volume((int)a1);
        break;
    case SYS_CLOCK_MS:
        /* v2.96 G3: monotonic uptime-ms since boot; no args, no audit gate. */
        ret = uptime_ms();
        break;
    /* ---- v2.12: 24bpp truecolour drawing ----------------------------
     * The framebuffer is never mapped into a ring3 page directory.  Both
     * the descriptor and (for blit) every pixel row come in through
     * copy_from_user(), which validates the WHOLE user range page by page
     * before the kernel writes VRAM.  A ring3 task therefore cannot make
     * the kernel read arbitrary physical memory or scribble outside the
     * 800x600 surface (issue #78's lesson, applied to the new surface). */
    /* v2.81 gate: the 24bpp truecolour drawing trio is closed to CE apps.
     * The only legal pixel exit is the isolated canvas channel (slots
     * 69..71).  Kernel-internal decode/blit paths do not enter here. */
    case SYS_GFX_INFO:
        sys_deny("gfx_info", t->tid);
        ret = (uint32_t)E_EPERM;
        break;
    case SYS_GFX_RECT:
        sys_deny("gfx_rect", t->tid);
        ret = (uint32_t)E_EPERM;
        break;
    case SYS_GFX_BLIT:
        sys_deny("gfx_blit", t->tid);
        ret = (uint32_t)E_EPERM;
        break;

    /* ---- v2.81: isolated canvas channel ---------------------------- */
    case SYS_CV_CREATE: {
        ce_canvas_t out;
        if (a3 == 0) { ret = (uint32_t)E_PIX_FIELD; break; }
        if (copy_from_user(t, &out, (const void *)a3, sizeof(out)) != 0) {
            ret = (uint32_t)E_CANVAS_BADH; break;
        }
        int rc = cvchan_create(t, (int)a1, (int)a2, &out);
        if (rc == 0 && copy_to_user(t, (void *)a3, &out, sizeof(out)) != 0) {
            cvchan_destroy(t, out.res);
            ret = (uint32_t)E_CANVAS_BADH; break;
        }
        ret = (uint32_t)rc;
        break;
    }
    case SYS_CV_PRESENT: {
        cv_present_t r;
        if (a1 == 0 ||
            copy_from_user(t, &r, (const void *)a1, sizeof(r)) != 0) {
            ret = (uint32_t)E_PIX_FIELD; break;
        }
        ret = (uint32_t)cvchan_present(t, &r);
        break;
    }
    case SYS_CV_DESTROY:
        ret = (uint32_t)cvchan_destroy(t, (int)a1);
        break;

    /* ---- P3: CE 声明式 ABI（槽 72..76） -------------------------- */
    case SYS_DECL_COMMIT: {
        const void *recs = (const void *)a1;
        int n = (int)a2;
        const char *strings = (const char *)a3;
        int slen = (int)a4;
        ret = (uint32_t)decl_commit(t, recs, n, strings, slen);
        break;
    }
    case SYS_DECL_EVENT_POLL: {
        ce_blk_event_t ev;
        if (a1 == 0) { ret = (uint32_t)E_DECL_BADREC; break; }
        if (copy_from_user(t, &ev, (const void *)a1, sizeof(ev)) != 0) {
            ret = (uint32_t)E_DECL_BADREC; break;
        }
        int rc = decl_event_poll(t, &ev, (int)a2);
        if (rc > 0 && copy_to_user(t, (void *)a1, &ev, sizeof(ev)) != 0)
            rc = E_DECL_BADREC;
        ret = (uint32_t)rc;
        break;
    }
    case SYS_DECL_IMAGE_LOAD: {
        char path[FS_NAME_MAX];
        if (a1 == 0 || copy_from_user(t, path, (const void *)a1,
                                      FS_NAME_MAX - 1) != 0) {
            ret = (uint32_t)E_DECL_BADREC; break;
        }
        path[FS_NAME_MAX - 1] = 0;
        ret = (uint32_t)decl_image_load(t, path);
        break;
    }
    case SYS_DECL_IMAGE_FREE:
        ret = (uint32_t)decl_image_free(t, (int)a1);
        break;
    case SYS_DECL_TEXT_WIDTH: {
        char buf[256];
        if (a1 == 0) { ret = 0; break; }
        if (copy_from_user(t, buf, (const void *)a1, sizeof(buf) - 1) != 0) {
            ret = (uint32_t)E_DECL_BADREC; break;
        }
        buf[sizeof(buf) - 1] = 0;
        ret = (uint32_t)decl_text_width(buf);
        break;
    }

    /* ---- cap2: decl channel v2（槽 77..79，口径同旧 P3 槽） ------ */
    case SYS_DECL_CAPS:
        ret = (uint32_t)decl_caps();
        break;
    case SYS_DECL_COMMIT2: {
        const void *recs = (const void *)a1;
        int n = (int)a2;
        const char *strings = (const char *)a3;
        int slen = (int)a4;
        uint32_t rec_size = a5;
        ret = (uint32_t)decl_commit2(t, recs, n, strings, slen, rec_size);
        break;
    }
    case SYS_DECL_EVENT_POLL2: {
        ce_blk_event2_t ev;
        if (a1 == 0) { ret = (uint32_t)E_DECL_BADREC; break; }
        if (copy_from_user(t, &ev, (const void *)a1, sizeof(ev)) != 0) {
            ret = (uint32_t)E_DECL_BADREC; break;
        }
        int rc = decl_event_poll2(t, &ev, (int)a2);
        if (rc > 0 && copy_to_user(t, (void *)a1, &ev, sizeof(ev)) != 0)
            rc = E_DECL_BADREC;
        ret = (uint32_t)rc;
        break;
    }
    /* ---- Stage 2B: file-backed mapping via the fd table + page cache -- */
    case SYS_FILE_MMAP: {
        uint32_t va = 0;
        int r = fcache_mmap(t, (int)a1, a2, (int)a3, &va);
        ret = r == 0 ? va : (uint32_t)r;
        break;
    }
    case SYS_MPROTECT:
        ret = (uint32_t)fcache_mprotect(t, a1, a2, (int)a3);
        break;
    case SYS_MUNMAP_SHARED:
        ret = (uint32_t)fcache_munmap(t, a1, a2);
        break;
    /* ---- Stage 2A: CSO1 fixed-base shared object --------------------- */
    case SYS_DLOPEN: {
        char path[FS_NAME_MAX];
        if (a1 == 0 || copy_from_user(t, path, (const void *)a1,
                                       FS_NAME_MAX - 1) != 0) {
            ret = (uint32_t)-14; break;
        }
        path[FS_NAME_MAX - 1] = 0;
        ret = (uint32_t)dl_open(t, path);
        break;
    }
    case SYS_DLSYM: {
        char nm[128];
        if (a2 == 0 || copy_from_user(t, nm, (const void *)a2,
                                      sizeof(nm) - 1) != 0) {
            ret = 0; break;
        }
        nm[sizeof(nm) - 1] = 0;
        ret = (uint32_t)dl_sym(t, (int)a1, nm);
        break;
    }
    case SYS_DLCLOSE:
        ret = (uint32_t)dl_close(t, (int)a1);
        break;
    /* ---- Stage 3A-3: user threads (shared address space) -------------- */
    case SYS_THREAD_CREATE:
        ret = (uint32_t)thread_create(t, a1, a2);
        break;
    case SYS_THREAD_EXIT:
        thread_exit_current((int)a1);          /* noreturn */
        ret = 0;
        break;
    case SYS_THREAD_JOIN:
        ret = (uint32_t)thread_join(t, (int)a1);
        break;
    case SYS_THREAD_DETACH:
        ret = (uint32_t)thread_detach((int)a1);
        break;
    /* ---- Stage 2B: CE fd handle table -------------------------------- */
    case SYS_FD_OPEN: {
        char p[FS_PATH_MAX];
        if (a1 == 0 || copy_from_user(t, p, (const void *)a1,
                                       FS_PATH_MAX - 1) != 0) {
            ret = (uint32_t)-14; break;
        }
        p[FS_PATH_MAX - 1] = 0;
        ret = (uint32_t)fd_open(t, p, (int)a2);
        break;
    }
    case SYS_FD_CLOSE:
        ret = (uint32_t)fd_close(t, (int)a1);
        break;
    case SYS_FD_READ:
        ret = (uint32_t)fd_read(t, (int)a1, (void *)a2, (int)a3);
        break;
    case SYS_FD_WRITE:
        ret = (uint32_t)fd_write(t, (int)a1, (const void *)a2, (int)a3);
        break;
    case SYS_FD_LSEEK:
        ret = (uint32_t)fd_lseek(t, (int)a1, (int)a2, (int)a3);
        break;
    case SYS_FCACHE_STAT:
        if (a1 == 0) ret = fcache_stat_pages();
        else if (a1 == 1) ret = fcache_stat_hits();
        else ret = (uint32_t)fcache_refcnt_at(a2);
        break;
    case SYS_THREAD_SWITCHES:
        ret = t->switches;
        break;
    case SYS_SETLOCALE: {
        char nm[24];
        if (u2k_str(nm, (const char *)a2, sizeof(nm)) != 0) { ret = (uint32_t)-3; break; }
        ret = (uint32_t)locale_set((int)a1, nm);
        break;
    }
    case SYS_LOCALE_QUERY: {
        char tmp[32];
        int rc = locale_query((int)a1, (int)a2, tmp, sizeof(tmp));
        if (rc != 0) { ret = (uint32_t)rc; break; }
        if (copy_to_user(t, (char *)a3, tmp, sizeof(tmp)) != 0)
            { ret = (uint32_t)-3; break; }
        ret = 0; break;
    }
    case SYS_LOCALE_CTYPE:
        ret = (uint32_t)locale_ctype((int)a1);
        break;
    default: ret = (uint32_t)-8; break;
    }
#ifdef CATOS_BENCH
    if (!t->ring0 && nr < 64) g_sp.sys[nr] += perf_now() - _s0;
#endif

#ifdef CATOS_BENCH
    /* light axis: kernel handler segment, entry -> just before return.
     * Only the three probed nr are bucketed; every other syscall is ignored. */
    if (perf_sc_collect) {
        int _k = -1;
        if (nr == 34u) _k = 0;            /* SYS_GETTID  */
        else if (nr == 0u) _k = 1;        /* SYS_WRITE   */
        else if (nr == 39u) _k = 2;       /* SYS_FILE_READ */
        if (_k >= 0) {
            perf_sc_kern[_k] += perf_now() - _sc_ent;
            perf_sc_count[_k]++;
        }
    }
#endif

    f->eax = ret;
    g_in_syscall--;
    (void)a5;
    /* cooperative preemption point: a long syscall gives up the CPU here
     * if the timer asked for a resched and someone else can take it */
    if (need_resched && tasks_on && !cur_task->ring0 && cur_task != &idle_task_v)
        preempt_at_syscall_exit(f);
}

/* ---- per-task stats for `top` -------------------------------------------- */

/* Count the pages a task ACTUALLY has mapped.
 *
 * Issue #74: the v2.10 implementation added (v->end - v->start) >> 12 for
 * every VMA, i.e. the whole reserved span.  Since heap_vma_init() creates
 * a 512 KiB VMA that is backed lazily one page at a time by
 * heap_ensure_range(), every ring3 task that ever called api->alloc()
 * was reported as owning 128 extra pages that were never allocated; the
 * 128 KiB stack VMA is likewise only touched near the top.  `top`'s PAGES
 * column was therefore a reserved-address-space figure mislabelled as
 * resident memory.
 *
 * Walk each VMA page by page and ask the task's OWN page tables whether
 * the PTE is present.  task_virt_to_phys() reads t->space.pt / pt2
 * directly (kernel identity map), so it stays correct even when another
 * task's page directory is currently loaded in CR3 -- the flaw the old
 * raw-PT scan had. */
static uint32_t task_pages_of(task_t *t) {
    if (!t->space.pt) return 0;
    uint32_t n = 0;
    for (const vma_t *v = t->vm; v; v = v->next) {
        if (v->kind == VMA_VSYSCALL) continue;  /* syscall page not counted */
        uint32_t a   = v->start & ~0xFFFu;
        uint32_t end = (v->end + 0xFFFu) & ~0xFFFu;
        for (; a < end; a += 4096u)
            if (task_virt_to_phys(&t->space, a)) n++;
    }
    return n;
}

uint32_t task_idle_ticks(void) { return idle_ticks_v; }

int task_stat(int slot, int *tid, uint32_t *cpu_ticks, uint32_t *pages,
              int *state, int *uid, int *ring, char *name, int namelen) {
    if (slot < 0 || slot >= MAX_TASKS) return 0;
    task_t *t = &tasks[slot];
    if (t->state == T_UNUSED) return 0;
    if (tid) *tid = t->tid;
    if (cpu_ticks) *cpu_ticks = t->cpu_ticks;
    if (pages) *pages = task_pages_of(t);
    if (state) *state = t->state;
    if (uid) *uid = t->uid;
    if (ring) *ring = t->ring0 ? 0 : 3;
    if (name && namelen > 0) {
        int i;
        for (i = 0; t->name[i] && i < namelen - 1; i++) name[i] = t->name[i];
        name[i] = 0;
    }
    return 1;
}

/* ---- spawn ---------------------------------------------------------------- */

/* ---- ELF32 loader (v2.10) ---------------------------------------------
 * Loads a static ELF32 i386 image into the extension arena (PDE 9).
 * Only ET_DYN (PIE) is truly supported: the whole image is slid by an
 * ASLR offset of 0..15 pages above USER_EXT_BASE.  ET_EXEC is accepted
 * but treated as PIE too (fine for position-independent code, which is
 * all our toolchain can produce anyway -- MinGW ld has no elf_i386).
 * Syscalls: no __ce_api slot is written; ELF programs call the fixed
 * vsyscall table directly (CATOS_VS_TABLE in ce_abi.h). */

#define ELF_MAX_PHDR 16
#define ELF_MAX_FILE (USER_EXT_SIZE / 2)     /* 2 MiB sanity cap */

typedef struct {
    uint8_t  e_ident[16];
    uint16_t e_type, e_machine;
    uint32_t e_version, e_entry, e_phoff, e_shoff, e_flags;
    uint16_t e_ehsize, e_phentsize, e_phnum, e_shentsize, e_shnum, e_shstrndx;
} elf32_ehdr_t;

typedef struct {
    uint32_t p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align;
} elf32_phdr_t;

typedef struct {
    uint32_t sh_name, sh_type, sh_flags, sh_addr, sh_offset, sh_size,
             sh_link, sh_info, sh_addralign, sh_entsize;
} elf32_shdr_t;

typedef struct {
    uint32_t st_name, st_value, st_size;
    uint8_t  st_info, st_other;
    uint16_t st_shndx;
} elf32_sym_t;

#define ELF_SHT_REL    9u
#define ELF_SHT_DYNSYM 11u

#define ELF_PT_LOAD 1u
#define ELF_ET_EXEC 2u
#define ELF_ET_DYN  3u
#define ELF_EM_386  3u

/* read an arbitrary byte range of a FAT file into a kernel buffer */
static int fat_pread(uint32_t clus0, uint32_t fsize, uint32_t off, uint32_t len,
                     uint8_t *dst) {
    static uint8_t fb[FAT_CLUSTER_SZ_MAX];   /* ring0 only, never re-entrant */
    uint32_t csz = fat_cluster_size();
    if (off + len > fsize) return -1;
    uint32_t cluster_off = (off / csz) * csz;   /* byte offset of that chain node */
    uint32_t c = clus0;
    for (uint32_t skip = off / csz; skip; skip--) {
        uint32_t n = fat_get(c);
        if (n < 2 || n >= 0x0FFFFFF0) return -1;
        c = n;
    }
    uint32_t done = 0;
    while (done < len) {
        if (fat_read_cluster(c, fb) != 0) return -1;
        uint32_t in_off = (off + done) - cluster_off;
        uint32_t n = csz - in_off; if (n > len - done) n = len - done;
        for (uint32_t i = 0; i < n; i++) dst[done + i] = fb[in_off + i];
        done += n;
        cluster_off += csz;
        uint32_t nx = fat_get(c);
        if (done < len && (nx < 2 || nx >= 0x0FFFFFF0)) return -1;
        c = nx;
    }
    return 0;
}

/* Apply ELF dynamic relocations (.rel.dyn / .rel.plt) through the shared
 * relocation engine (block ①).  Images without a dynamic section (the current
 * prelinked CE/ELF samples) take the early no-op return.  Unsupported reloc
 * types are rejected by dl_reloc_apply rather than skipped. */
static int elf_apply_relocs(task_t *t, uint32_t clus0, uint32_t fsize,
                            uint32_t base, const elf32_ehdr_t *eh,
                            const elf32_phdr_t *ph, int nph) {
    if (!eh->e_shoff || eh->e_shnum == 0 || eh->e_shnum > 32) return 0;
    uint32_t shb = (uint32_t)eh->e_shnum * sizeof(elf32_shdr_t);
    if ((uint64_t)eh->e_shoff + shb > fsize) return 0;   /* no usable sections */

    elf32_shdr_t sh[32];
    if (fat_pread(clus0, fsize, eh->e_shoff, shb, (uint8_t *)sh) != 0) return -4;

    uint32_t bound = 0;
    for (int i = 0; i < nph; i++)
        if (ph[i].p_type == ELF_PT_LOAD) {
            uint32_t e = base + ph[i].p_vaddr + ph[i].p_memsz;
            if (e > bound) bound = e;
        }
    bound -= base;

    int dynsym = -1;
    for (int i = 0; i < eh->e_shnum; i++)
        if (sh[i].sh_type == ELF_SHT_DYNSYM) { dynsym = i; break; }

    static elf32_sym_t dynsym_buf[128];
    const elf32_sym_t *syms = 0;
    uint32_t sym_cnt = 0;
    if (dynsym >= 0) {
        if (sh[dynsym].sh_size > sizeof(dynsym_buf)) return -5;
        sym_cnt = sh[dynsym].sh_size / sizeof(elf32_sym_t);
        if (fat_pread(clus0, fsize, sh[dynsym].sh_offset,
                      sh[dynsym].sh_size, (uint8_t *)dynsym_buf) != 0) return -4;
        syms = dynsym_buf;
    }

    /* Link-time image base: ET_EXEC carries absolute vaddrs (min page),
     * ET_DYN is position-independent (base 0).  Used to slide IFUNC resolver
     * addresses exactly the same way RELATIVE fixups slide symbol values. */
    uint32_t link_base = 0;
    if (eh->e_type == ELF_ET_EXEC) {
        uint32_t min_va = 0xFFFFFFFFu;
        for (int i = 0; i < nph; i++)
            if (ph[i].p_type == ELF_PT_LOAD && ph[i].p_vaddr < min_va)
                min_va = ph[i].p_vaddr;
        if (min_va != 0xFFFFFFFFu) link_base = min_va & ~0xFFFu;
    }

    /* R_386_IRELATIVE(42): collect (slot, resolver link VA) pairs first; the
     * resolver callbacks run after every ordinary fixup is in place.
     * Relocations are streamed in REL_CHUNK batches: a static i386 static-PIE
     * (e.g. musl Links) carries ~16k R_386_RELATIVE slots, far past the old
     * 128-entry fixed buffer, so we read and apply one batch at a time instead
     * of holding the whole table.  The 65536-entry cap is a sanity guard backed
     * by the ELF file-size range check above, not a workload limit. */
    #define IREL_MAX 64
    #define REL_CHUNK 128
    static uint32_t relbuf[2 * REL_CHUNK];
    uint32_t irel_slot[IREL_MAX], irel_res[IREL_MAX];
    int irel_n = 0;

    for (int i = 0; i < eh->e_shnum; i++) {
        if (sh[i].sh_type != ELF_SHT_REL) continue;
        uint32_t entsz = sh[i].sh_entsize ? sh[i].sh_entsize : 8;
        if (entsz != 8) continue;
        uint32_t n = sh[i].sh_size / 8;
        if (n == 0 || n > 65536u) return -5;
        if ((uint64_t)sh[i].sh_offset + (uint64_t)n * 8u > fsize) return -5;
        uint32_t consumed = 0;
        while (consumed < n) {
            uint32_t m = n - consumed;
            if (m > REL_CHUNK) m = REL_CHUNK;
            if (fat_pread(clus0, fsize, sh[i].sh_offset + consumed * 8u,
                          m * 8u, (uint8_t *)relbuf) != 0) return -4;
            for (uint32_t k = 0; k < m; k++) {
                uint32_t r_off  = relbuf[2 * k];
                uint32_t r_info = relbuf[2 * k + 1];
                uint32_t type = r_info & 0xFFu;
                uint32_t sym  = r_info >> 8;
                uint32_t symval = 0;
                if (sym && syms && sym < sym_cnt)
                    symval = base + syms[sym].st_value;
                int32_t addend = 0;
                /* REL (not RELA): R_386_32 and R_386_RELATIVE carry their
                 * addend in the pre-relocation slot, read before patching. */
                if (type == 1 || type == R_386_RELATIVE) {
                    uint32_t pa = task_virt_to_phys(&t->space, base + r_off);
                    if (!pa) return -5;
                    addend = (int32_t) * (uint32_t *)pa;
                }
                if (type == R_386_IRELATIVE) {
                    uint32_t pa = task_virt_to_phys(&t->space, base + r_off);
                    if (!pa) return -5;
                    if (irel_n >= IREL_MAX) return -5;
                    irel_slot[irel_n]  = base + r_off;
                    irel_res[irel_n++] = * (uint32_t *)pa;   /* resolver link VA */
                    continue;
                }
                if (dl_reloc_apply(&t->space, base, bound, r_off, type,
                                   symval, addend) != DL_OK)
                    return -8;
            }
            consumed += m;
        }
    }

    /* IFUNC resolution: call each resolver `void *resolver(void)` in the task
     * address space and store the selected implementation back in the GOT slot.
     * The kernel already invokes in-image init_array functions this way
     * (dl_call_array); resolvers read CPU feature bits and return a default
     * implementation.  Out-of-span resolvers are rejected, never branched to. */
    typedef void *(*ifunc_res_t)(void);
    ser_write("[ELF] IREL count="); ser_hex("", (uint32_t)irel_n);
    ser_write(" base="); ser_hex("", base);
    ser_write(" link_base="); ser_hex("", link_base); ser_write("\n");
    for (int i = 0; i < irel_n; i++) {
        /* The slot holds the resolver's absolute link-time VA.  Validate in
         * link-vaddr offset terms (base wraps for ET_EXEC, so a raw VA range
         * compare against `base` would reject every resolver); the runtime VA
         * uses the same base+absolute conversion the PT_LOAD mapping applies. */
        uint32_t off = irel_res[i] - link_base;
        if (off >= bound) {
            ser_write("[ELF] IRELATIVE resolver out of span\n");
            return -8;
        }
        uint32_t res_va = base + irel_res[i];
        uint32_t pa = task_virt_to_phys(&t->space, irel_slot[i]);
        if (!pa) return -5;
        ser_write("[ELF] irel "); ser_hex("", (uint32_t)i);
        ser_write(" res="); ser_hex("", res_va); ser_write("\n");
        void *sel = ((ifunc_res_t)res_va)();
        ser_write("[ELF]   sel="); ser_hex("", (uint32_t)sel); ser_write("\n");
        /* The resolver returns the chosen implementation's link-time VA;
         * relocate it by the same load bias before storing into the GOT. */
        * (uint32_t *)pa = (uint32_t)sel + base;
    }
    return 0;
}

static int spawn_load_elf(task_t *t, uint32_t clus0, uint32_t fsize,
                          uint32_t *entry_out) {
    elf32_ehdr_t eh;
    if (fsize < sizeof(elf32_ehdr_t) || fsize > ELF_MAX_FILE) return -5;
    if (fat_pread(clus0, fsize, 0, sizeof(eh), (uint8_t *)&eh) != 0) return -4;
    if (eh.e_ident[0] != 0x7F || eh.e_ident[1] != 'E' ||
        eh.e_ident[2] != 'L'  || eh.e_ident[3] != 'F') return -5;
    if (eh.e_ident[4] != 1 /* ELFCLASS32 */ || eh.e_ident[5] != 1 /* LE */)
        return -5;
    if (eh.e_type != ELF_ET_DYN && eh.e_type != ELF_ET_EXEC) return -5;
    if (eh.e_machine != ELF_EM_386) return -5;
    if (eh.e_phnum == 0 || eh.e_phnum > ELF_MAX_PHDR) return -5;
    if ((uint64_t)eh.e_phoff + (uint64_t)eh.e_phnum * sizeof(elf32_phdr_t) > fsize)
        return -5;

    elf32_phdr_t ph[ELF_MAX_PHDR];
    if (fat_pread(clus0, fsize, eh.e_phoff,
                  (uint32_t)eh.e_phnum * sizeof(elf32_phdr_t), (uint8_t *)ph) != 0)
        return -4;

    /* Loading model:
     *   ET_DYN (PIE): rebase into the extension arena (PDE 9) with a small
     *     ASLR slide of 0..15 pages above USER_EXT_BASE.
     *   ET_EXEC (static non-PIE): the image carries absolute link-time
     *     vaddrs (typical i386 at 0x08048000) baked into immediates and GOT
     *     slots; sliding it would leave those absolute references dangling.
     *     Map every PT_LOAD directly at its p_vaddr inside the dedicated
     *     link-base zone (PDE 512/513, 0x08000000..0x08800000).  The PT for
     *     this zone is installed lazily here; the rest of the model (ET_DYN
     *     rebase) is untouched. */
    int is_exec = (eh.e_type == ELF_ET_EXEC);
    uint32_t base, zone_lo, zone_hi;
    if (is_exec) {
        base    = 0;
        zone_lo = USER_EXEC_BASE;
        zone_hi = USER_EXEC_END;
        if (task_space_ensure_pt4(&t->space) != 0) {
            ser_write("[ELF] ensure_pt4 OOM\n"); return -12;
        }
        ser_write("[ELF] exec link-base zone ok\n");
    } else {
        base    = USER_EXT_BASE +
                  ((timer_ticks * 2654435761u) >> 24) % 16u * 4096u;
        zone_lo = USER_EXT_BASE;
        zone_hi = USER_EXT_END;
    }

    /* Record SysV auxv values for the initial stack (AT_PHDR/PHENT/PHNUM/ENTRY).
     * AT_PHDR resolves through the first PT_LOAD: its file offset maps to
     * p_vaddr + (e_phoff - p_offset). */
    t->lx_phdr_va = base + eh.e_phoff;
    for (int i = 0; i < eh.e_phnum; i++) {
        if (ph[i].p_type != ELF_PT_LOAD) continue;
        t->lx_phdr_va = base + ph[i].p_vaddr + (eh.e_phoff - ph[i].p_offset);
        break;
    }
    t->lx_entry   = base + eh.e_entry;
    t->lx_phnum   = eh.e_phnum;
    t->lx_phent   = eh.e_phentsize;

    /* collect + merge page ranges of all PT_LOAD segments (segments may
     * share a page), then map each merged range once */
    struct { uint32_t start, end; int w; } rg[ELF_MAX_PHDR];
    int nrg = 0;
    for (int i = 0; i < eh.e_phnum; i++) {
        if (ph[i].p_type != ELF_PT_LOAD) continue;
        if (ph[i].p_memsz < ph[i].p_filesz) return -5;
        if (ph[i].p_offset + ph[i].p_filesz > fsize) return -5;
        uint32_t s = (base + ph[i].p_vaddr) & ~0xFFFu;
        uint32_t e = (base + ph[i].p_vaddr + ph[i].p_memsz + 0xFFFu) & ~0xFFFu;
        if (s < zone_lo || e > zone_hi) return -5;   /* stay inside the chosen zone */
        int w = (ph[i].p_flags & 2) ? 1 : 0;                    /* PF_W */
        int merged = 0;
        for (int j = 0; j < nrg; j++) {
            if (s <= rg[j].end && e >= rg[j].start) {
                if (s < rg[j].start) rg[j].start = s;
                if (e > rg[j].end)   rg[j].end   = e;
                rg[j].w |= w;
                merged = 1; break;
            }
        }
        if (!merged && nrg < ELF_MAX_PHDR) {
            rg[nrg].start = s; rg[nrg].end = e; rg[nrg].w = w; nrg++;
        } else if (!merged) return -5;
    }
    if (nrg == 0) return -5;

    for (int i = 0; i < nrg; i++) {
        for (uint32_t p = rg[i].start; p < rg[i].end; p += 4096) {
            uint32_t f = (uint32_t)kzalloc_frame();
            if (!f) { ser_write("[ELF] frame OOM\n"); return -12; }
            if (task_map_page(&t->space, p, f, rg[i].w) != 0) {
                ser_write("[ELF] map fail va="); ser_hex("", p); ser_write("\n");
                frame_free(f);
                return -12;
            }
        }
        vma_t *v = vma_new(rg[i].start, rg[i].end, VMA_IMAGE, rg[i].w);
        if (!v) { ser_write("[ELF] vma OOM\n"); return -12; }
        t->vm = vma_insert(t->vm, v);
    }

    /* copy file bytes (bss pages stay zeroed by kzalloc_frame) */
    for (int i = 0; i < eh.e_phnum; i++) {
        if (ph[i].p_type != ELF_PT_LOAD || ph[i].p_filesz == 0) continue;
        static uint8_t fb2[FAT_CLUSTER_SZ_MAX];
        uint32_t remaining = ph[i].p_filesz, off = ph[i].p_offset;
        uint32_t va = base + ph[i].p_vaddr;
        while (remaining) {
            uint32_t n = remaining > sizeof(fb2) ? sizeof(fb2) : remaining;
            if (fat_pread(clus0, fsize, off, n, fb2) != 0) return -4;
            k2u_copy(&t->space, va, fb2, n);
            va += n; off += n; remaining -= n;
        }
    }

    /* PT_TLS (type 7): private static TLS block, tdata copied from the mapped
     * image, tbss zeroed.  Exposed to ring3 via the GS TLS descriptor; the
     * base is applied on the next context switch (tls_apply).  Only the
     * program's static TLS area is modeled, not glibc's control-block overlay. */
    for (int i = 0; i < eh.e_phnum; i++) {
        if (ph[i].p_type != 7) continue;
        uint32_t tsz = (ph[i].p_memsz + 0xFFFu) & ~0xFFFu;
        uint32_t tls = vma_mmap_anon(t, tsz, 1);
        if (!tls) return -12;
        uint32_t tpl = base + ph[i].p_vaddr;
        if (ph[i].p_filesz) {
            uint32_t pa = task_virt_to_phys(&t->space, tpl);
            if (!pa) return -5;
            k2u_copy(&t->space, tls, (const uint8_t *)pa, ph[i].p_filesz);
        }
        if (ph[i].p_memsz > ph[i].p_filesz) {
            static uint8_t zb[4096];
            uint32_t zoff = ph[i].p_filesz;
            while (zoff < ph[i].p_memsz) {
                uint32_t n = ph[i].p_memsz - zoff;
                if (n > sizeof(zb)) n = sizeof(zb);
                k2u_copy(&t->space, tls + zoff, zb, n);
                zoff += n;
            }
        }
        t->tls_va = tls;
        break;
    }

    /* Apply any dynamic relocations through the shared engine (block ①). */
    int rel = elf_apply_relocs(t, clus0, fsize, base, &eh, ph, eh.e_phnum);
    if (rel != 0) return rel;

    uint32_t entry = base + eh.e_entry;
    int ok = 0;
    for (int i = 0; i < nrg; i++)
        if (entry >= rg[i].start && entry < rg[i].end) ok = 1;
    if (!ok) return -5;
    *entry_out = entry;
    /* Both ET_EXEC and ET_DYN Linux ELF images run the i386 SysV Linux ABI
     * (int 0x80 dispatch); abi_linux gates the auxv stack frame below. */
    t->abi_linux = 1;
    for (int i = 0; i < LX_FD_SLOTS; i++) {
        t->lx_used[i] = 0; t->lx_off[i] = 0; t->lx_wr[i] = 0;
        t->lx_sock[i] = 0; t->lx_path[i][0] = 0;
    }
    t->lx_tid_clear = 0;
    /* Keep lx_phdr_va/lx_entry/lx_phnum/lx_phent: the Linux auxv frame is
     * assembled after this loader returns and reads them. */
    return 0;
}

/* ---- PE32 loader (P1) ---------------------------------------------------
 * Loads a minimal PE32 i386 image into the per-task user arena.  Import
 * and export directories are ignored on purpose: CatOS has no dynamic
 * linking, so only self-contained freestanding PEs are accepted.
 *
 * Supported subset (anything else returns -5, never crashes):
 *   - IMAGE_FILE_MACHINE_I386 (0x14c), PE32 optional-header magic 0x10b
 *     (PE32+ / x86-64 / ARM are rejected)
 *   - not a DLL (IMAGE_FILE_DLL bit clear), non-high ImageBase
 *     (< 0x80000000); the whole image fits
 *     [USER_IMAGE_BASE, USER_EXT_END)
 *   - sections mapped at load_base+RVA; raw data copied in, the
 *     VirtualSize tails stay zeroed (kzalloc_frame)
 *   - Base Relocation directory (DataDirectory[5]) is parsed: HIGHLOW(3)
 *     and DIR64(10) slots are adjusted by (load_base - ImageBase).  A
 *     preferred base outside the arena slides to the legacy image slot
 *     below the heap; malformed reloc blocks/entries return -5.
 *
 * Error codes mirror spawn_load_elf: -5 bad/unsupported image,
 * -4 disk read error, -12 out of memory, -3 file too large.
 */
#define PE_MAX_SECTIONS 16
#define PE_MAX_FILE     (USER_EXT_SIZE / 2)     /* 2 MiB sanity cap */

typedef struct {
    uint16_t e_magic;            /* 0x5A4D "MZ" */
    uint16_t e_cblp, e_cp, e_crlc, e_cparhdr, e_minalloc, e_maxalloc;
    uint16_t e_ss, e_sp, e_csum, e_ip, e_cs, e_lfarlc, e_ovno;
    uint16_t e_res[4], e_oemid, e_oeminfo;
    uint16_t e_res2[10];
    uint32_t e_lfanew;
} pe_dos_t;

typedef struct {
    uint16_t Machine;
    uint16_t NumberOfSections;
    uint32_t TimeDateStamp;
    uint32_t PointerToSymbolTable;
    uint32_t NumberOfSymbols;
    uint16_t SizeOfOptionalHeader;
    uint16_t Characteristics;
} pe_coff_t;

typedef struct {
    char     Name[8];
    uint32_t VirtualSize;
    uint32_t VirtualAddress;
    uint32_t SizeOfRawData;
    uint32_t PointerToRawData;
    uint32_t PointerToRelocations;
    uint32_t PointerToLinenumbers;
    uint16_t NumberOfRelocations;
    uint16_t NumberOfLinenumbers;
    uint32_t Characteristics;
} pe_section_t;

#define PE_MACHINE_I386   0x14cu
#define PE_OPT_MAGIC_32   0x10bu
#define PE_CHAR_DLL       0x2000u
#define PE_CHAR_WRITE     0x80000000u
#define PE_HIGH_BASE      0x80000000u

/* Base relocation types (Base Relocation directory, DataDirectory[5]).
 * ABSOLUTE(0) is a padding entry and must be skipped; HIGHLOW(3) fixes a
 * 32-bit absolute address; DIR64(10) fixes a 64-bit one (accepted for
 * completeness on PE32 images; the high word must stay zero). */
#define PE_REL_BASED_ABSOLUTE 0u
#define PE_REL_BASED_HIGHLOW  3u
#define PE_REL_BASED_DIR64    10u
#define PE_MAX_RELOC_ENTRIES  4096u
#define PE_OPT_DIR_RELOC      5u

static uint32_t pe_rd32(const uint8_t *p);

/* Walk the .reloc blocks already copied into the mapped image and adjust
 * every absolute slot by `delta = load_base - preferred ImageBase`.
 * Malformed blocks/entries (size overrun, entry count overrun, RVA outside
 * the image, unsupported type) return -5 instead of touching ring3 memory
 * blindly.  Mirrors the ELF engine's reject-don't-skip policy. */
static int pe_apply_relocs(task_t *t, uint32_t load_base, uint32_t size_image,
                           uint32_t rel_rva, uint32_t rel_size, int32_t delta) {
    if (rel_rva == 0 && rel_size == 0) return 0;
    if (rel_size < 8 || rel_rva >= size_image) return -5;
    if ((uint64_t)rel_rva + rel_size > size_image) return -5;

    uint32_t cur = rel_rva;
    uint32_t end = rel_rva + rel_size;
    while (cur < end) {
        if (cur + 8 > end) return -5;
        uint32_t pa = task_virt_to_phys(&t->space, load_base + cur);
        if (!pa) return -5;
        const uint8_t *blk = (const uint8_t *)pa;
        uint32_t blk_rva  = pe_rd32(blk);
        uint32_t blk_size = pe_rd32(blk + 4);
        if (blk_size < 8 || (blk_size & 1u)) return -5;
        if ((uint64_t)cur + blk_size > end) return -5;
        if (blk_rva >= size_image) return -5;
        uint32_t n = (blk_size - 8) / 2;
        if (n > PE_MAX_RELOC_ENTRIES) return -5;
        for (uint32_t k = 0; k < n; k++) {
            uint16_t ent = (uint16_t)blk[8 + 2 * k] |
                           ((uint16_t)blk[9 + 2 * k] << 8);
            uint32_t type = ent >> 12;
            uint32_t off  = ent & 0xFFFu;
            uint32_t tgt  = blk_rva + off;
            if (tgt >= size_image) return -5;
            uint32_t tpa = task_virt_to_phys(&t->space, load_base + tgt);
            if (!tpa) return -5;
            uint8_t *slot = (uint8_t *)tpa;
            if (type == PE_REL_BASED_ABSOLUTE) continue;
            if (type == PE_REL_BASED_HIGHLOW) {
                uint32_t val = pe_rd32(slot);
                *(uint32_t *)slot = (uint32_t)((int32_t)val + delta);
            } else if (type == PE_REL_BASED_DIR64) {
                if (tgt + 8 > size_image) return -5;
                uint64_t val = (uint64_t)pe_rd32(slot) |
                               ((uint64_t)pe_rd32(slot + 4) << 32);
                val += (int64_t)delta;
                *(uint32_t *)slot = (uint32_t)val;
                *(uint32_t *)(slot + 4) = (uint32_t)(val >> 32);
            } else {
                return -5;    /* unsupported reloc type: reject, do not skip */
            }
        }
        cur += blk_size;
    }
    return 0;
}


static uint32_t pe_rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static int spawn_load_pe(task_t *t, uint32_t clus0, uint32_t fsize,
                         uint32_t *entry_out) {
    if (fsize < sizeof(pe_dos_t) || fsize > PE_MAX_FILE) return -5;

    pe_dos_t dos;
    if (fat_pread(clus0, fsize, 0, sizeof(dos), (uint8_t *)&dos) != 0) return -4;
    if (dos.e_magic != 0x5A4Du) return -5;                 /* not "MZ" */
    if (dos.e_lfanew == 0 || dos.e_lfanew > fsize - 4) return -5;

    uint8_t pe_sig[4];
    if (fat_pread(clus0, fsize, dos.e_lfanew, 4, pe_sig) != 0) return -4;
    if (pe_sig[0] != 'P' || pe_sig[1] != 'E' || pe_sig[2] != 0 || pe_sig[3] != 0)
        return -5;                                        /* no PE signature */

    uint32_t coff_off = dos.e_lfanew + 4;
    pe_coff_t coff;
    if (fat_pread(clus0, fsize, coff_off, sizeof(coff), (uint8_t *)&coff) != 0)
        return -4;
    if (coff.Machine != PE_MACHINE_I386) return -5;       /* not i386 */
    if (coff.Characteristics & PE_CHAR_DLL) return -5;   /* DLL, not an EXE */
    if (coff.NumberOfSections == 0 || coff.NumberOfSections > PE_MAX_SECTIONS)
        return -5;
    if (coff.SizeOfOptionalHeader < 96 || coff.SizeOfOptionalHeader > 240)
        return -5;

    uint32_t opt_off = coff_off + sizeof(coff);
    uint8_t opt[96];
    if (fat_pread(clus0, fsize, opt_off, sizeof(opt), opt) != 0) return -4;
    uint16_t opt_magic = (uint16_t)(opt[0] | (opt[1] << 8));
    if (opt_magic != PE_OPT_MAGIC_32) return -5;         /* PE32+ / other */

    uint32_t entry_rva  = pe_rd32(opt + 16);
    uint32_t pref_base  = pe_rd32(opt + 28);
    uint32_t size_image = pe_rd32(opt + 56);
    if (pref_base >= PE_HIGH_BASE) return -5;            /* high address */
    if (size_image == 0 || size_image > USER_EXT_SIZE) return -5;

    /* Base selection: keep the preferred ImageBase when it lands inside the
     * user arena; otherwise slide the image to the fixed legacy image slot
     * below the heap.  The relocation pass below fixes every absolute slot
     * by the resulting load delta (load_base - pref_base). */
    uint32_t load_base;
    if (pref_base >= USER_IMAGE_BASE &&
        pref_base <= USER_EXT_END - size_image) {
        load_base = pref_base;
    } else {
        load_base = USER_IMAGE_BASE;
        if (load_base + size_image > USER_HEAP_BASE) return -5;
    }
    int32_t delta = (int32_t)(load_base - pref_base);

    /* DataDirectory[5]: Base Relocation Table (PE32 directory starts at
     * optional-header offset 96; each entry is RVA(4) + size(4)). */
    uint32_t rel_rva = 0, rel_size = 0;
    uint32_t n_dirs = pe_rd32(opt + 92);
    if (n_dirs > PE_OPT_DIR_RELOC) {
        uint32_t dir_off = opt_off + 96 + PE_OPT_DIR_RELOC * 8;
        if (dir_off + 8 > fsize) return -5;
        uint8_t dir[8];
        if (fat_pread(clus0, fsize, dir_off, 8, dir) != 0) return -4;
        rel_rva  = pe_rd32(dir);
        rel_size = pe_rd32(dir + 4);
    }

    uint32_t sect_off = opt_off + coff.SizeOfOptionalHeader;
    if ((uint64_t)sect_off + (uint64_t)coff.NumberOfSections * sizeof(pe_section_t)
        > fsize) return -5;

    pe_section_t sec[PE_MAX_SECTIONS];
    if (fat_pread(clus0, fsize, sect_off,
                  (uint32_t)coff.NumberOfSections * sizeof(pe_section_t),
                  (uint8_t *)sec) != 0) return -4;

    /* collect + merge page ranges of every section (mirrors spawn_load_elf) */
    struct { uint32_t start, end; int w; } rg[PE_MAX_SECTIONS];
    int nrg = 0;
    for (int i = 0; i < coff.NumberOfSections; i++) {
        uint32_t va  = load_base + sec[i].VirtualAddress;
        uint32_t mem = sec[i].VirtualSize;
        if (mem < sec[i].SizeOfRawData) mem = sec[i].SizeOfRawData;
        if (mem == 0) continue;
        if (sec[i].SizeOfRawData != 0 &&
            sec[i].PointerToRawData + sec[i].SizeOfRawData > fsize) return -5;
        if (sec[i].VirtualAddress + mem > size_image) return -5;
        uint32_t s = va & ~0xFFFu;
        uint32_t e = (va + mem + 0xFFFu) & ~0xFFFu;
        if (s < USER_IMAGE_BASE || e > USER_EXT_END) return -5;
        int w = (sec[i].Characteristics & PE_CHAR_WRITE) ? 1 : 0;
        int merged = 0;
        for (int j = 0; j < nrg; j++) {
            if (s <= rg[j].end && e >= rg[j].start) {
                if (s < rg[j].start) rg[j].start = s;
                if (e > rg[j].end)   rg[j].end   = e;
                rg[j].w |= w;
                merged = 1; break;
            }
        }
        if (!merged && nrg < PE_MAX_SECTIONS) {
            rg[nrg].start = s; rg[nrg].end = e; rg[nrg].w = w; nrg++;
        } else if (!merged) return -5;
    }
    if (nrg == 0) return -5;

    for (int i = 0; i < nrg; i++) {
        for (uint32_t p = rg[i].start; p < rg[i].end; p += 4096) {
            uint32_t f = (uint32_t)kzalloc_frame();
            if (!f) return -12;
            if (task_map_page(&t->space, p, f, rg[i].w) != 0) {
                frame_free(f);
                return -12;
            }
        }
        vma_t *v = vma_new(rg[i].start, rg[i].end, VMA_IMAGE, rg[i].w);
        if (!v) return -12;
        t->vm = vma_insert(t->vm, v);
    }

    /* copy raw section bytes (bss tails stay zeroed) */
    for (int i = 0; i < coff.NumberOfSections; i++) {
        if (sec[i].SizeOfRawData == 0) continue;
        static uint8_t fb2[FAT_CLUSTER_SZ_MAX];
        uint32_t remaining = sec[i].SizeOfRawData;
        uint32_t off = sec[i].PointerToRawData;
        uint32_t va = load_base + sec[i].VirtualAddress;
        while (remaining) {
            uint32_t n = remaining > sizeof(fb2) ? sizeof(fb2) : remaining;
            if (fat_pread(clus0, fsize, off, n, fb2) != 0) return -4;
            k2u_copy(&t->space, va, fb2, n);
            va += n; off += n; remaining -= n;
        }
    }

    /* Apply base relocations: fix every absolute slot by the load delta. */
    int rel = pe_apply_relocs(t, load_base, size_image, rel_rva, rel_size,
                              delta);
    if (rel != 0) return rel;

    uint32_t entry = load_base + entry_rva;
    int ok = 0;
    for (int i = 0; i < nrg; i++)
        if (entry >= rg[i].start && entry < rg[i].end) ok = 1;
    if (!ok) return -5;
    *entry_out = entry;
    return 0;
}

/* ---- PE32 -> CE01 flattening (P1, shell convert-on-run) ------------------
 * Converts the supported PE32 subset into a CE01 flat image saved on the
 * FAT volume.  It mirrors tests/mkpe.py offline: sections are packed by
 * RVA, zero tails go to the CE bss, and a 4-byte API slot is reserved at
 * the image end.  Unsupported layouts (entry not at flat offset 0,
 * oversize image/bss, sections needing absolute cross-section references)
 * return -5 with a text error rather than corrupting anything. */

static uint8_t pe_ce_bounce[sizeof(ce_header_t) + CE_MAX_IMAGE + 4];

static void pe_ce_err(char *err, int errsz, const char *msg) {
    if (!err || errsz < 1) return;
    int i = 0;
    while (msg[i] && i < errsz - 1) { err[i] = msg[i]; i++; }
    err[i] = 0;
}

int pe_to_ce_file(const char *pe_path, const char *ce_path,
                  int uid, int gid, char *err, int errsz) {
    uint32_t clus = 0, fsize = 0;
    if (!pe_path || !*pe_path || !ce_path || !*ce_path) {
        pe_ce_err(err, errsz, "bad path"); return -3;
    }
    /* #182: the flattened CE image is written through a ring0 raw write;
     * check the target path with the session identity before any disk
     * touch, the same gate SYS_FILE_SAVE applies. */
    if (fs_perm_check(ce_path, uid, gid, PERM_WRITE) != 0) {
        pe_ce_err(err, errsz, "permission denied"); return -13;
    }
    if (fs_resolve_file(pe_path, &clus, &fsize) != 0) {
        pe_ce_err(err, errsz, "source file not found"); return -2;
    }
    if (fsize < sizeof(pe_dos_t)) {
        pe_ce_err(err, errsz, "not a PE32 file"); return -5;
    }

    pe_dos_t dos;
    if (fat_pread(clus, fsize, 0, sizeof(dos), (uint8_t *)&dos) != 0) {
        pe_ce_err(err, errsz, "disk read error"); return -4;
    }
    if (dos.e_magic != 0x5A4Du || dos.e_lfanew == 0 || dos.e_lfanew > fsize - 4) {
        pe_ce_err(err, errsz, "not an MZ/PE image"); return -5;
    }

    uint8_t pe_sig[4];
    if (fat_pread(clus, fsize, dos.e_lfanew, 4, pe_sig) != 0) {
        pe_ce_err(err, errsz, "disk read error"); return -4;
    }
    if (pe_sig[0] != 'P' || pe_sig[1] != 'E' || pe_sig[2] != 0 || pe_sig[3] != 0) {
        pe_ce_err(err, errsz, "no PE signature"); return -5;
    }

    uint32_t coff_off = dos.e_lfanew + 4;
    pe_coff_t coff;
    if (fat_pread(clus, fsize, coff_off, sizeof(coff), (uint8_t *)&coff) != 0) {
        pe_ce_err(err, errsz, "disk read error"); return -4;
    }
    if (coff.Machine != PE_MACHINE_I386 || (coff.Characteristics & PE_CHAR_DLL)) {
        pe_ce_err(err, errsz, "unsupported PE (need i386 EXE, not DLL)"); return -5;
    }
    if (coff.NumberOfSections == 0 || coff.NumberOfSections > PE_MAX_SECTIONS) {
        pe_ce_err(err, errsz, "bad section count"); return -5;
    }
    if (coff.SizeOfOptionalHeader < 96 || coff.SizeOfOptionalHeader > 240) {
        pe_ce_err(err, errsz, "bad optional header"); return -5;
    }

    uint32_t opt_off = coff_off + sizeof(coff);
    uint8_t opt[96];
    if (fat_pread(clus, fsize, opt_off, sizeof(opt), opt) != 0) {
        pe_ce_err(err, errsz, "disk read error"); return -4;
    }
    uint16_t opt_magic = (uint16_t)(opt[0] | (opt[1] << 8));
    if (opt_magic != PE_OPT_MAGIC_32) {
        pe_ce_err(err, errsz, "need PE32 (not PE32+)"); return -5;
    }
    uint32_t entry_rva  = pe_rd32(opt + 16);
    uint32_t image_base = pe_rd32(opt + 28);
    uint32_t size_image = pe_rd32(opt + 56);
    if (image_base >= PE_HIGH_BASE || size_image == 0) {
        pe_ce_err(err, errsz, "unsupported image base/size"); return -5;
    }

    uint32_t sect_off = opt_off + coff.SizeOfOptionalHeader;
    if ((uint64_t)sect_off + (uint64_t)coff.NumberOfSections * sizeof(pe_section_t)
        > fsize) {
        pe_ce_err(err, errsz, "section table out of file"); return -5;
    }
    pe_section_t sec[PE_MAX_SECTIONS];
    if (fat_pread(clus, fsize, sect_off,
                  (uint32_t)coff.NumberOfSections * sizeof(pe_section_t),
                  (uint8_t *)sec) != 0) {
        pe_ce_err(err, errsz, "disk read error"); return -4;
    }

    /* insertion sort sections by RVA so the flat image is RVA-ordered */
    for (int i = 1; i < coff.NumberOfSections; i++) {
        pe_section_t key = sec[i]; int j = i - 1;
        while (j >= 0 && sec[j].VirtualAddress > key.VirtualAddress) {
            sec[j + 1] = sec[j]; j--;
        }
        sec[j + 1] = key;
    }

    uint8_t *img = pe_ce_bounce + sizeof(ce_header_t);
    uint32_t off[PE_MAX_SECTIONS], mem[PE_MAX_SECTIONS], raw[PE_MAX_SECTIONS];
    uint32_t va[PE_MAX_SECTIONS];
    uint32_t cur = 0, bss = 0;
    for (int i = 0; i < coff.NumberOfSections; i++) {
        va[i]  = sec[i].VirtualAddress;
        raw[i] = sec[i].SizeOfRawData;
        mem[i] = sec[i].VirtualSize > raw[i] ? sec[i].VirtualSize : raw[i];
        if (sec[i].SizeOfRawData != 0 &&
            sec[i].PointerToRawData + raw[i] > fsize) {
            pe_ce_err(err, errsz, "section raw data out of file"); return -5;
        }
        off[i] = cur;
        if (raw[i] != 0) {
            if (fat_pread(clus, fsize, sec[i].PointerToRawData, raw[i],
                          img + cur) != 0) {
                pe_ce_err(err, errsz, "disk read error"); return -4;
            }
        }
        if (mem[i] > raw[i]) bss += mem[i] - raw[i];
        cur = (cur + mem[i] + 3u) & ~3u;
    }

    uint32_t image_size = cur;
    if (image_size + 4 > CE_MAX_IMAGE) {
        pe_ce_err(err, errsz, "image too large for CE"); return -5;
    }
    if (bss > CE_MAX_BSS) {
        pe_ce_err(err, errsz, "bss too large for CE"); return -5;
    }
    if (image_size + 4 + bss > USER_VSYSCALL - USER_IMAGE_BASE) {
        pe_ce_err(err, errsz, "image+bss too large for CE"); return -5;
    }
    uint32_t api_off = image_size;
    *(uint32_t *)(img + api_off) = 0;
    image_size += 4;

    /* the CE loader always jumps to flat offset 0; the entry must be there */
    uint32_t entry_off = 0xFFFFFFFFu;
    for (int i = 0; i < coff.NumberOfSections; i++) {
        if (entry_rva >= va[i] && entry_rva < va[i] + mem[i]) {
            entry_off = off[i] + (entry_rva - va[i]);
            break;
        }
    }
    if (entry_off == 0xFFFFFFFFu || entry_off != 0) {
        pe_ce_err(err, errsz, "entry not at image start; rebuild entry section first");
        return -5;
    }

    ce_header_t *h = (ce_header_t *)pe_ce_bounce;
    h->magic[0] = 'C'; h->magic[1] = 'E'; h->magic[2] = '0'; h->magic[3] = '1';
    h->entry = 0;
    h->bss_size = bss;
    h->api_offset = api_off;
    h->image_size = image_size;

    if (fs_write_raw_mode(ce_path, (char *)pe_ce_bounce,
                          sizeof(ce_header_t) + image_size, 0) != 0) {
        pe_ce_err(err, errsz, "write failed (disk full or read-only)"); return -4;
    }
    return 0;
}

/* ---- v2.71: spawn a ring0 kernel thread -------------------------------
 * entry NEVER RETURNS (a return jumps to garbage -- the frame has no
 * exit trampoline).  Scheduled cooperatively like the idle pseudo-task:
 * hand-built cpu_switch_to frame, ring0, root caps, no address space.
 * The thread must call task_maybe_yield()/task_block() at blocking
 * points (this kernel is non-preemptive in ring0).  daemon=1 marks the
 * task as a detached service (`jobs` shows it with a D marker). */
int task_spawn_r0(void (*entry)(void), const char *name, int daemon) {
    int slot = -1;
    for (int i = 1; i < MAX_TASKS; i++)
        if (tasks[i].state == T_UNUSED) { slot = i; break; }
    if (slot < 0) return -1;

    task_t *t = &tasks[slot];
    t->out_pipe = -1;
    t->in_pipe = -1;
    t->out_file[0] = 0;
    t->out_append = 0;
    t->bg_mode = 1;              /* log ring for any SYS_WRITE (defensive:
                                    ring0 vga_write goes to console anyway) */
    t->daemon = daemon;
    t->pending_sig = 0;
    t->log_head = 0;
    t->log_tail = 0;
    t->log_lost = 0;

    uint8_t *ks = task_kstacks[slot - 1];
    uint32_t ks_top = (uint32_t)ks + sizeof(task_kstacks[0]);
    for (uint32_t i = 0; i < sizeof(task_kstacks[0]); i++) ks[i] = 0;

    t->tid = slot;
    t->uid = UID_ROOT;
    t->gid = 0;
    t->caps = CAP_ALL;
    t->ring0 = 1;
    t->state = T_READY;
    t->kstack_top = ks_top;
    t->ksp = ks_top - 20;        /* pop edi/esi/ebx/ebp + ret -> entry */
    t->resume_frame = 0;
    t->space.pt = 0;
    t->space.dir = 0;
    t->vm = 0;                           /* ring0: no user VMA list */
    t->fpu_used = 0;
    t->wake_tick = 0;
    t->exit_code = 0;
    t->exit_sig = 0;
    t->parent = cur_task;
    t->pgid = slot;
    t->heap_end = 0;
    heap_free_root[slot] = 0;
    t->ls_count = 0;
    t->ls_step = 0;
    t->cpu_ticks = 0;
    *(uint32_t *)(ks_top - 4) = (uint32_t)entry;
    {
        int i;
        for (i = 0; name && name[i] && i < 15; i++) t->name[i] = name[i];
        t->name[i] = 0;
    }
    return slot;
}

/* ---- Stage 3A-3: user threads (shared address space) ---------------------
 *
 * A worker thread reuses an existing task slot but SHARES the parent's
 * address space (dir/pt/pt2 + VMA list); it gets its own kernel stack
 * (kvheap), its own 16 KiB user stack (anonymous, guard page ahead) and its
 * own TLS user page.  The thread exit path NEVER calls task_space_destroy:
 * the shared space belongs to the process and outlives every worker.
 *
 * TLS is exposed to ring3 through a dedicated ring3 data descriptor at GDT
 * index 6 (SEL_TLS).  Legacy 32-bit %gs addressing resolves the segment base
 * from the GDT descriptor, not the FS/GS_BASE MSR, so the descriptor base is
 * rewritten here on every context switch; a task without a TLS gets base 0.
 */
#define THREAD_KSTACK_SZ         8192u
#define THREAD_STACK_SZ          16384u
#define THREAD_TLS_SZ            4096u

/* Repoint the TLS descriptor at the incoming task's TLS block (0 when none).
 * Called from the scheduler on every switch. */
static void tls_apply(task_t *t) {
    gdt_tls_set_base(t ? t->tls_va : 0);
}

/* Reap a thread's thread-only kernel resources and release the slot.  The
 * shared process space / VMA list are left untouched.  Must run in a
 * context other than the thread being reaped (its kvheap kernel stack is
 * freed here). */
static void thread_reap(task_t *t) {
    if (t->kstack_va) {
        kvmfree((void *)t->kstack_va);
        t->kstack_va = 0;
    }
    t->kstack_top = 0;
    t->ksp = 0;
    t->resume_frame = 0;
    t->thr_stack_va = 0;
    t->tls_va = 0;
    t->waiter = 0;
    t->state = T_UNUSED;
}

/* Reap leftover detached zombies: a detached thread has no joiner, so its
 * kvheap kernel stack cannot be freed on its own running stack.  Swept from
 * another task's context (thread_create) once a new thread slots in; only
 * detached zombies are touched -- a joined zombie still belongs to its caller's
 * reap path. */
static void thread_sweep_zombies(void) {
    for (int i = 1; i < MAX_TASKS; i++) {
        task_t *z = &tasks[i];
        if (z->is_thread && z->detached && z->state == T_ZOMBIE && z->kstack_va)
            thread_reap(z);
    }
}

static int thread_create(task_t *parent, uint32_t entry, uint32_t arg) {
    if (!parent || parent->ring0) return -12;     /* no ring0 thread spawn yet */
    if (!entry) return -22;

    thread_sweep_zombies();

    int slot = -1;
    for (int i = 1; i < MAX_TASKS; i++)
        if (tasks[i].state == T_UNUSED) { slot = i; break; }
    if (slot < 0) return -12;

    task_t *t = &tasks[slot];

    /* Share the parent's address space and process-shared state FIRST, so
     * the anon mmap / user copy below map pages through the live parent
     * directory instead of this slot's stale zeroed space. */
    t->space = parent->space;
    t->vm = parent->vm;
    t->heap_end = parent->heap_end;
    /* heap free-list head is process-shared: resolved through heap_owner(),
     * the worker's own slot entry is unused. */
    t->uid = parent->uid;
    t->gid = parent->gid;
    t->caps = parent->caps;
    t->out_pipe = parent->out_pipe;
    t->in_pipe = parent->in_pipe;
    t->out_file[0] = 0;
    t->out_append = parent->out_append;
    t->bg_mode = parent->bg_mode;

    /* kernel stack from the kvheap (8 KiB, zeroed) */
    uint8_t *ksk = kvmalloc(THREAD_KSTACK_SZ, 16);
    if (!ksk) { ser_write("thr: kstack OOM\n"); return -12; }
    for (uint32_t i = 0; i < THREAD_KSTACK_SZ; i++) ksk[i] = 0;
    t->kstack_va = (uint32_t)ksk;
    t->kstack_top = (uint32_t)ksk + THREAD_KSTACK_SZ;

    /* private user stack, anonymous in the extension arena (guard ahead) */
    uint32_t stk = vma_mmap_anon(t, THREAD_STACK_SZ, 1);
    if (!stk) { ser_write("thr: stack mmap OOM\n"); goto fail_kstack; }
    t->thr_stack_va = stk;

    /* private TLS user page: [0]=tid [4]=errno [8]=canary [12]=self base VA.
     * The self base lets ring3 take the errno slot address without an MSR read
     * (rdmsr is ring0 only): read %gs:12, add 4. */
    uint32_t tls = vma_mmap_anon(t, THREAD_TLS_SZ, 1);
    if (!tls) { ser_write("thr: tls mmap OOM\n"); goto fail_stack; }
    t->tls_va = tls;
    {
        uint32_t tl[4] = { (uint32_t)slot, 0u, 0xC0FFEEu, tls };
        if (copy_to_user(t, (void *)tls, tl, sizeof(tl)) != 0) {
            ser_write("thr: tls copy EFAULT\n"); goto fail_tls;
        }
    }

    /* cdecl frame: [esp]=return stub, [esp+4]=arg */
    uint32_t usp = stk + THREAD_STACK_SZ;
    usp -= 8;
    uint32_t stub = VS_EXIT_STUB;
    k2u_copy(&t->space, usp, &stub, 4);
    k2u_copy(&t->space, usp + 4, &arg, 4);

    int_frame_t *fr = (int_frame_t *)(t->kstack_top - sizeof(int_frame_t) - 16);
    uint8_t *fb = (uint8_t *)fr;
    for (uint32_t i = 0; i < sizeof(int_frame_t); i++) fb[i] = 0;
    fr->eip = entry;
    fr->cs = SEL_UCODE;
    fr->eflags = 0x202;                    /* IF set */
    fr->esp = usp;
    fr->ss = SEL_UDATA;
    fr->ds = fr->es = fr->fs = SEL_UDATA;
    fr->gs = SEL_TLS;                    /* %gs -> this thread's TLS descriptor */

    t->tid = slot;
    t->ring0 = 0;
    t->state = T_READY;
    t->ksp = (uint32_t)fr;
    t->resume_frame = 1;
    t->parent = parent;
    t->proc = parent->proc;
    t->is_thread = 1;
    t->detached = 0;
    t->thread_ret = 0;
    t->waiter = 0;
    t->exit_code = 0;
    t->exit_sig = 0;
    t->wake_tick = 0;
    t->fpu_used = 0;
    t->pgid = parent->pgid;
    t->ls_count = 0;
    t->ls_step = 0;
    t->cpu_ticks = 0;
    {
        t->name[0] = 't'; t->name[1] = 'h'; t->name[2] = 'r';
        t->name[3] = (char)('0' + (slot % 10)); t->name[4] = 0;
    }
    ser_write("thr: create ok tid="); ser_hex("", (uint32_t)slot);
    ser_hex(" stk=", stk); ser_hex(" tls=", tls); ser_write("\n");
    return slot;

fail_tls:
    vma_munmap(t, tls, THREAD_TLS_SZ);
fail_stack:
    vma_munmap(t, stk, THREAD_STACK_SZ);
fail_kstack:
    kvmfree((void *)ksk);
    t->kstack_va = 0;
    return -12;
}

/* Worker thread exit.  Unmaps only this thread's user stack + TLS page; the
 * shared space stays intact.  The kvheap kernel stack is freed at reap
 * (join / detach), never while running on it. */
static void thread_exit_current(int retval) {
    task_t *t = cur_task;
    t->thread_ret = retval;
    t->exit_code = retval;

    if (t->thr_stack_va) {
        vma_munmap(t, t->thr_stack_va, THREAD_STACK_SZ);
        t->thr_stack_va = 0;
    }
    if (t->tls_va) {
        vma_munmap(t, t->tls_va, THREAD_TLS_SZ);
        t->tls_va = 0;
    }

    if (t->detached) {
        /* No joiner: the kernel stack cannot be freed on its own running
         * stack.  Mark zombie; thread_sweep_zombies() reaps it from the next
         * thread_create context. */
        t->state = T_ZOMBIE;
    } else {
        t->state = T_ZOMBIE;
        if (t->waiter) {
            t->waiter->state = T_READY;
            t->waiter = 0;
        }
    }
    reschedule();
    __builtin_unreachable();
}

static int thread_join(task_t *caller, int tid) {
    task_t *th = task_by_tid(tid);
    if (!th || !th->is_thread) return -22;          /* EINVAL: no such thread */

    if (th->state != T_ZOMBIE) {
        th->waiter = caller;
        caller->state = T_WAIT_CHILD;
        reschedule();
        /* resumed: `th` has exited and is a zombie */
    }
    int rv = th->thread_ret;
    thread_reap(th);
    return rv;
}

static int thread_detach(int tid) {
    task_t *th = task_by_tid(tid);
    if (!th || !th->is_thread) return -22;
    th->detached = 1;
    if (th->state == T_ZOMBIE) thread_reap(th);
    return 0;
}

/* 正式串口留证包装：impl 负责装载/建空间，外层在成功/失败两条路径各打一行
 * COM1 面包屑（spawn pid / load fail code），供双击 .ce 等取证路径按 pid 配对。
 * 签名/导出符号不变，CE ABI 不受影响。 */
static int task_spawn_ce_impl(const char *path, int argc, char **argv, int uid);
static int ce_load_into(task_t *t, int slot, const char *path, int argc,
                        char **argv, int uid);

int task_spawn_ce(const char *path, int argc, char **argv, int uid) {
    int rc = task_spawn_ce_impl(path, argc, argv, uid);
    if (rc < 0) {
        ser_write("[CE] spawn fail="); sd_dec(rc);
        ser_write(" "); ser_write(path ? path : "(null)"); ser_write("\n");
    } else {
        ser_write("[CE] spawn pid="); sd_dec(rc);
        ser_write(" "); ser_write(path ? path : "(null)"); ser_write("\n");
    }
    return rc;
}

static int task_spawn_ce_impl(const char *path, int argc, char **argv, int uid) {
    int slot = -1;
    for (int i = 1; i < MAX_TASKS; i++)
        if (tasks[i].state == T_UNUSED) { slot = i; break; }
    if (slot < 0) {
#if CATOS_SPAWN_TRACE
        ser_write("[SPAWN] ret -1 no slot\n");
#endif
        return -1; }
    return ce_load_into(&tasks[slot], slot, path, argc, argv, uid);
}

/* posix-1206: load a .ce image into an already-reserved slot `t`/`slot`.
 * Shared by the legacy spawn path and the exec replacement path; the
 * existing spawn behavior is unchanged -- this is the same body, split so
 * exec can reuse it without duplicating the loader. */
static int ce_load_into(task_t *t, int slot, const char *path, int argc,
                        char **argv, int uid) {
    /* posix-1206 guard: t must be an element of the static tasks[] array.
     * A corrupt/stack-spilled task pointer otherwise dereferences t->vm and
     * faults in ring0.  Range check only: a freshly picked spawn slot has not
     * had its tid stamped yet, so we do not require tid==slot here. */
    if (t < &tasks[0] || t >= &tasks[MAX_TASKS]) {
        ser_hex("[EXEC] bad task ptr t=", (uint32_t)t);
        ser_hex(" slot=", (uint32_t)slot);
        ser_hex(" cur=",  (uint32_t)cur_task);
        ser_write("\n");
        return -7;
    }
#if CATOS_SPAWN_TRACE
    ser_write("[SPAWN] enter "); ser_write(path ? path : "(null)"); ser_write("\n");
#endif

    /* Deep-copy argv before the loader chain: the source tokens live in the
     * shell's call frame, and a deep loader call can otherwise clobber them
     * before the user-stack frame below is assembled. */
    {
        static char sa[CE_ARGC_MAX][64];
        static char *spv[CE_ARGC_MAX];
        int an = argc > CE_ARGC_MAX - 1 ? CE_ARGC_MAX - 1 : argc;
        for (int i = 0; i < an; i++) {
            const char *src = (argv && argv[i]) ? argv[i] : "";
            int k = 0;
            for (; src[k] && k < 63; k++) sa[i][k] = src[k];
            sa[i][k] = 0;
            spv[i] = sa[i];
        }
        argv = spv;
    }

    uint32_t clus = 0, size = 0;
    if (!path || fs_resolve_file(path, &clus, &size) != 0) {
#if CATOS_SPAWN_TRACE
        ser_write("[SPAWN] ret -2 resolve\n");
#endif
        return -2;
    }
    if (size < 4) {
#if CATOS_SPAWN_TRACE
        ser_write("[SPAWN] ret -3 size\n");
#endif
        return -3; }
    /* v2.15: enforce PERM_EXEC on the path before loading.  Without this
     * gate any read-accessible user could exec another user's CE binary –
     * /bin/hello.ce for example is world-readable (0755 in /etc/acl), so
     * uid=100 without EXEC bit would still be able to run it; setting the
     * bit requires root/owner chmod which requires CAP_USERADM on the
     * owning account.  Blocks one class of "I can't write you but I can
     * run your stuff" escalation paths that the write/saver/sys calls
     * already close. */
    {
        int fuid = 0, fgid = 0, fmode = 0;
        if (acl_lookup(path, &fuid, &fgid, &fmode) == 0 &&
            !(fmode & 0111)) {
            /* No execute bit at all (owner/group/other): deny spawn outright
             * unless the resolver above returned an explicit match.  This
             * covers both "file not readable by anyone" and "chmod 000". */
            (void)clus; (void)size;
#if CATOS_SPAWN_TRACE
            ser_write("[SPAWN] ret -13 acl-mode\n");
#endif
            /* #99: -13 EACCES, not -2 ENOENT.  -2 is what a genuinely
             * missing file returns, so the old code made "permission
             * denied" indistinguishable from "file not found" -- the
             * reason the screenshot tests looked like a passing perm
             * check when they were really just typos. */
            return -13;
        }
        /* Permission check via the existing ACL path (root bypass + owner/
         * group/other semantics).  Returns 0 on allow, -13 EACCES otherwise.
         * The -13 propagates as CE error -13 which matches all other syscall
         * denials already in the tree. */
        user_rec_t *u = user_by_uid(uid);
        if (fs_perm_check(path, uid, u ? u->gid : 0, PERM_EXEC) != 0) {
#if CATOS_SPAWN_TRACE
            ser_write("[SPAWN] ret -13 perm-check\n");
#endif
            return -13;
        }
    }

    /* v2.5: read the first cluster, parse the 20-byte header there (no
     * big bounce buffer).  The image then walks the FAT chain into the
     * already-mapped user pages below. */
    static uint8_t fbuf[FAT_CLUSTER_SZ_MAX];
    uint32_t csz = fat_cluster_size();
    if (fat_read_cluster(clus, fbuf) != 0) return -4;

    /* v2.10: dual-track dispatch -- CE01 flat image (legacy, fixed
     * offsets in PDE 8) or ELF32 (PIE + ASLR in the PDE 9 extension).
     * P1: third track -- PE32 EXE (MZ magic), loaded by spawn_load_pe. */
    int is_elf = (fbuf[0] == 0x7F && fbuf[1] == 'E' && fbuf[2] == 'L' && fbuf[3] == 'F');
    int is_pe  = (fbuf[0] == 'M' && fbuf[1] == 'Z');
    uint32_t entry = USER_IMAGE_BASE;
    uint32_t img, bss, api;

    if (is_elf) {
        if (size > ELF_MAX_FILE) return -3;
        img = bss = api = 0;
    } else if (is_pe) {
        if (size > PE_MAX_FILE) return -3;
        img = bss = api = 0;
    } else {
        if (size < sizeof(ce_header_t) || size > CE_MAX_IMAGE + sizeof(ce_header_t)) return -3;
        ce_header_t *h = (ce_header_t *)fbuf;
        if (h->magic[0]!=CE_MAGIC0||h->magic[1]!=CE_MAGIC1||h->magic[2]!=CE_MAGIC2||h->magic[3]!=CE_MAGIC3)
            return -5;
        img = h->image_size; bss = h->bss_size; api = h->api_offset;
        if (h->entry != 0 || img > CE_MAX_IMAGE || bss > CE_MAX_BSS) return -5;
        if (img + bss > USER_VSYSCALL - USER_IMAGE_BASE) return -5;
        if (img + sizeof(ce_header_t) > size) return -5;
        /* The API slot is a 4-byte pointer stored at `api` inside the
         * image.  The old check `api + 4 > img` wrapped around in
         * uint32 arithmetic: api=0xFFFFFFFC made api+4 evaluate to 0,
         * which passed the test, and the loader then wrote the vsyscall
         * table pointer 4 GiB outside the image.  Compare without
         * overflowing instead. */
        if (img < 4 || api > img - 4) return -5;
    }

    /* `t`/`slot` arrive reserved by the caller (spawn picks a free slot;
     * exec reuses the current task's slot). */
    /* v2.5: always reset redirect fields -- tasks[] is static and a reused
     * slot keeps stale pipe/file state which pipe_task_cleanup (or the
     * redirect path) would then act on, corrupting the resume frame. */
    t->out_pipe = -1;
    t->in_pipe = -1;
    t->out_file[0] = 0;
    t->out_append = 0;
    /* #59: reused slots must not leak the previous job's captured output */
    t->bg_mode = 0;
    t->daemon = 0;              /* v2.54: detached-service flag */
    t->pending_sig = 0;          /* v2.52: clear stale pending signal */
    /* 3A-2: reset thread-side scaffolding on slot reuse (single-thread proc). */
    t->proc = 0; t->is_thread = 0; t->detached = 0;
    t->tls_va = 0; t->thr_stack_va = 0; t->thread_ret = 0;
    t->waiter = 0; t->kstack_va = 0;
    t->log_head = 0;
    t->log_tail = 0;
    t->log_lost = 0;
    uint8_t *ks = task_kstacks[slot - 1];
    uint32_t ks_top = (uint32_t)ks + sizeof(task_kstacks[0]);
    /* posix-1206: on the exec-in-place path this IS the kernel stack we are
     * currently running on; wiping it mid-call smashes the active C frame and
     * the resume locals, which presents as a later ring-0 #PF.  Only scrub an
     * inactive slot's stack (the legacy spawn case, where the child kstack
     * must not retain the previous job's bytes). */
    if (t != cur_task) {
        for (uint32_t i = 0; i < sizeof(task_kstacks[0]); i++) ks[i] = 0;
    }

    if (task_space_create(&t->space) != 0) return -6;
#if CATOS_SPAWN_TRACE
    ser_write("[SPAWN] space ok\n");
#endif

    if (is_elf) {
        /* ELF path: segments are mapped, copied and VMA-tagged inside
         * spawn_load_elf (extension arena, PIE + ASLR). */
        int r = spawn_load_elf(t, clus, size, &entry);
        if (r != 0) {
            task_space_destroy(&t->space);
            task_free_vma_list(t);            /* #180 */
            return r;
        }
    } else if (is_pe) {
        /* PE32 path: sections are mapped, copied and VMA-tagged inside
         * spawn_load_pe (per-task user arena, preferred ImageBase). */
        int r = spawn_load_pe(t, clus, size, &entry);
        if (r != 0) {
            task_space_destroy(&t->space);
            task_free_vma_list(t);            /* #180 */
            return r;
        }
    } else {
    /* map image/bss pages (bss zero: kzalloc_frame) */
    uint32_t span = (img + bss + 0xFFF) & ~0xFFFu;
    for (uint32_t off = 0; off < span; off += 4096) {
        uint32_t f = (uint32_t)kzalloc_frame();
        if (!f) goto fail_space6;
        task_map_page(&t->space, USER_IMAGE_BASE + off, f, 1);
    }
    /* fill the image by walking the FAT chain directly into the mapped
     * pages; the header occupies the first 20 bytes of the first cluster,
     * so image bytes start at file offset 20 there and at 0 afterwards */
    {
        uint32_t c = clus, img_written = 0;
        while (c >= 2 && c < 0x0FFFFFF0 && img_written < img) {
            if (img_written != 0)
                if (fat_read_cluster(c, fbuf) != 0) goto fail_space4;
            uint32_t in_cluster = (img_written == 0) ? (csz > 20 ? csz - 20 : 0) : csz;
            uint32_t take = img - img_written; if (take > in_cluster) take = in_cluster;
            uint32_t src_off = (img_written == 0) ? 20 : 0;
            uint32_t va = USER_IMAGE_BASE + img_written;
            uint32_t k = 0;
            while (k < take) {
                uint32_t pa = task_virt_to_phys(&t->space, (va + k) & ~0xFFFu);
                uint32_t poff = (va + k) & 0xFFF;
                uint32_t n = 4096 - poff; if (n > take - k) n = take - k;
                uint8_t *d = (uint8_t *)(pa + poff);
                for (uint32_t x = 0; x < n; x++) d[x] = fbuf[src_off + k + x];
                k += n;
            }
            img_written += take;
            uint32_t n = fat_get(c);
            if (n == FAT_EOC || n < 2) break;
            c = n;
        }
        if (img_written < img) goto fail_space4;
    }
    } /* !is_elf */

    /* vsyscall page (user read-only) */
    {
        uint32_t f = (uint32_t)kzalloc_frame();
        if (!f) goto fail_space6;
        task_map_page(&t->space, USER_VSYSCALL, f, 1);  /* RW: ls thunk scratch lives here */
        build_vsyscall_page((uint8_t *)f);
    }

    /* user stack (64 KiB) */
    for (uint32_t va = USER_STACK_TOP - USER_STACK_SZ; va < USER_STACK_TOP; va += 4096) {
        uint32_t f = (uint32_t)kzalloc_frame();
        if (!f) goto fail_space6;
        task_map_page(&t->space, va, f, 1);
    }

    /* [DIAG] per-page table check for the CE image, vsyscall and stack. */
#if CATOS_SPAWN_TRACE
    {
        uint32_t *d  = (uint32_t *)t->space.dir;
        uint32_t *pt = (uint32_t *)t->space.pt;
        uint32_t span = (img + bss + 0xFFFu) & ~0xFFFu;
        uint32_t ranges[3][2] = {
            { USER_IMAGE_BASE, USER_IMAGE_BASE + span },
            { USER_VSYSCALL,   USER_VSYSCALL + 4096u },
            { USER_STACK_TOP - USER_STACK_SZ, USER_STACK_TOP },
        };
        for (int r = 0; r < 3; r++) {
            for (uint32_t va = ranges[r][0]; va < ranges[r][1]; va += 4096u) {
                uint32_t pde = d[va >> 22];
                uint32_t pte = pt[(va >> 12) & 0x3FFu];
                int bad = !(pde & 1) || !(pte & 1) || !(pte & 4);
                if (bad) {
                    ser_write("[PT] MISS va="); ser_hex("", va);
                    ser_hex(" pde=", pde); ser_hex(" pte=", pte);
                    ser_hex(" span=", span); ser_write("\n");
                }
            }
        }
        ser_write("[PT] done span="); ser_hex("", span);
        ser_hex(" usp=", USER_STACK_TOP - 16u); ser_write("\n");
        /* [DIAG] image content sanity: first 12 bytes at 0x2000000 vs source fbuf[20..] */
        if (!is_elf && !is_pe) {
            uint32_t ipa = task_virt_to_phys(&t->space, USER_IMAGE_BASE);
            uint8_t *ic = (uint8_t *)ipa;
            ser_write("[IMG] pa="); ser_hex("", ipa); ser_write(" bytes=");
            for (int i = 0; i < 12; i++) ser_hex("", ic[i]);
            ser_write(" src=");
            for (int i = 0; i < 12; i++) ser_hex("", fbuf[20 + i]);
            ser_write("\n");
        }
    }
#endif

    /* Build the VMA list for this task (CE layout matches legacy offsets).
     * Image+bss: read-only (code+data), vsyscall: read-only,
     * stack: writable (but we map it fully at spawn, so no lazy fault).
     * Heap VMA is created lazily on first SYS_ALLOC. */
    {
        uint32_t span = (img + bss + 0xFFF) & ~0xFFFu;
        if (!is_elf && !is_pe) {
            vma_t *im = vma_new(USER_IMAGE_BASE, USER_IMAGE_BASE + span, VMA_IMAGE, 0);
            if (!im) goto fail_space6;
            t->vm = im;
        }
        vma_t *vs = vma_new(USER_VSYSCALL, USER_VSYSCALL + 4096, VMA_VSYSCALL, 0);
        if (!vs) goto fail_space6;
        t->vm = vma_insert(t->vm, vs);
        vma_t *st = vma_new(USER_STACK_TOP - USER_STACK_SZ,
                            USER_STACK_TOP, VMA_ANON, 1);
        if (!st) goto fail_space6;
        t->vm = vma_insert(t->vm, st);
    }

    /* argv strings + initial stack near the stack top.  CE programs get the
     * CatOS frame [ret=VS_EXIT_STUB, argc, argv]; Linux ELF programs get the
     * i386 SysV frame [argc, argv..., NULL, envp=NULL, auxv AT_NULL,0]. */
    static uint32_t argv_ptr[CE_ARGC_MAX];
    int an = argc > CE_ARGC_MAX - 1 ? CE_ARGC_MAX - 1 : argc;
    /* Measure the total argv string length (bounded) so the frame can be
     * reserved FIRST below the strings, with a 16 B slack -- the old model
     * grew strings down from the top and sized the frame off the bottom; the
     * under-counted frame bytes (missing one envp word) plus tight alignment
     * let the frame writes bleed into the leading bytes of the longest argv. */
    uint32_t usp;
    if (t->abi_linux) {
        /* i386 SysV frame: argc, argv..., NULL, envp=NULL, auxv pairs, AT_NULL.
         * auxv entries (kernel numbers): AT_PHDR 3, AT_PHENT 4, AT_PHNUM 5,
         * AT_PAGESZ 7, AT_ENTRY 9, AT_CLKTCK 17, AT_HWCAP 25, AT_NULL 0. */
        enum { AT_NULL=0, AT_PHDR=3, AT_PHENT=4, AT_PHNUM=5,
               AT_PAGESZ=7, AT_ENTRY=9, AT_CLKTCK=17, AT_HWCAP=25 };
        static const uint32_t auxv[][2] = {
            { AT_PHDR,   0 },  /* filled from task fields below */
            { AT_PHENT,  0 },
            { AT_PHNUM,  0 },
            { AT_ENTRY,  0 },
            { AT_PAGESZ, 4096 },
            { AT_CLKTCK, 100 },
            { AT_HWCAP,  0 },
            { AT_NULL,   0 },
        };
        uint32_t naux = sizeof(auxv) / sizeof(auxv[0]);
        /* argv strings first, grown down from the stack top. */
        uint32_t sp = USER_STACK_TOP - 0x10;
        for (int i = 0; i < an; i++) {
            const char *s = (argv && argv[i]) ? argv[i] : "";
            uint32_t l = 0; while (s[l] && l < 64) l++;
            sp -= l + 1;
            k2u_copy(&t->space, sp, s, l + 1);
            argv_ptr[i] = sp;
        }
        /* Frame below the strings.  Words: argc(1) + argv(an) + argv NULL(1) +
         * envp NULL(1) + auxv(2*naux) = an+3+2*naux (the envp null was missed
         * in the old count, letting the trailing AT_NULL auxv clobber the
         * longest argv).  16 B slack above the frame, 16 B alignment. */
        uint32_t need_words = an + 3u + naux * 2u;
        usp = (sp - need_words * 4u - 16u) & ~15u;
        uint32_t ac = (uint32_t)an;
        k2u_copy(&t->space, usp, &ac, 4);
        for (int i = 0; i < an; i++)
            k2u_copy(&t->space, usp + 4 + (uint32_t)i * 4u, &argv_ptr[i], 4);
        uint32_t zero = 0;
        k2u_copy(&t->space, usp + 4 + (uint32_t)an * 4u, &zero, 4);   /* argv NULL */
        k2u_copy(&t->space, usp + 8 + (uint32_t)an * 4u, &zero, 4);   /* envp NULL */
        uint32_t aoff = usp + 12 + (uint32_t)an * 4u;
        for (uint32_t i = 0; i < naux; i++) {
            uint32_t atype = auxv[i][0];
            uint32_t aval  = auxv[i][1];
            switch (atype) {
            case AT_PHDR: aval = t->lx_phdr_va; break;
            case AT_PHENT: aval = t->lx_phent; break;
            case AT_PHNUM: aval = t->lx_phnum; break;
            case AT_ENTRY: aval = t->lx_entry; break;
            }
            k2u_copy(&t->space, aoff,     &atype, 4);
            k2u_copy(&t->space, aoff + 4, &aval,  4);
            aoff += 8;
        }
    } else {
        uint32_t sp = USER_STACK_TOP - 0x10;
        for (int i = 0; i < an; i++) {
            const char *s = (argv && argv[i]) ? argv[i] : "";
            uint32_t l = 0; while (s[l] && l < 64) l++;
            sp -= l + 1;
            k2u_copy(&t->space, sp, s, l + 1);
            argv_ptr[i] = sp;
        }
        uint32_t argv_arr = (sp - CE_ARGC_MAX * 4) & ~3u;
        for (int i = 0; i < an; i++)
            k2u_copy(&t->space, argv_arr + i * 4, &argv_ptr[i], 4);
        usp = argv_arr - 12;
        uint32_t three[3] = { VS_EXIT_STUB, (uint32_t)an, argv_arr };
        k2u_copy(&t->space, usp, three, 12);
    }
#ifdef SPAWN_DEBUG
    {
        uint32_t chk[3];
        uint32_t pa = task_virt_to_phys(&t->space, usp);
        chk[0] = *(uint32_t *)pa;
        chk[1] = *(uint32_t *)(pa + 4);
        chk[2] = *(uint32_t *)(pa + 8);
        w("[dbg usp="); whex(usp);
        w(" words="); whex(chk[0]); w(" "); whex(chk[1]); w(" "); whex(chk[2]);
        w(" vs0="); whex(*(uint32_t *)task_virt_to_phys(&t->space, USER_VSYSCALL));
        w(" vs300="); whex(*(uint32_t *)task_virt_to_phys(&t->space, USER_VSYSCALL + 0x300));
        w(" tbl0="); whex(*(uint32_t *)task_virt_to_phys(&t->space, VS_TABLE));
        w(" apislot="); whex(*(uint32_t *)task_virt_to_phys(&t->space, USER_IMAGE_BASE + api));
        w("]\n");
    }
#endif

    /* api table pointer into the image's api slot (CE only; ELF/PE
     * programs call the vsyscall table directly at CATOS_VS_TABLE) */
    if (!is_elf && !is_pe) {
        uint32_t pa = task_virt_to_phys(&t->space, USER_IMAGE_BASE + api);
        *(uint32_t *)pa = VS_TABLE;
    }

    /* hand-built ISR frame at the top of the kernel stack */
    int_frame_t *fr = (int_frame_t *)(ks_top - sizeof(int_frame_t) - 16);
    uint8_t *fb = (uint8_t *)fr;
    for (uint32_t i = 0; i < sizeof(int_frame_t); i++) fb[i] = 0;
    fr->eip = entry;                       /* CE: image base; ELF: ASLR-slid */
    fr->cs = SEL_UCODE;
    fr->eflags = 0x202;                    /* IF set */
    fr->esp = usp;
    fr->ss = SEL_UDATA;
    fr->ds = fr->es = fr->fs = SEL_UDATA;
    /* Linux ELF TLS: point GS at the per-thread TLS descriptor (GDT index 6,
     * SEL_TLS) so %gs:[off] resolves through the base set by set_thread_area
     * (243).  CE tasks keep GS=SEL_UDATA.  The descriptor base starts at 0
     * and is rewritten lazily by the runtime set_thread_area handler. */
    fr->gs = t->abi_linux ? SEL_TLS : SEL_UDATA;
    ser_write("[SPAWN] abi_linux="); ser_hex("", t->abi_linux);
    ser_hex(" gs=", fr->gs); ser_hex(" SEL_TLS=", SEL_TLS); ser_write("\n");

    t->tid = slot;
    t->uid = uid;
    /* v2.13: derive group + capabilities from the user record; an
     * unknown uid falls back to a no-capability shadow identity. */
    user_rec_t *u = user_by_uid(uid);
    t->gid  = u ? (int)u->gid  : uid;
    t->caps = u ? u->caps : (uid == UID_ROOT ? CAP_ALL : 0);
    t->ring0 = 0;
    t->state = T_READY;
    t->kstack_top = ks_top;
    t->ksp = (uint32_t)fr;
    t->resume_frame = 1;
    t->wake_tick = 0;
    t->exit_code = 0;
    t->exit_sig = 0;
    t->parent = cur_task;
    t->pgid = slot;              /* v2.52: standalone job owns its group */
    t->heap_end = USER_HEAP_BASE;
    t->fpu_used = 0;
    heap_free_root[slot] = 0;
    t->ls_count = 0;
    t->ls_step = 0;
    t->cpu_ticks = 0;
    {
        const char *nm = path, *slash = 0;
        while (*nm) { if (*nm == '/') slash = nm + 1; nm++; }
        const char *base = slash ? slash : path;
        int i;
        for (i = 0; base[i] && base[i] != '.' && i < 15; i++) t->name[i] = base[i];
        t->name[i] = 0;
    }
#if CATOS_SPAWN_TRACE
    ser_write("[SPAWN] ok slot="); ser_putc('0' + slot);
    ser_hex(" entry=", entry); ser_hex(" usp=", usp); ser_write("\n");
#endif
    return slot;

    /* F1 fix (v2.5.4): every failure after task_space_create used to
     * return without tearing the address space down, leaking the mapped
     * image/bss/vsyscall/stack frames plus the page-table frames. */
fail_space4:
    task_space_destroy(&t->space);
    task_free_vma_list(t);                /* #180 */
    return -4;
fail_space6:
    task_space_destroy(&t->space);
    task_free_vma_list(t);                /* #180 */
    return -6;
}

/* ---- posix-1206: narrow internals exposed to src/posix_proc.c ---------- */

task_t *task_alloc_slot(void) {
    for (int i = 1; i < MAX_TASKS; i++)
        if (tasks[i].state == T_UNUSED) { tasks[i].tid = i; return &tasks[i]; }
    return 0;
}

/* posix-1206: raw slot pointer that does NOT filter T_UNUSED.  A killed
 * foreground child can be moved to T_UNUSED by the legacy background-job
 * autoreap before the parent reaches waitpid(); its exit status fields are
 * still retained, and the compat layer must be able to read them.  Caller
 * must verify parentage; this never returns a slot outside [0, MAX_TASKS). */
task_t *task_slot_raw(int tid) {
    if (tid < 0 || tid >= MAX_TASKS) return 0;
    return &tasks[tid];
}

uint8_t *task_kstack_buf(int slot) {
    if (slot < 1 || slot >= MAX_TASKS) return 0;
    return task_kstacks[slot - 1];
}

void task_heap_root_set(int tid, uint32_t v) {
    if (tid >= 0 && tid < MAX_TASKS) heap_free_root[tid] = v;
}

uint32_t task_heap_root_get(int tid) {
    return (tid >= 0 && tid < MAX_TASKS) ? heap_free_root[tid] : 0;
}

/* exec(): tear down the current ring3 task's old image and reload a .ce
 * into the SAME slot, reusing ce_load_into().  Credentials and the parent
 * linkage are preserved across the replacement.  On success the task's
 * saved frame points at the new entry; the caller (posix_exec_current)
 * switches away so it is re-entered through that frame. */
int task_exec_into_current(const char *path, int argc, char **argv, int uid) {
    task_t *t = cur_task;
    if (!t || t->ring0) return -1;
    int slot = t->tid;
    if (slot < 1 || slot >= MAX_TASKS) return -1;

    task_t *save_parent = t->parent;
    int save_uid = t->uid, save_gid = t->gid;
    uint32_t save_caps = t->caps;

    task_cleanup(t);                       /* frees old space/vma/pipes/log */
    t->vm = 0;
    t->out_pipe = -1;  t->in_pipe = -1;
    t->out_file[0] = 0; t->out_append = 0;
    t->bg_mode = 0;    t->daemon = 0;    t->pending_sig = 0;
    t->proc = 0; t->is_thread = 0; t->detached = 0;
    t->tls_va = 0; t->thr_stack_va = 0; t->thread_ret = 0;
    t->waiter = 0; t->kstack_va = 0;
    t->log_head = 0; t->log_tail = 0; t->log_lost = 0;

    int rc = ce_load_into(t, slot, path, argc, argv, save_uid);
    if (rc < 0) return rc;

    t->parent = save_parent;
    t->uid = save_uid; t->gid = save_gid; t->caps = save_caps;
    return 0;
}
