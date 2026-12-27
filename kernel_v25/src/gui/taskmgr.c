/*
 * taskmgr.c — Windows 风格任务管理器 v1（CatOS GUI 线，apps-overnight）。
 *
 * 数据复用内核既有采集路径，不另起采集：
 *   - 进程表：task_stat(slot, ...) 遍历 0..MAX_TASKS-1（与 ctop 同一快照口径）；
 *   - CPU/内存/磁盘水位：hw_num(HW_MEM_TOTAL_KB / HW_MEM_USED_KB / HW_DISK_MB)，
 *     CPU 忙% 由 task cpu_ticks 与 task_idle_ticks 的 1 s 窗口差分回落计算
 *     （内核无专用 busy% 采样选择器，与 ctop 旧核回落路径一致）；
 *   - 结束进程：task_kill(tid, 当前 uid)；不允许杀当前任务自身。
 *
 * 界面：标题条 + 三条水位条（CPU/MEM/DSK）+ 进程主表（PID/名称/状态/CPU%/内存K）
 * + 选中行 + “结束进程”按钮；Esc 关窗。v1 不上任务栏 registry 投影。
 *
 * 已知限制：CPU% 为 1 s 窗口 tick 差分估算；趋势历史曲线留待 v2；表格不分页。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "gfx24.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"
#include "lang.h"
#include "task.h"
#include "hw.h"
#include "keyboard.h"

/* 行快照上限与任务槽位数对齐（PCB 枚举 0..MAX_TASKS-1，GUI 会话另占槽位）。 */
#define TM_MAX_ROWS 32
#define TM_ROW_H    16
#define TM_BODY_W   560
#define TM_BODY_H   256
#define TM_PAD      8

typedef struct {
    int      tid, uid, state, ring;
    uint32_t ticks, pages;
    char     name[16];
    int      src;          /* 0 = 内核 PCB 任务；1 = GUI 注册表窗口会话（同进程内） */
    uint32_t inst_id;       /* src=1 时的 registry 句柄；src=0 为 0 */
} tm_row_t;

/* 数据源口径：本列表合并两类在跑实体——
 *   - 内核 PCB 任务（task_stat 遍历 tasks[]）：shell、ring0 守护线程、spawn 出来的
 *     ring3 CE/Linux 进程（links/curl/hello 等）；
 *   - GUI 注册表窗口会话（inst_iterate）：终端/文件/浏览器/记事本/图片/设置等，
 *     它们在本内核模型里与 shell 同处一个协作进程内，没有独立 PCB，单看 PCB 只会
 *     剩下 shell（这正是「任务管理器始终只有 shell」的根因）。
 * src=1 的行不是可被 task_kill 杀掉的进程，结束任务等价于关闭对应窗口。 */
#define TM_SRC_PCB 0
#define TM_SRC_GUI 1

static int        tm_active;
static block_id   tm_root, tm_strip, tm_body, tm_status;
static uint32_t   tm_inst_id;       /* registry 句柄（0 = 未登记）；注册只为焦点/置前 */
static tm_row_t   rows[TM_MAX_ROWS], prev[TM_MAX_ROWS];
static int        nr, sel;
static char       tm_status_buf[140];

static const char *state_names[] = {
    "UNUSED", "READY", "RUN", "SLEEP", "WAITKB", "WAITCH", "WAITPIPE",
    "ZOMBIE", "STOPPED"
};

/* ---- 小字符串助手（口径同 canvas.c） ---------------------------------- */

static int xlen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void xcopy(char *d, int cap, const char *s) {
    int n = xlen(s); if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) d[i] = s[i]; d[n] = 0;
}
static void xcat(char *d, int cap, const char *s) {
    int o = xlen(d); int n = xlen(s);
    for (int i = 0; i < n && o < cap - 1; i++) d[o++] = s[i]; d[o] = 0;
}
static void xnum(char *d, int cap, uint32_t v) {
    char tmp[12]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    int o = xlen(d);
    while (n && o < cap - 1) d[o++] = tmp[--n]; d[o] = 0;
}

static blk_spec tm_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1; s.focusable = 0; s.inert = 0;
    s.role_fg = ROLE_FG; s.role_bg = ROLE_PANEL; s.role_accent = ROLE_ACCENT;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

/* ---- 数据采集 ------------------------------------------------------------ */

static int tm_state_name(int st, char *out, int cap) {
    if (st < 0 || st > 8) { xcopy(out, cap, "?"); return 0; }
    xcopy(out, cap, state_names[st]);
    return 0;
}

