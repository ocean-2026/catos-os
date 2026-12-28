/*
 * registry.c -- 通用实例登记表（04-C2 / P4-a）。
 *
 * 每条记录对应一个在跑实例（终端 / 文件管理器 / 浏览器 / 记事本），字段归属唯一，
 * 组件不得另存副本。四接口为唯一入口：
 *   inst_register / inst_unregister / inst_iterate / inst_active。
 *
 * 容量策略（04-C2.2）：固定上限 16 个在跑 GUI 实例；描述符表走堆
 * （kvmalloc，懒初始化一次），不进 `.bss` 大数组；每条 inst_rec_t ≤ 32B，
 * 16 条 ≤ 512B。注意：本表按实例 id 管理，不按任务 tid 索引，容量是 GUI
 * 多实例策略常量（GUI_REG_CAP），与内核任务槽位 MAX_TASKS 解耦；任务槽位
 * 抬升不自动放大本表，多实例压力超 16 时另批调整 REG_CAP 及其自检断言。
 * 实例大缓冲（行环 / 历史环 / 条目表 / 文件缓冲）不进登记表，
 * 沿用各组件堆分配，注册时只把句柄记入 focus_ud。
 *
 * 栈硬限 8 KiB：遍历器只读回填，输出缓冲由调用方提供定长数组；遍历回调里
 * 不允许注册 / 注销（防迭代器失效）。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "kvheap.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"

#define REG_CAP GUI_REG_CAP

/* 描述符表堆指针 + 单调 id 计数；均为标量，不构成 `.bss` 大数组。 */
static inst_rec_t *g_recs = 0;
static uint32_t    g_next_id = 0;

/* 懒初始化：首次注册时一次性分配 16 槽；失败返回 0，调用方按失败口径降级。 */
/* 标题条焦点显示（P1-3）：把实例根下第一个 role_bg==ROLE_BAR 的直接子块
 * 在聚焦时换成 accent、失焦时换回 bar。自定义 render 的标题条（term/fm）
 * 自绘已带 accent，这里只保证没有 render 的应用（notepad/settings/images/browser）
 * 也有同一套聚焦指示；找不到标题条就静默跳过。 */
static void reg_ser_dec(uint32_t v);

static void reg_title_accent(block *root, int on) {
    if (!root) return;
    /* HC 高对比主题不靠 accent 填充标焦点：标题条保持 bar 底色，避免黄底盖住
     * 空心描边圆点的内芯（dots-hc 判据：圆心须回落到标题条底色）。 */
    if (gui_active_token() == TOK_HIGH_CONTRAST) return;
    for (block *c = root->first_child; c; c = c->next_sibling) {
        uint8_t want_from = on ? ROLE_BAR : ROLE_ACCENT;
        if (c->st.role_bg == want_from) {
            c->st.role_bg = on ? ROLE_ACCENT : ROLE_BAR;
            gui_mark_dirty(c->id);
            return;
        }
    }
}

static int reg_ensure(void) {
    if (g_recs) return 1;
    g_recs = kvmalloc(sizeof(inst_rec_t) * REG_CAP, 16);
    if (!g_recs) return 0;
    memset(g_recs, 0, sizeof(inst_rec_t) * REG_CAP);
    return 1;
}

uint32_t inst_register(inst_kind kind, block_id root, const char *title,
                       void *focus_ud, uint8_t owner) {
    if (!root) return 0;
    if (kind < INST_KIND_TERM || kind >= INST_KIND_MAX) return 0;
    if (!k_inst_kinds[kind].name) return 0;   /* 未登记 kind：认识不了就拒收 */
    if (!reg_ensure()) return 0;

    int slot = -1;
    for (int i = 0; i < REG_CAP; i++)
        if (g_recs[i].inst_id == 0) { slot = i; break; }
    if (slot < 0) return 0;                 /* 表满 */

    g_next_id++;
    if (g_next_id == 0) g_next_id = 1;      /* 0 = 无效 */

    inst_rec_t *r = &g_recs[slot];
    r->inst_id   = g_next_id;
    r->kind      = kind;
    r->root      = root;
    r->title     = title;
    r->active    = 0;
    r->owner     = owner;
    r->focus_ud  = focus_ud;
    return g_next_id;
}

void inst_unregister(uint32_t inst_id) {
    if (!g_recs || inst_id == 0) return;
    for (int i = 0; i < REG_CAP; i++) {
        if (g_recs[i].inst_id == inst_id) {
            memset(&g_recs[i], 0, sizeof(g_recs[i]));
            return;
        }
    }
}

