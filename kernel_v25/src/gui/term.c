/*
 * term.c -- BLK_TERM 多会话块内终端（规格 §7 组件层）。
 *
 * 每个会话独立持有：当前目录、200 行回看环、历史环、单行编辑缓冲。
 * vc_backend 复用 shell.c 全部内置：命令行经 shell_ssh_exec_line 提交，
 * 输出经 tee 捕获进本会话行环，不直写真实控制台；执行前把全局 cwd 切到
 * 会话目录，执行后回读。行编辑 Left/Right/Home/End/Backspace/Up/Down；
 * Tab 不补全。输出侧剥离 SGR 与其余转义序列（不画 `?`）。Ctrl+N 新建，
 * Esc 只关当前会话；重开会话清空回看环/历史/输入行，仅保留该槽位的
 * 工作目录（cwd）。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "fs.h"
#include "lang.h"       /* i18n 第一刀：标题/状态/错误 trs 内联对 */
#include "keyboard.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"  /* memset() decl; <string.h> pulls host glibc headers */
#include "kvheap.h"   /* terms 池走堆（P4-4），不进 .bss 大数组 */

/* shell.c 远程命令执行入口：复用同一套内置分发，输出经 tee 捕获到缓冲。 */
extern int shell_ssh_exec_line(const char *line, char *out, int outmax,
                                int *rc);

#define TERM_MAX   4
#define T_COLS     80
#define T_ROWS     24
#define T_RING     200
#define T_HIST     32
#define T_LINE     80
/* 体块尺寸必须含 T_PAD：t_render 从 (b->x+T_PAD,b->y+T_PAD) 起画 30 行
 * （29 回看 + 1 输入），此前少算一行与双侧 padding，输入行被画到块外。
 * 多开并排：窗口收窄到 384 宽（行缓冲仍按 T_COLS=80，超宽部分裁剪）。 */
#define T_WIN_W    384
#define T_BODY_W   (T_WIN_W - T_PAD * 2)
#define T_BODY_H   (T_ROWS * 16 + T_PAD * 2)
#define T_TITLE_H  24
#define T_STAT_H   16
#define T_PAD      4
#define TBAR_DOT_PAD_GAP 8   /* 最右圆右缘距窗口右缘（与 titlebar.c TBAR_DOT_PAD 同值） */

typedef struct {
    int       in_use;
    int       num;                      /* 展示编号 1..4；关闭不重排，空槽取最小可用 */
    block_id  root, body, status, title_blk;
    char      cwd[FS_PATH_MAX];
    char      ring[T_RING][T_COLS];
    int       ring_tail, ring_n;
    char      hist[T_HIST][T_LINE];
    int       hist_n;
    int       hist_idx;
    char      line[T_LINE];
    char      title_buf[32];            /* b_text 只存指针：标题/状态必须常驻 */
    char      status_buf[T_COLS];
    int       len, pos;
    int       view_top;                 /* 回看：首行逻辑行号（ring 下标） */
    int       follow;                   /* 1 = 贴底跟随新输出；0 = 回看位置固定 */
    uint32_t  inst_id;                  /* registry 登记句柄，0 = 未登记（P4-b） */
} term_t;

/* 实例池走堆（P4-4）：4 个 term_t（含行环/历史环约 76KB）kvmalloc 一次性分配，
 * 不进 .bss 大数组；terms 仅为堆指针标量。懒初始化，分配失败降级（不开新槽）。 */
static term_t *terms = 0;
/* P4-b：不再另存私有 active 下标；活跃身份只读 registry inst_active()（04-C3.3 F-1）。 */

static int terms_ensure(void) {
    if (terms) return 1;
    terms = kvmalloc(sizeof(term_t) * TERM_MAX, 16);
    if (!terms) return 0;
    memset(terms, 0, sizeof(term_t) * TERM_MAX);
    return 1;
}

/* 取址器：只取址、不分配（04-C5：getter 与合成路径都不得分配）。池未分配 ⇒ 返回 0，
 * 所有只读访问器据此返回空值，是明确契约，不是"自愈"。分配只允许发生在
 * gui_term_open 的唯一创建点。所有访问器经此取址，不直接 terms[i]。 */