static void tm_refresh(void) {
    /* 保存上一帧快照用于 CPU 差分。 */
    for (int i = 0; i < nr; i++) prev[i] = rows[i];
    nr = 0;

    /* 第一类：内核 PCB 任务（shell / ring0 守护线程 / ring3 CE-Linux 进程）。 */
    for (int slot = 0; slot < MAX_TASKS && nr < TM_MAX_ROWS; slot++) {
        int tid, uid, state, ring;
        uint32_t ticks, pages;
        char name[16];
        if (!task_stat(slot, &tid, &ticks, &pages, &state, &uid, &ring,
                       name, sizeof(name))) continue;
        tm_row_t *r = &rows[nr++];
        r->tid = tid; r->uid = uid; r->state = state; r->ring = ring;
        r->ticks = ticks; r->pages = pages;
        r->src = TM_SRC_PCB; r->inst_id = 0;
        xcopy(r->name, sizeof(r->name), name);
    }

    /* 第二类：GUI 注册表窗口会话（同进程内的在跑窗口）。 */
    inst_rec_t irec[GUI_REG_CAP];
    int nreg = inst_iterate(irec, GUI_REG_CAP);
    for (int i = 0; i < nreg && nr < TM_MAX_ROWS; i++) {
        const inst_rec_t *g = &irec[i];
        if (!g->inst_id) continue;
        tm_row_t *r = &rows[nr++];
        r->tid = (int)g->inst_id;   /* 合成 PID：与 PCB tid 用 src 位区分 */
        r->uid = 0; r->state = T_READY; r->ring = 3;
        r->ticks = 0; r->pages = 0;
        r->src = TM_SRC_GUI; r->inst_id = g->inst_id;
        /* 名称列用 kind 的 ASCII 显示名：窗口 title 是中文（如“任务管理器”），
         * 而表格走 8px ASCII 位图字体，直接印 title 会变成一串 '?' 乱码。
         * 无 kind 名时再退回 title。 */
        const char *kn = (g->kind > 0 && g->kind < INST_KIND_MAX &&
                          k_inst_kinds[g->kind].name) ? k_inst_kinds[g->kind].name : 0;
        const char *nm = kn ? kn : ((g->title && *g->title) ? g->title : "gui");
        xcopy(r->name, sizeof(r->name), nm && *nm ? nm : "gui");
    }
    if (sel >= nr) sel = nr > 0 ? nr - 1 : 0;
}

/* 窗口内 CPU 忙%：1 - idle 差分/总差分；取不到窗口回落 0。 */
static int tm_cpu_busy(void) {
    uint32_t total = hw_num(HW_TICKS);
    uint32_t idle = task_idle_ticks();
    static uint32_t last_total, last_idle;
    uint32_t dt = total >= last_total ? total - last_total : 0;
    uint32_t di = idle >= last_idle ? idle - last_idle : 0;
    last_total = total; last_idle = idle;
    if (dt == 0) return 0;
    int busy = (int)((dt - di) * 100u / dt);
    if (busy < 0) busy = 0; if (busy > 100) busy = 100;
    return busy;
}

static int tm_row_cpu(int i) {
    if (i >= nr) return 0;
    uint32_t d = rows[i].ticks >= prev[i].ticks ? rows[i].ticks - prev[i].ticks : 0;
    uint32_t win = 100;   /* 1 s ≈ 100 ticks（PIT 100 Hz） */
    int pct = (int)(d * 100u / win);
    if (pct > 100) pct = 100;
    return pct;
}

/* ---- 自绘：水位条带 ------------------------------------------------------ */

static void tm_bar(int x, int y, int w, const char *label, int pct,
                   uint32_t fg, uint32_t accent, uint32_t line) {
    gui_draw_text_utf8(x, y, label, fg, 1);
    int bx = x + 56; int bw = w - 56 - 40;
    gui_fill_rect(bx, y + 3, bw, 8, line);
    int on = pct * bw / 100; if (on > bw) on = bw;
    if (on > 0) gui_fill_rect(bx, y + 3, on, 8, accent);
    char nb[12]; nb[0] = 0; xnum(nb, sizeof(nb), (uint32_t)pct);
    xcat(nb, sizeof(nb), "%");
    gui_draw_text(bx + bw + 6, y, nb, fg, 1);
}