/* 只读回填在跑实例；返回回填条数（≤ cap）。不在遍历回调里变更表。 */
int inst_iterate(inst_rec_t *out, int cap) {
    int n = 0;
    if (!g_recs || !out || cap <= 0) return 0;
    for (int i = 0; i < REG_CAP && n < cap; i++) {
        if (g_recs[i].inst_id != 0) out[n++] = g_recs[i];
    }
    return n;
}

const inst_rec_t *inst_active(void) {
    if (!g_recs) return 0;
    for (int i = 0; i < REG_CAP; i++)
        if (g_recs[i].inst_id != 0 && g_recs[i].active == 1)
            return &g_recs[i];
    return 0;
}

/* 按窗口根块反查实例 id：输入层"点窗即聚焦"用。未登记返回 0。 */
uint32_t inst_id_of_root(uint32_t root) {
    if (!g_recs || !root) return 0;
    for (int i = 0; i < REG_CAP; i++)
        if (g_recs[i].inst_id != 0 && g_recs[i].root == root)
            return g_recs[i].inst_id;
    return 0;
}

/* 唯一写 active 的入口：先清全表，再置一条。返回 1 = 目标存在，0 = 无效 id。
 * 除本入口外，任何组件不得直接写记录 active 位（04-C3.3 F-1）。 */
int inst_set_active(uint32_t inst_id) {
    if (!g_recs) return 0;
    int target = -1;
    for (int i = 0; i < REG_CAP; i++) {
        if (g_recs[i].inst_id == inst_id) target = i;
        g_recs[i].active = 0;
    }
    if (target < 0) return 0;
    g_recs[target].active = 1;
    return 1;
}

/* 关闭移交（04-C3.3 F-4）：在跑记录里取 z 最大（最靠前）的实例；z 平手取后登记者
 * （inst_id 更大）；空表返回 0。跨 kind 移交——关掉记事本，键盘回到还开着的终端。 */
uint32_t inst_focus_topmost(void) {
    if (!g_recs) return 0;
    uint32_t best = 0;
    int32_t best_z = -1;
    for (int i = 0; i < REG_CAP; i++) {
        if (g_recs[i].inst_id == 0) continue;
        block *b = btable_get(g_recs[i].root);
        int32_t z = b ? b->z : 0;
        if (z > best_z || (z == best_z && g_recs[i].inst_id > best)) {
            best = g_recs[i].inst_id;
            best_z = z;
        }
    }
    return best;
}

/* 组件钩子句柄访问器导出（04-C3.1：focus 入口按 kind 取组件钩子；钩子指针不进描述符）。 */
extern int  (*gui_term_key_fn(void))(int code, void *ud);
extern int  (*gui_term_wheel_fn(void))(int dz, void *ud);
extern int  (*gui_np_key_fn(void))(int code, void *ud);
extern int  (*gui_np_wheel_fn(void))(int dz, void *ud);
extern int (*gui_fm_wheel_fn(void))(int dz, void *ud);   /* v2.83 需求 7：文件管理滚轮 */
extern int  (*gui_im_key_fn(void))(int code, void *ud);
extern int  (*gui_fm_key_fn(void))(int code, void *ud);
extern int  (*gui_br_key_fn(void))(int code, void *ud);
extern int  (*gui_tm_key_fn(void))(int code, void *ud);

typedef int (*hook_key_fn)(int, void *);
typedef int (*hook_wheel_fn)(int, void *);
typedef hook_key_fn (*key_acc)(void);
typedef hook_wheel_fn (*wheel_acc)(void);

/* kind 元数据唯一权威表（04-C2.5）：显示名 / 任务栏位 / 键盘 / 滚轮 只在此写一次。
 * designated initializer 漏项不报错，故 kinds_selfcheck() 做运行时完整性自检。 */
const k_kind_row k_inst_kinds[INST_KIND_MAX] = {
    [INST_KIND_TERM] = { "term",    TB_KIND_TERM, gui_term_key_fn, gui_term_wheel_fn },
    [INST_KIND_FM]   = { "files",   TB_KIND_FM,   gui_fm_key_fn,   gui_fm_wheel_fn   },
    [INST_KIND_BR]   = { "browser", TB_KIND_BR,   gui_br_key_fn,   0                 },
    [INST_KIND_NP]   = { "notepad", TB_KIND_NP,   gui_np_key_fn,   gui_np_wheel_fn   },
    [INST_KIND_IM]   = { "image",   TB_KIND_IM,   gui_im_key_fn,   0                 },
    [INST_KIND_SET]  = { "settings", 0,            0,               0                 },
    [INST_KIND_TM]   = { "taskmgr",  0,            gui_tm_key_fn,  0                 },
};