static term_t *t_at(int i) {
    if (!terms) return 0;
    if (i < 0 || i >= TERM_MAX) return 0;
    return &terms[i];
}

/* 活跃实例只读 registry：inst_active()->focus_ud 即当前钩子归属的 term_t*（04-C3.3 F-1/F-3）。 */
static term_t *t_active_inst(void) {
    const inst_rec_t *a = inst_active();
    return a ? (term_t *)a->focus_ud : 0;
}

/* ---- 小字符串助手 ------------------------------------------------------ */

static int strcmp_(const char *a, const char *b);

static void t_ser_dec(uint32_t v) {
    char buf[12]; int n = 0;
    if (v == 0) { ser_putc('0'); return; }
    while (v) { buf[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(buf[--n]);
}
static int t_len(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void t_num(char *d, int cap, int v) {
    char tmp[12]; int n = 0;
    if (v <= 0) tmp[n++] = '0';
    while (v > 0) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    int o = t_len(d);
    while (n && o < cap - 1) d[o++] = tmp[--n];
    d[o] = 0;
}
static void t_copy(char *d, int cap, const char *s) {
    int n = t_len(s); if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
}
static void t_cat(char *d, int cap, const char *s) {
    int o = t_len(d); int n = t_len(s);
    for (int i = 0; i < n && o < cap - 1; i++) d[o++] = s[i];
    d[o] = 0;
}
static void t_trim(char *s) {
    int n = t_len(s), l = 0, r = n - 1;
    while (l < n && (s[l] == ' ' || s[l] == '\t')) l++;
    while (r >= l && (s[r] == ' ' || s[r] == '\t')) r--;
    for (int i = 0; i <= r - l; i++) s[i] = s[l + i];
    s[r - l + 1] = 0;
}

/* ---- 行环后端（vc_backend：只写本会话缓冲，不碰真实控制台） ------------- */

/* 捕获输出入环：剥离 ESC 序列（SGR 等）与 \r / 其余 C0 控制字符，
 * 换行拆行；超宽截断，不做换行折叠。 */
static void t_ring_push(term_t *t, const char *text) {
    const char *p = text;
    while (*p) {
        int o = 0;
        while (*p && *p != '\n') {
            if ((unsigned char)*p == 0x1B) {  /* 转义序列：跳到终止字母 */
                p++;
                if (*p == '[') {
                    p++;
                    while (*p && !((*p >= 'A' && *p <= 'Z') ||
                                    (*p >= 'a' && *p <= 'z'))) p++;
                }
                if (*p) p++;
                continue;
            }
            if (*p == '\r') { p++; continue; }
            /* v2.83 T-05：char 有符号，>=0x80 的 UTF-8 字节会被判成控制字符丢掉。 */
            if ((unsigned char)*p < 0x20) { p++; continue; }
            if (o < T_COLS - 1) t->ring[t->ring_tail][o++] = *p;
            p++;
        }
        t->ring[t->ring_tail][o] = 0;
        for (int k = o; k < T_COLS; k++) t->ring[t->ring_tail][k] = 0;
        t->ring_tail = (t->ring_tail + 1) % T_RING;
        if (t->ring_n < T_RING) t->ring_n++;
        if (*p == '\n') p++;
    }
}

static void t_ring_clear(term_t *t) { t->ring_n = 0; t->ring_tail = 0; }

static const char *t_ring_at(term_t *t, int logical) {
    if (logical < 0 || logical >= t->ring_n) return "";
    return t->ring[(t->ring_tail - t->ring_n + logical + T_RING) % T_RING];
}

/* 可见输出行数（不含底行输入）。 */
static int t_show_rows(void) { return T_ROWS - 1; }

/* 首行可落的最大逻辑行号。 */
static int t_max_top(term_t *t) {
    int m = t->ring_n - t_show_rows();
    return m < 0 ? 0 : m;
}

/* 跟随态贴到底；再把 view_top 钳进合法区间。 */
static void t_layout(term_t *t) {
    if (t->follow) t->view_top = t_max_top(t);
    if (t->view_top < 0) t->view_top = 0;
    if (t->view_top > t_max_top(t)) t->view_top = t_max_top(t);
}

static int strcmp_(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}

static void t_exec(term_t *t, const char *raw);
/* 小数字直查：之前用 num[] 倒序拼串没有 NUL 中止，t_cat 读越界会吞掉后续字符 */
static const char *t_digit(int v) {
    static const char *d[5] = { "0", "1", "2", "3", "4" };
    return (v >= 0 && v <= 4) ? d[v] : "?";
}
static int  t_key(int code, void *ud);
static int  t_wheel(int dz, void *ud);

/* ---- 内置命令 ----------------------------------------------------------- */

static void t_exec(term_t *t, const char *raw) {
    char line[T_LINE];
    t_copy(line, sizeof(line), raw);
    t_trim(line);
    if (line[0] == 0) return;

    /* 入历史环 */
    if (t->hist_n < T_HIST) t_copy(t->hist[t->hist_n], T_LINE, line);
    else {
        for (int i = 0; i < T_HIST - 1; i++)
            t_copy(t->hist[i], T_LINE, t->hist[i + 1]);
        t_copy(t->hist[T_HIST - 1], T_LINE, line);
    }
    t->hist_n = t->hist_n < T_HIST ? t->hist_n + 1 : T_HIST;
    t->hist_idx = t->hist_n;

    /* clear/cls 只清本会话行环；其余命令交 shell.c 全内置分发。 */
    if (!strcmp_(line, "clear") || !strcmp_(line, "cls")) {
        t_ring_clear(t);
        t->view_top = 0; t->follow = 1;
        return;
    }

    fs_chdir(t->cwd);                       /* 全局 cwd 对齐本会话 */
    char cap[2048];
    int rc = 0;
    shell_ssh_exec_line(line, cap, sizeof(cap), &rc);
    t_ring_push(t, cap);
    char pwd[FS_PATH_MAX];
    fs_pwd(pwd, sizeof(pwd));
    if (pwd[0]) t_copy(t->cwd, sizeof(t->cwd), pwd);
}

/* ---- 面板规格 ----------------------------------------------------------- */

static blk_spec t_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1; s.focusable = 0; s.inert = 0;
    s.role_fg = ROLE_FG; s.role_accent = ROLE_ACCENT;
    s.role_bg = ROLE_PANEL;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

/* ---- 自绘 --------------------------------------------------------------- */

static void t_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    term_t *t = (term_t *)b->usr;
    if (!t) return;
    const struct style *tok = gui_active_style();
    uint32_t fg = tok->fg, bg = tok->paper, accent = tok->accent;
    gui_fill_rect(b->x, b->y, b->w, b->h, bg);

    /* P3-b2c 判别 3：render 时刻几何取证（w/h 若为 0 则空画、行循环 0 次）。 */
    ser_write("TR:render id="); t_ser_dec((uint32_t)id);
    ser_write(" w="); t_ser_dec((uint32_t)b->w);
    ser_write(" h="); t_ser_dec((uint32_t)b->h);
    ser_write(" show_limit="); t_ser_dec((uint32_t)t_show_rows());
    ser_write("\n");

    /* 输出区：按 view_top 起画 show_limit 行；回看态固定首行，跟随态贴底。
     * 输入行恒在底行（show_limit），不随回看滚动。 */
    t_layout(t);
    int show_limit = t_show_rows();
    int first = t->view_top;
    char line[T_COLS + 2];

    for (int v = 0; v < show_limit; v++) {
        int logical = first + v;
        if (logical >= t->ring_n) break;
        const char *src = t_ring_at(t, logical);
        t_copy(line, sizeof(line), src);
        gui_draw_text_utf8(b->x + T_PAD, b->y + T_PAD + v * 16, line, fg, 1);
    }

    /* 输入行：跟随态紧跟最后一行输出；回看态钉在框底，不随输出滚走。 */
    int row = t->follow ? (t->ring_n < show_limit ? t->ring_n : show_limit)
                        : show_limit;
    char prompt[T_COLS];
    t_copy(prompt, sizeof(prompt), "");       /* Windows 风格：输入行只留 ">"，cwd 见状态行 */
    t_cat(prompt, sizeof(prompt), "> ");
    int pn = t_len(prompt);
    t_copy(line, sizeof(line), prompt);
    t_cat(line, sizeof(line), t->line);
    gui_draw_text_utf8(b->x + T_PAD, b->y + T_PAD + row * 16, line, fg, 1);

    /* 光标列按显示宽度（宽字 2 列 = 16px），不再按字节数 * 8。 */
    char pre[T_COLS]; int pk = 0;
    while (pk < t->pos && pk < T_COLS - 1) { pre[pk] = t->line[pk]; pk++; }
    pre[pk] = 0;
    int cx = b->x + T_PAD + gui_text_width_utf8(prompt) + gui_text_width_utf8(pre);
    int cy = b->y + T_PAD + row * 16;
    if (gui_caret_visible())
        gui_fill_rect(cx, cy, 2, 16, accent);
}

/* v2.90：caret 相位翻转时重绘所有在用终端的输入区（显/隐光标）。 */
void term_caret_mark(void) {
    for (int i = 0; i < TERM_MAX; i++) {
        term_t *t = t_at(i);
        if (t && t->in_use && t->body) gui_mark_dirty(t->body);
    }
}

/* 串口滚动口径：当前首行(1 起) / 总行数，供探针核验。 */
static void t_scroll_dump(term_t *t) {
    t_layout(t);
    ser_write("SCROLL:term top="); t_ser_dec((uint32_t)t->view_top + 1);
    ser_write(" total="); t_ser_dec((uint32_t)t->ring_n);
    ser_write(" follow="); t_ser_dec((uint32_t)t->follow);
    ser_write("\n");
}

static void t_update_status(term_t *t) {
    block *st = btable_get(t->status);
    if (!st) return;
    char *buf = t->status_buf;
    int used = 0;
    for (int i = 0; i < TERM_MAX; i++) { term_t *q = t_at(i); if (q && q->in_use) used++; }
    t_layout(t);
    t_copy(buf, sizeof(t->status_buf), trs("Terminal ", "终端 "));
    t_cat(buf, sizeof(t->status_buf), t_digit(t->num));
    t_cat(buf, sizeof(t->status_buf), "/");
    t_num(buf, sizeof(t->status_buf), used);
    t_cat(buf, sizeof(t->status_buf), "  ↑");
    t_num(buf, sizeof(t->status_buf), t->view_top + 1);
    t_cat(buf, sizeof(t->status_buf), "/");
    t_num(buf, sizeof(t->status_buf), t->ring_n);
    t_cat(buf, sizeof(t->status_buf), "  ");
    t_cat(buf, sizeof(t->status_buf), t->cwd);
    st->text = buf;
    gui_mark_dirty(st->id);
}

/* 标题条自绘：聚焦实例用 accent 底高亮，其余回退 bar 令牌色。 */
static void t_title_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    term_t *t = (term_t *)b->usr;
    const struct style *tok = gui_active_style();
    term_t *act = t_active_inst();
    /* v2.95: 标题条走主题 title_a→title_b 渐变（不再回落到 tok->bar 的默认灰蓝）；
     * 活动窗用 accent 平铺作聚焦指示，与其余窗口口径一致。 */
    if (t && t->in_use && t == act) {
        gui_fill_rect(b->x, b->y, b->w, b->h, tok->accent);
    } else {
        gui_fill_vgrad(b->x, b->y, b->w, b->h, tok->title_a, tok->title_b);
    }
}

/* 聚焦某实例：唯一入口 gui_focus_set 负责 registry active 位、单钩子切换、置前与补脏。
 * term 不再直接挂钩子/写私有 active（04-C3.3 F-1/F-2）。 */
static void t_focus(int idx) {
    term_t *t = t_at(idx);
    if (!t || !t->in_use || !t->inst_id) return;
    gui_focus_set(t->inst_id);
    ser_write("TERM:focus idx="); t_ser_dec((uint32_t)idx); ser_write("\n");
    ser_write("FOCUS:kind=term idx="); t_ser_dec((uint32_t)idx); ser_write("\n");
}

static void t_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    term_t *t = b ? (term_t *)b->usr : 0;
    if (!t || !t->in_use) return;
    t_focus((int)(t - terms));
}