static void tm_strip_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->panel);

    int mem_tot = hw_num(HW_MEM_TOTAL_KB);
    int mem_used = hw_num(HW_MEM_USED_KB);
    int mem_pct = mem_tot > 0 ? mem_used * 100 / mem_tot : 0;
    if (mem_pct > 100) mem_pct = 100;
    int dsk_mb = hw_num(HW_DISK_MB);
    char dsk[16]; dsk[0] = 0; xnum(dsk, sizeof(dsk), (uint32_t)dsk_mb);
    xcat(dsk, sizeof(dsk), "MB");

    int x = b->x + TM_PAD, y = b->y + TM_PAD;
    tm_bar(x, y, b->w / 2 - TM_PAD, "CPU", tm_cpu_busy(), tok->fg, tok->accent, tok->line);
    tm_bar(x + b->w / 2, y, b->w / 2 - TM_PAD, trs("MEM", "内存"), mem_pct, tok->fg, tok->accent, tok->line);
    gui_draw_text_utf8(x, y + TM_ROW_H, trs("DSK", "磁盘"), tok->fg, 1);
    gui_draw_text(x + 56, y + TM_ROW_H, dsk, tok->fg, 1);
}

/* ---- 自绘：进程主表 ------------------------------------------------------ */

static void tm_body_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->bg);

    int x = b->x + TM_PAD, y = b->y + TM_PAD;
    gui_draw_text_utf8(x, y, "PID", tok->fg, 1);
    gui_draw_text_utf8(x + 34, y, "T", tok->fg, 1);
    gui_draw_text_utf8(x + 48, y, trs("NAME", "名称"), tok->fg, 1);
    gui_draw_text_utf8(x + 150, y, trs("STATE", "状态"), tok->fg, 1);
    gui_draw_text_utf8(x + 210, y, "CPU%", tok->fg, 1);
    gui_draw_text_utf8(x + 260, y, trs("MEM(K)", "内存(K)"), tok->fg, 1);

    for (int i = 0; i < nr; i++) {
        int ry = y + TM_ROW_H * (i + 1);
        if (ry + TM_ROW_H > b->y + b->h) break;
        const tm_row_t *r = &rows[i];
        if (i == sel) gui_fill_rect(b->x, ry, b->w, TM_ROW_H, tok->panel);

        char col[16]; col[0] = 0;
        xnum(col, sizeof(col), (uint32_t)r->tid);
        gui_draw_text(x, ry, col, tok->fg, 1);

        /* 类型标记：K=内核(ring0)  U=用户(ring3)  G=GUI 窗口会话 */
        const char *tag = (r->src == TM_SRC_GUI) ? "G" :
                          (r->ring == 0) ? "K" : "U";
        gui_draw_text(x + 34, ry, tag, tok->fg, 1);

        gui_draw_text(x + 48, ry, r->name, tok->fg, 1);

        char st[16];
        if (r->src == TM_SRC_GUI) xcopy(st, sizeof(st), "GUI");
        else tm_state_name(r->state, st, sizeof(st));
        gui_draw_text(x + 150, ry, st, tok->fg, 1);

        col[0] = 0; xnum(col, sizeof(col), (uint32_t)tm_row_cpu(i));
        gui_draw_text(x + 210, ry, col, tok->fg, 1);

        col[0] = 0; xnum(col, sizeof(col), (uint32_t)(r->pages * 4u));
        gui_draw_text(x + 260, ry, col, tok->fg, 1);
    }
}

/* ---- 交互 --------------------------------------------------------------- */

static void tm_set_status(const char *msg) {
    xcopy(tm_status_buf, sizeof(tm_status_buf), msg);
    block *st = btable_get(tm_status);
    if (st) { st->text = tm_status_buf; gui_mark_dirty(st->id); }
}

static void tm_update_status(void) {
    if (sel < 0 || sel >= nr) return;
    char msg[140]; msg[0] = 0;
    xcat(msg, sizeof(msg), trs("selected pid ", "选中 PID "));
    char nb[12]; nb[0] = 0; xnum(nb, sizeof(nb), (uint32_t)rows[sel].tid);
    xcat(msg, sizeof(msg), nb);
    xcat(msg, sizeof(msg), "  ");
    xcat(msg, sizeof(msg), rows[sel].name);
    tm_set_status(msg);
}

static void tm_body_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx;
    if (!tm_active) return;
    block *b = btable_get(tm_body);
    if (!b) return;
    int row = (ly - TM_PAD) / TM_ROW_H - 1;
    if (row >= 0 && row < nr) { sel = row; tm_update_status(); }
}