/* 完整性自检：每个合法 kind 必须有 name；顺带打项数供门禁断言 n == INST_KIND_MAX-1。 */
void kinds_selfcheck(void) {
    int miss = 0, n = 0;
    for (int k = INST_KIND_TERM; k < INST_KIND_MAX; k++) {
        if (!k_inst_kinds[k].name) {
            miss++;
            ser_write("KINDS:missing k=");
            char buf[4]; int m = 0, v = k;
            if (!v) buf[m++] = '0';
            while (v) { buf[m++] = (char)('0' + v % 10u); v /= 10; }
            while (m) ser_putc(buf[--m]);
            ser_write("\n");
        } else {
            n++;
        }
    }
    ser_write("KINDS:ok n=");
    char b2[4]; int m2 = 0;
    if (!n) b2[m2++] = '0';
    { int v = n; while (v) { b2[m2++] = (char)('0' + v % 10u); v /= 10; } }
    while (m2) ser_putc(b2[--m2]);
    ser_write(" miss=");
    { int v = miss, m3 = 0; char b3[4]; if (!v) b3[m3++] = '0';
      while (v) { b3[m3++] = (char)('0' + v % 10u); v /= 10; }
      while (m3) ser_putc(b3[--m3]); }
    ser_write("\n");
}

/* 04-C3.1 全局 focus 唯一入口。职责顺序固定：
 *   1. 旧活跃记录 active=0；2. 新记录 active=1；
 *   3. 切全局单键/滚轮钩子到该实例钩子函数与 focus_ud；
 *   4. 新旧根块标题子树补脏；5. 置前；
 *   6. inst_id==0 清钩子、全表 active 清 0。
 * 未迁组件（FM/BR/NP）本批仍保留私有钩子，focus 入口只对已登记实例切钩子。 */
int gui_focus_set(uint32_t inst_id) {
    if (inst_id == 0) {
        if (g_recs) {
            for (int i = 0; i < REG_CAP; i++) g_recs[i].active = 0;
        }
        gui_set_key_hook(0, 0);
        gui_set_wheel_hook(0, 0);
        return 1;
    }
    if (!g_recs) return 0;

    int target = -1;
    for (int i = 0; i < REG_CAP; i++)
        if (g_recs[i].inst_id == inst_id) target = i;
    if (target < 0) return 0;

    block *old_root = 0;
    for (int i = 0; i < REG_CAP; i++)
        if (g_recs[i].inst_id != 0 && g_recs[i].active == 1) {
            if (i != target) old_root = btable_get(g_recs[i].root);
            g_recs[i].active = 0;
        }
    g_recs[target].active = 1;
    if (old_root) reg_title_accent(old_root, 0);
    reg_title_accent(btable_get(g_recs[target].root), 1);

    /* 钩子由唯一表派生（不再有第二张钩子表）；表项缺失时 kf/wf 为 0 → 显式清钩子 */
    inst_kind kk = g_recs[target].kind;
    hook_key_fn   kf = (kk > 0 && kk < INST_KIND_MAX && k_inst_kinds[kk].key)
                       ? k_inst_kinds[kk].key() : 0;
    hook_wheel_fn wf = (kk > 0 && kk < INST_KIND_MAX && k_inst_kinds[kk].wheel)
                       ? k_inst_kinds[kk].wheel() : 0;
    gui_set_key_hook(kf, g_recs[target].focus_ud);
    gui_set_wheel_hook(wf, g_recs[target].focus_ud);
    gui_raise_to_front(g_recs[target].root);
    /* v2.83：被最小化（隐藏）的实例在任务栏点击 / 键盘聚焦时还原。 */
    {
        block *w = btable_get(g_recs[target].root);
        if (w && w->mined) {
            w->mined = 0;
            w->visible = 1;
            w->dirty_layout = 1;
            w->dirty_paint = 1;
            ser_write("TBAR:min off inst="); reg_ser_dec(inst_id); ser_write("\n");
        }
    }
    gui_mark_dirty(g_recs[target].root);
    return 1;
}

/* ---- 自检探针（04-C2.4 A1/A2/A3）：注册 n 遍历回填 n；注销后不含该 id；
 *       满 16 槽第 17 个注册被拒；注销后再注册计数回填一致。 ---- */