static void t_close_inst(int idx) {
    term_t *t = t_at(idx);
    if (!t || !t->in_use) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(t->root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    uint32_t iid = t->inst_id;
    if (t->root) { b_remove(t->root); t->root = 0; }
    t->body = 0; t->status = 0; t->title_blk = 0;
    t->in_use = 0;
    t->inst_id = 0;
    if (iid) inst_unregister(iid);
    ser_write("TERM:close idx="); t_ser_dec((uint32_t)idx); ser_write("\n");
    /* 仅释放块子树；槽位内 cwd 保留，行环/历史/输入行在下次 open 时清空。 */
    /* focus 移交由唯一入口统一完成（04-C3.3 F-4）：registry 内下一个在跑实例接管；
     * 空表则清钩子。term 不再私有扫描池补位。 */
    inst_rec_t tmp[TERM_MAX];
    int n = inst_iterate(tmp, TERM_MAX);
    uint32_t next = 0;
    for (int i = 0; i < n; i++)
        if (tmp[i].kind == INST_KIND_TERM) { next = tmp[i].inst_id; break; }
    gui_focus_set(next);
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

/* ---- 打开 / 关闭 --------------------------------------------------------- */

static void t_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    term_t *t = b ? (term_t *)b->usr : 0;
    if (!t || !t->in_use) return;
    t_close_inst((int)(t - terms));
}

static void t_build(int idx) {
    term_t *t = t_at(idx);
    if (!t) return;
    block_id root_id = gui_root_block()->id;

    /* 高度 = pad + 标题 + gap + 体块 + gap + 状态 + pad（gap=pad=T_PAD）。 */
    int32_t root_h = T_TITLE_H + T_BODY_H + T_STAT_H + T_PAD * 4;
    blk_spec root = t_panel(LAYER_WORK, T_WIN_W, root_h, 1);
    root.border_w = 1;   /* P1-2：顶层窗 1px 外框，窗身与桌面分离 */
    root.pad_l = T_PAD; root.pad_r = T_PAD;
    root.pad_t = T_PAD; root.pad_b = T_PAD;
    root.gap = T_PAD;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;   /* T-09：标题栏可拖动（与 filemgr/browser/settings/notepad 对齐） */
    root.on_click = t_root_click;
    root.usr = t;
    t->root = b_column(root_id, &root);
    block *pr = btable_get(t->root);
    ui_cascade_place(pr, idx, T_WIN_W, root_h, 12);
    ui_z_front(pr);   /* z 来源 (c)：挂树时取一次本层 max+1，只赋本块 */
    ser_write("POS:term idx="); t_ser_dec((uint32_t)idx);
    ser_write(" x="); t_ser_dec((uint32_t)pr->x);
    ser_write(" y="); t_ser_dec((uint32_t)pr->y); ser_write("\n");

    blk_spec title = t_panel(LAYER_WORK, T_BODY_W, T_TITLE_H, 0);
    title.role_bg = ROLE_TITLE;
    title.role_fg = ROLE_TITLE_FG;
    title.align_cross = XALN_CENTER;
    title.align_main = ALN_SPACE_BETWEEN;   /* 左标签 + 右侧圆点组，组右缘距窗口右缘 8 */
    /* v2.83：右侧关闭钮统一成三色圆点（红关/黄最小/绿全屏），与记事本同一套
     * 几何与配色；标题条右缘已内缩根 pad_r，这里把差额补回，使最右圆右缘恒为 8。 */
    title.pad_r = TBAR_DOT_PAD_GAP - T_PAD;
    title.render = t_title_render;
    title.usr = t;
    block_id bar = b_row(t->root, &title);
    t->title_blk = bar;
    char *tt = t->title_buf;
    t_copy(tt, sizeof(t->title_buf), trs("Terminal ", "终端 "));
    t_cat(tt, sizeof(t->title_buf), t_digit(t->num));
    blk_spec ttxt = t_panel(LAYER_WORK, 0, T_TITLE_H - 4, 0);
    ttxt.role_bg = ROLE_NONE;
    ttxt.role_fg = ROLE_TITLE_FG;
    block_id ttxt_id = b_text(bar, &ttxt, tt);
    if (gui_active_style()->bold_title) {
        block *tbx = btable_get(ttxt_id);
        if (tbx) tbx->font_bold = 1;
    }
    /* 右侧三色圆点：关 / 最小化 / 全屏（几何与配色统一走 gui_tbar_dots）。 */
    gui_tbar_dots(bar, &title, T_TITLE_H, t_close_click, t, 1, 0);

    blk_spec body = t_panel(LAYER_WORK, T_BODY_W, T_BODY_H, 0);
    body.render = t_render;
    body.focusable = 1;
    body.usr = t;
    body.grow = 1;                     /* v3：终端区吸收纵向剩余高度 */
    t->body = b_rect(t->root, &body);

    blk_spec st = t_panel(LAYER_WORK, T_BODY_W, T_STAT_H, 0);
    st.anchor = ANC_B;                 /* v3：状态行贴底 */
    t->status = b_text(t->root, &st, "");
    t_update_status(t);
}

void gui_term_open(void) {
    uint32_t heap_before = kvheap_inuse_bytes();
    if (!terms_ensure()) {
        /* 堆分配失败：降级不开新槽，不崩。 */
        ser_write("TERM:oom\n");
        return;
    }
    uint32_t heap_after = kvheap_inuse_bytes();
    int idx = -1;
    for (int i = 0; i < TERM_MAX; i++) {
        term_t *q = t_at(i);
        if (q && !q->in_use) { idx = i; break; }
    }
    if (idx < 0) {
        /* 到上限：向当前聚焦实例回一行提示，不崩、不开新槽。 */
        term_t *a = t_active_inst();
        if (a && a->in_use) {
            t_ring_push(a, trs("terminal limit reached (4)", "终端已达上限（4）"));
            block *b = btable_get(a->body);
            if (b) gui_mark_dirty(b->id);
        }
        ser_write("TERM:full\n");
        return;
    }

    term_t *t = t_at(idx);
    t->in_use = 1;
    t->num = idx + 1;                       /* 空槽取最小可用号；关闭后其余编号不重排 */
    t->ring_tail = 0; t->ring_n = 0;
    t->hist_n = 0; t->hist_idx = 0;
    t->len = 0; t->pos = 0; t->line[0] = 0;
    t->view_top = 0; t->follow = 1;
    if (t->cwd[0] == 0) t_copy(t->cwd, sizeof(t->cwd), "/");
    t_ring_push(t, trs("CatOS terminal - type help",
                       "CatOS 终端 - 输入 help 查看命令"));   /* v2.92.3 P2-4: 缩短至窗宽内 */
    t_build(idx);
    /* 登记 registry（04-C2）：root/title/focus_ud 落库，owner=0 内核实例。 */
    t->inst_id = inst_register(INST_KIND_TERM, t->root, t->title_buf, t, 0);
    if (!t->inst_id) {
        /* 描述符满：半初始化子树拆除，不开新槽（04-C6.2）。 */
        if (t->root) b_remove(t->root);
        t->root = t->body = t->status = t->title_blk = 0;
        t->in_use = 0;
        ser_write("TERM:full\n");
        return;
    }
    gui_focus_set(t->inst_id);
    layout_run();
    block *pr = btable_get(t->root);
    if (pr) gui_mark_dirty_union(pr, pr->x, pr->y, pr->w, pr->h);
    ser_write("TERM:open idx="); t_ser_dec((uint32_t)idx);
    ser_write(" cwd="); ser_write(t->cwd); ser_write("\n");
    ser_write("TERM:heap bytes="); t_ser_dec(heap_after - heap_before);
    ser_write(" inuse="); t_ser_dec(heap_before);
    ser_write("/"); t_ser_dec(heap_after); ser_write("\n");
}

void gui_term_close_active(void) {
    term_t *a = t_active_inst();
    if (!a) return;
    for (int i = 0; i < TERM_MAX; i++) {
        term_t *q = t_at(i);
        if (q == a) { t_close_inst(i); return; }
    }
}

/* ---- 行编辑 ------------------------------------------------------------- */

static void t_insert(term_t *t, char c) {
    if (t->len >= T_LINE - 1) return;
    for (int i = t->len; i > t->pos; i--) t->line[i] = t->line[i - 1];
    t->line[t->pos++] = c;
    t->len++;
    t->line[t->len] = 0;
}

static void t_backspace(term_t *t) {
    if (t->pos <= 0) return;
    for (int i = t->pos - 1; i < t->len - 1; i++) t->line[i] = t->line[i + 1];
    t->len--; t->pos--;
    t->line[t->len] = 0;
}

static void t_submit(term_t *t) {
    char echo[T_COLS];
    t_copy(echo, sizeof(echo), "> ");
    t_cat(echo, sizeof(echo), t->line);
    t_ring_push(t, echo);
    t_exec(t, t->line);
    t->len = 0; t->pos = 0; t->line[0] = 0;
    t_update_status(t);
}

/* 翻页 / 滚轮：delta>0 向下、<0 向上。跟随态先脱跟随到底部再动；落在底部
 * 重新进入跟随。回看态收到新输出不跳位（见 t_layout）。 */
static void t_scroll_by(term_t *t, int delta) {
    if (t->follow) { t->follow = 0; t->view_top = t_max_top(t); }
    t->view_top += delta;
    t_layout(t);
    t->follow = (t->view_top >= t_max_top(t));
    t_update_status(t);
    block *b = btable_get(t->body);
    if (b) gui_mark_dirty(b->id);
    t_scroll_dump(t);
}

static int t_wheel(int dz, void *ud) {
    term_t *t = (term_t *)ud;
    if (!t || !t->in_use) return 0;
    t_scroll_by(t, dz > 0 ? 3 : -3);
    return 1;
}

static int t_key(int code, void *ud) {
    term_t *t = (term_t *)ud;
    if (!t || !t->in_use) return 0;
    gui_caret_poke();   /* 按键重置闪烁相位 */

    if (code == 14) { gui_term_open(); return 1; }        /* Ctrl+N 新建 */
    if (code == 27) { gui_term_close_active(); return 1; } /* Esc 只关当前 */

    switch (code) {
    case 10:  t_submit(t); break;
    case 8:   t_backspace(t); break;
    case KB_LEFT:  if (t->pos > 0) t->pos--; break;
    case KB_RIGHT: if (t->pos < t->len) t->pos++; break;
    case KB_HOME:  t->pos = 0; break;
    case KB_END:   t->pos = t->len; break;
    case KB_PGUP:  t_scroll_by(t, -t_show_rows()); break;
    case KB_PGDN:  t_scroll_by(t,  t_show_rows()); break;
    case KB_UP:
        if (t->hist_idx > 0) {
            t->hist_idx--;
            t_copy(t->line, T_LINE, t->hist[t->hist_idx]);
            t->len = t_len(t->line); t->pos = t->len;
        }
        break;
    case KB_DOWN:
        if (t->hist_idx < t->hist_n) {
            t->hist_idx++;
            if (t->hist_idx == t->hist_n) { t->line[0] = 0; t->len = 0; }
            else t_copy(t->line, T_LINE, t->hist[t->hist_idx]);
            t->len = t_len(t->line); t->pos = t->len;
        }
        break;
    default:
        if (code >= 0x20 && code <= 0x7E) t_insert(t, (char)code);
        else return 0;
    }
    block *b = btable_get(t->body);
    if (b) gui_mark_dirty(b->id);
    return 1;
}

/* ---- 探针读取口径 -------------------------------------------------------- */

int gui_term_count(void) {
    int n = 0;
    for (int i = 0; i < TERM_MAX; i++) {
        term_t *q = t_at(i);
        if (q && q->in_use) n++;
    }
    return n;
}

int gui_term_active_idx(void) {
    term_t *a = t_active_inst();
    if (!a) return -1;
    for (int i = 0; i < TERM_MAX; i++) {
        term_t *q = t_at(i);
        if (q == a) return i;
    }
    return -1;
}

void *gui_term_focus_ud(int idx) {
    term_t *t = t_at(idx);
    if (!t || !t->in_use) return 0;
    return t;
}

void gui_term_run(int i, const char *cmd) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return;
    char echo[T_COLS];
    t_copy(echo, sizeof(echo), "> ");
    t_cat(echo, sizeof(echo), cmd ? cmd : "");
    t_ring_push(t, echo);
    t_exec(t, cmd ? cmd : "");
    t_update_status(t);
}