static void tm_end_task(void) {
    if (!tm_active || sel < 0 || sel >= nr) return;
    tm_row_t *r = &rows[sel];
    char nb[12]; nb[0] = 0; xnum(nb, sizeof(nb), (uint32_t)r->tid);

    /* GUI 注册表会话：同进程内的窗口，没有独立 PCB 进程可杀，结束任务等价于
     * 关闭窗口；本 v1 只做保护拦截，不替用户关窗。 */
    if (r->src == TM_SRC_GUI) {
        tm_set_status(trs("GUI window: close it from its own title bar",
                          "GUI 窗口：请从其标题栏关闭"));
        ser_write("TM:kill refuse gui inst="); ser_write(nb); ser_write("\n");
        return;
    }

    int tid = r->tid;
    task_t *cur = task_current();
    int cur_uid = cur ? cur->uid : UID_ROOT;
    task_t *t = task_by_tid(tid);

    /* 自身保护（既有逻辑保留）：不能结束当前任务。 */
    if (cur && cur->tid == tid) {
        tm_set_status(trs("cannot kill self", "不能结束自身进程"));
        ser_write("TM:kill self tid="); ser_write(nb); ser_write("\n");
        return;
    }
    /* 内核关键线程保护：ring0 守护线程/shell 不可从 GUI 结束，避免拆调度崩溃。 */
    if (t && t->ring0) {
        tm_set_status(trs("cannot end kernel task", "不能结束内核任务"));
        ser_write("TM:kill refuse ring0 tid="); ser_write(nb); ser_write("\n");
        return;
    }
    int rc = task_kill(tid, cur_uid);
    if (rc == 0) {
        char msg[140]; msg[0] = 0;
        xcat(msg, sizeof(msg), trs("ended pid ", "已结束 PID "));
        xcat(msg, sizeof(msg), nb);
        tm_set_status(msg);
        ser_write("TM:kill ok tid="); ser_write(nb); ser_write("\n");
    } else {
        tm_set_status(trs("end failed", "结束失败"));
        char rb[12]; rb[0] = 0; xnum(rb, sizeof(rb), (uint32_t)rc);
        ser_write("TM:kill fail tid="); ser_write(nb);
        ser_write(" rc="); ser_write(rb); ser_write("\n");
    }
    tm_refresh();
}

static void tm_end_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    tm_end_task();
}

static int tm_key(int code, void *ud) {
    (void)ud;
    if (!tm_active) return 0;
    if (code == 27) { gui_taskmgr_close_all(); return 1; }          /* Esc */
    if (code == KB_DOWN) {
        if (sel < nr - 1) { sel++; tm_update_status(); gui_mark_dirty(tm_body); }
        return 1;
    }
    if (code == KB_UP) {
        if (sel > 0) { sel--; tm_update_status(); gui_mark_dirty(tm_body); }
        return 1;
    }
    if (code == 0x7f || code == 0x0d) { tm_end_task(); return 1; }   /* Del / Enter */
    return 0;
}

static void tm_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_taskmgr_close_all();
}

/* ---- 打开 / 关闭 --------------------------------------------------------- */

void gui_taskmgr_close_all(void) {
    if (tm_inst_id) { inst_unregister(tm_inst_id); tm_inst_id = 0; }
    if (tm_root) { b_remove(tm_root); tm_root = 0; }
    tm_active = 0;
    tm_body = tm_strip = tm_status = 0;
    nr = sel = 0;
    gui_set_key_hook(0, 0);
}