static void reg_ser_dec(uint32_t v) {
    char buf[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { buf[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(buf[--n]);
}

void registry_selftest(void) {
    inst_rec_t tmp[REG_CAP];
    uint32_t id[REG_CAP];
    int i;

    uint32_t inuse0 = kvheap_inuse_bytes();
    int n0 = inst_iterate(tmp, REG_CAP);
    const inst_rec_t *a0 = inst_active();

    /* 状态 A：先注册 3 条，遍历回填 3。 */
    for (i = 0; i < 3; i++)
        id[i] = inst_register(INST_KIND_TERM, (block_id)(100u + i), "t", 0, 0);
    int n3 = inst_iterate(tmp, REG_CAP);
    uint32_t inuse3 = kvheap_inuse_bytes();

    /* active 单点断言（04-C3.1 / F-1）：
     * ① set_active(id[1]) → inst_active() 命中 id[1]；
     * ② 再 set_active(id[2]) → 旧记录自动清，全表 active==1 恰好一条（遍历回填后自数，
     *    不信 inst_active 单点）；
     * ③ 注销当前 active → inst_active()==0。 */
    inst_set_active(id[1]);
    const inst_rec_t *a1 = inst_active();
    int act1 = (a1 && a1->inst_id == id[1]);

    inst_set_active(id[2]);
    int nact = inst_iterate(tmp, REG_CAP);
    int active_cnt = 0;
    for (i = 0; i < nact; i++) if (tmp[i].active == 1) active_cnt++;
    const inst_rec_t *a2 = inst_active();
    int act2 = (active_cnt == 1 && a2 && a2->inst_id == id[2]);

    inst_unregister(id[2]);
    const inst_rec_t *a3 = inst_active();
    int act3 = (a3 == 0);
    /* 补回一条，保持状态 A 的 3 条供后续填满流程使用。 */
    id[2] = inst_register(INST_KIND_TERM, (block_id)(102u), "t", 0, 0);

    /* 状态 B：填满到 16；第 17 个必须被拒（返回 0）。 */
    for (i = 3; i < REG_CAP; i++)
        id[i] = inst_register(INST_KIND_FM, (block_id)(200u + i), "f", 0, 0);
    int n16 = inst_iterate(tmp, REG_CAP);
    uint32_t overflow = inst_register(INST_KIND_BR, (block_id)999u, "x", 0, 0);
    uint32_t inuse16 = kvheap_inuse_bytes();

    /* 状态 C：注销前 3 条（剩 13），再补注册 3 条（回到 16）。 */
    for (i = 0; i < 3; i++) inst_unregister(id[i]);
    int n13 = inst_iterate(tmp, REG_CAP);
    for (i = 0; i < 3; i++)
        id[i] = inst_register(INST_KIND_NP, (block_id)(300u + i), "n", 0, 0);
    int n16b = inst_iterate(tmp, REG_CAP);
    uint32_t inuseR = kvheap_inuse_bytes();

    /* 收尾：全部注销，表回到空，不留探针残留。 */
    for (i = 0; i < REG_CAP; i++) inst_unregister(id[i]);
    int nend = inst_iterate(tmp, REG_CAP);

    int fail = 0;
    if (n0 != 0)       fail = 1;
    if (a0 != 0)       fail = 1;
    if (n3 != 3)       fail = 1;
    if (!act1)         fail = 1;
    if (!act2)         fail = 1;
    if (!act3)         fail = 1;
    if (n16 != 16)     fail = 1;
    if (overflow != 0) fail = 1;
    if (n13 != 13)     fail = 1;
    if (n16b != 16)    fail = 1;
    if (nend != 0)     fail = 1;

    ser_write("GUI:reg-test empty=");  reg_ser_dec((uint32_t)n0);
    ser_write(" n3=");                 reg_ser_dec((uint32_t)n3);
    ser_write(" act1=");               reg_ser_dec((uint32_t)act1);
    ser_write(" act2=");               reg_ser_dec((uint32_t)act2);
    ser_write(" active_cnt=");         reg_ser_dec((uint32_t)active_cnt);
    ser_write(" act3=");               reg_ser_dec((uint32_t)act3);
    ser_write(" n16=");                reg_ser_dec((uint32_t)n16);
    ser_write(" overflow=");           reg_ser_dec(overflow);
    ser_write(" n13=");                reg_ser_dec((uint32_t)n13);
    ser_write(" n16b=");               reg_ser_dec((uint32_t)n16b);
    ser_write(" nend=");               reg_ser_dec((uint32_t)nend);
    ser_write(" inuse0=");             reg_ser_dec(inuse0);
    ser_write(" inuse3=");             reg_ser_dec(inuse3);
    ser_write(" inuse16=");            reg_ser_dec(inuse16);
    ser_write(" inuseR=");             reg_ser_dec(inuseR);
    ser_write(fail ? " GUI:reg-test=FAIL\n" : " GUI:reg-test=OK\n");
    kinds_selfcheck();   /* 表完整性：缺 name 即 KINDS:missing，门禁判红 */
}