const char *gui_term_cwd(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return "";
    return t->cwd;
}

const char *gui_term_last_line(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return "";
    return t_ring_at(t, t->ring_n - 1);
}

int gui_term_lines(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return 0;
    return t->ring_n;
}

int gui_term_scroll_top(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return 0;
    t_layout(t);
    return t->view_top;
}

/* 贴底跟随态读取（1=跟随新输出，0=回看固定）；探针摘要行直接取证，不改滚动逻辑。 */
int gui_term_follow(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return 0;
    return t->follow;
}

const char *gui_term_line(int i, int idx) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return "";
    return t_ring_at(t, idx);
}

/* ---- 多实例隔离探针读取/注入口径（不进 CE ABI） -------------------------- */

void gui_term_focus(int i) {
    if (i >= 0 && i < TERM_MAX) t_focus(i);
}

void gui_term_close_inst(int i) {
    if (i >= 0 && i < TERM_MAX) t_close_inst(i);
}

void gui_term_type(int i, const char *s) {
    term_t *t = t_at(i);
    if (!t || !t->in_use || !s) return;
    while (*s) { t_insert(t, *s); s++; }
    block *b = btable_get(t->body);
    if (b) gui_mark_dirty(b->id);
}

const char *gui_term_line_buf(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return "";
    return t->line;
}