void gui_taskmgr_open(const char *path) {
    (void)path;
    gui_taskmgr_close_all();

    tm_refresh();

    block_id root_id = gui_root_block()->id;
    blk_spec root = tm_panel(LAYER_WORK, TM_BODY_W + TM_PAD * 2,
                             TM_BODY_H + 96, 1);
    root.pad_l = TM_PAD; root.pad_r = TM_PAD;
    root.pad_t = TM_PAD; root.pad_b = TM_PAD; root.gap = TM_PAD;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    tm_root = b_column(root_id, &root);
    block *pr = btable_get(tm_root);
    gui_set_pos(pr, 80, 60);
    pr->st.corner_radius = 16;
    ui_z_front(pr);

    /* 标题条。 */
    blk_spec title = tm_panel(LAYER_WORK, TM_BODY_W, 16, 0);
    title.role_bg = ROLE_TITLE; title.role_fg = ROLE_TITLE_FG; title.bg = INHERIT_COLOR;
    title.align_cross = XALN_STRETCH;
    block_id ibar = b_row(tm_root, &title);
    {
        block_id ttid = b_text(ibar, 0, trs("Task Manager", "任务管理器"));
        block *ttb = btable_get(ttid);
        if (ttb && gui_active_style()->bold_title) ttb->font_bold = 1;
    }
    gui_tbar_t tbar;
    gui_tbar_dots(ibar, &title, 16, tm_close_click, 0, 1, &tbar);

    /* 水位条带。 */
    blk_spec strip = tm_panel(LAYER_WORK, TM_BODY_W, 34, 0);
    strip.bg = INHERIT_COLOR; strip.render = tm_strip_render;
    strip.focusable = 1;
    tm_strip = b_rect(tm_root, &strip);

    /* 进程主表。 */
    blk_spec body = tm_panel(LAYER_WORK, TM_BODY_W, TM_BODY_H, 0);
    body.render = tm_body_render;
    body.focusable = 1;
    body.grow = 1;
    body.align_cross = XALN_STRETCH;
    body.on_click = tm_body_click;
    tm_body = b_rect(tm_root, &body);

    /* 底部：结束进程 + 状态。 */
    blk_spec brow = tm_panel(LAYER_WORK, TM_BODY_W, 22, 0);
    brow.bg = INHERIT_COLOR; brow.gap = 4;
    block_id br = b_row(tm_root, &brow);
    blk_spec bp = tm_panel(LAYER_WORK, 96, 22, 1);
    bp.role_bg = ROLE_PANEL;
    bp.corner_tl = bp.corner_tr = bp.corner_bl = bp.corner_br = 8;
    bp.on_click = tm_end_click;
    b_button(br, &bp, trs("End Task", "结束进程"));

    blk_spec st = tm_panel(LAYER_WORK, TM_BODY_W, 16, 0);
    st.anchor = ANC_B;
    st.align_cross = XALN_STRETCH;
    xcopy(tm_status_buf, sizeof(tm_status_buf),
          trs("select a process", "选中进程后点结束进程"));
    tm_status = b_text(tm_root, &st, tm_status_buf);

    layout_run();
    tm_active = 1;
    gui_set_key_hook(tm_key, 0);
    tm_inst_id = inst_register(INST_KIND_TM, tm_root,
                               trs("Task Manager", "任务管理器"), 0, 0);
    {
        char ibuf[12]; ibuf[0] = 0;
        xnum(ibuf, sizeof(ibuf), tm_inst_id);
        ser_write("TM:inst="); ser_write(ibuf); ser_write("\n");
    }
    /* 注册自身之后再刷一次快照：本窗口自己的 registry 会话也要进表。 */
    tm_refresh();
    {
        char nbuf[12], sbuf[12]; nbuf[0] = sbuf[0] = 0;
        xnum(nbuf, sizeof(nbuf), (uint32_t)nr);
        xnum(sbuf, sizeof(sbuf), (uint32_t)sel);
        ser_write("TM:open nr="); ser_write(nbuf);
        ser_write(" sel="); ser_write(sbuf); ser_write("\n");
    }
    /* 逐行串口打点供回归探针回验（pid/src/ring/name）。 */
    for (int i = 0; i < nr; i++) {
        const tm_row_t *r = &rows[i];
        char b[12]; b[0] = 0; xnum(b, sizeof(b), (uint32_t)r->tid);
        ser_write("TM:row pid="); ser_write(b);
        ser_write(" src="); ser_putc(r->src ? '1' : '0');
        ser_write(" ring="); ser_putc(r->ring ? '3' : '0');
        ser_write(" name="); ser_write(r->name);
        ser_write("\n");
    }
    gui_mark_dirty_union(pr, pr->x, pr->y, pr->w, pr->h);
}

int gui_taskmgr_active(void) { return tm_active; }
int  (*gui_tm_key_fn(void))(int code, void *ud) { return tm_key; }

/* 只读探针：返回任务管理器根块几何（z 序/拖拽取证用，不置 z、不排序）。 */
void tm_probe_rects(int *x, int *y, int *w, int *h) {
    block *b = btable_get(tm_root);
    if (x) *x = b ? b->x : 0;
    if (y) *y = b ? b->y : 0;
    if (w) *w = b ? b->w : 0;
    if (h) *h = b ? b->h : 0;
}