block_id gui_term_root(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return 0;
    return t->root;
}

int gui_term_hist_n(int i) {
    term_t *t = t_at(i);
    if (!t || !t->in_use) return 0;
    return t->hist_n;
}

/* 钩子函数句柄导出：gui_focus_set 按 kind 取回（04-C3.1）；不把钩子指针存进组件私有态。 */
int  (*gui_term_key_fn(void))(int code, void *ud)  { return t_key; }
int  (*gui_term_wheel_fn(void))(int dz, void *ud) { return t_wheel; }

/* 复位（进桌面 / 退桌面时清空会话句柄，缓冲槽位保留供探针复用）。 */
void gui_term_reset(void) {
    if (terms) {
        for (int i = 0; i < TERM_MAX; i++) {
            if (terms[i].root) b_remove(terms[i].root);
            if (terms[i].inst_id) inst_unregister(terms[i].inst_id);
            terms[i].root = terms[i].body = terms[i].status = terms[i].title_blk = 0;
            terms[i].inst_id = 0;
            terms[i].in_use = 0;
        }
    }
    gui_focus_set(0);
}

/* B12: 语言切换同步——逐实例重写标题常驻缓冲与状态行，保留实例号/cwd/行环/
 * 滚动位置/聚焦态。标题文本块是标题栏首个 BLK_TEXT 子块（Close 钮为 BLK_BUTTON）。 */
void term_lang_sync(void) {
    if (!terms) return;
    for (int i = 0; i < TERM_MAX; i++) {
        term_t *t = t_at(i);
        if (!t || !t->in_use) continue;
        t_copy(t->title_buf, sizeof(t->title_buf), trs("Terminal ", "终端 "));
        t_cat(t->title_buf, sizeof(t->title_buf), t_digit(t->num));
        block *bar = btable_get(t->title_blk);
        if (bar) {
            for (block *c = bar->first_child; c; c = c->next_sibling) {
                if (c->kind == BLK_TEXT) { c->text = t->title_buf; gui_mark_dirty(c->id); break; }
            }
        }
        t_update_status(t);
    }
}
