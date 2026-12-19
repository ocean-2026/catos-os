/*
 * bootui.c -- v2.88 开机动画 + 登录界面（块树 + anim 内容动画）。
 *
 * 触发范围（见 docs/developer/93-设计规格/gui/开机动画与登录界面-v2.88.md）：
 *   - 仅无参 `gui` / `desktop`（chrome.c gui_shell_cmd 无参分支）走
 *     「开机动画 → 登录界面 → 桌面」；任何 `gui <probe>` 带参探针在上方分派，不经过这里。
 *   - 探针：`gui boot-anim run|<N>|reduced`、`gui login run|hold|hold-err|hold-typed`。
 *
 * 开机动画：84 帧（帧内 anim_tick=16ms，墙钟每帧 >= 1 tick），背景 48 条静态色带，
 * 舞台 7 个动画叶子（底片/字标/副标/旋转指示/进度条/百分比/描述行）走 anim 机
 * ENTER_A / ENTER_Y + stagger；进度为帧号函数 p(f)。reduced-motion（设置页「动画」
 * 开关 = off）直接落终态只提交 1 帧。
 *
 * 登录界面：常驻 key hook（可打印字符/退格/Enter/Tab/方向键；Esc 返回 0 交默认退出），
 * 空口令账户（root 默认）Enter 直通；有口令走 user_check_pw；失败 = 错误行 + 清空
 * 口令 + 卡片横向 shake（10 帧位移表）；成功 = gui_session_login() 切会话身份。
 */
#include "gui/gui.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "display.h"
#include "gfx24.h"
#include "render.h"
#include "rtc.h"
#include "task.h"
#include "keyboard.h"
#include "lang.h"
#include "user.h"
#include "cdeconf.h"
#include "serial_log.h"
#include "catos_version.h"
#include "kstring.h"
#include <stdint.h>
#include <stddef.h>

/* shell.c / settings.c 跨模块接口（v2.88 新增，声明在 gui_int.h） */
extern int gui_anim_pref_on(void);
extern int gui_session_uid(void);
extern int gui_session_login(const char *name);

/* ---- 品牌调色（开机/登录为固定深色品牌画面，强调色跟随活动 token） ---- */
/* v2.89 视觉精修：底色向桌面中性灰（TOK_DARK bg 0x1E1E26）靠拢，与桌面背景一致；
 * 不再使用深蓝黑渐变。 */
#define BU_BG_TOP   0x1E1E26u
#define BU_BG_BOT   0x1E1E26u
#define BU_BG_TRACK 0x27324Au
#define BU_CARD     0x1B2333u
#define BU_FIELD    0x111826u
#define BU_TEXT     0xF2F5FAu
#define BU_MUTED    0x8C97ADu
#define BU_DIM      0x7E8AA0u
#define BU_RED      0xFF6B6Bu
#define BU_WHITE    0xFFFFFFu

#define BU_BOOT_FRAMES 84
#define BU_MAX_ACCT    8
#define BU_SHAKE_N     10
static const int8_t bu_shake_tab[BU_SHAKE_N] = { -12, 10, -8, 6, -4, 3, -2, 1, 0, 0 };

/* ======================== 小工具 ======================== */

static int bu_streq(const char *a, const char *b) {
    if (!a || !b) return 0;
    int i = 0;
    for (; a[i] && b[i]; i++) if (a[i] != b[i]) return 0;
    return a[i] == b[i];
}

static void bu_copy(char *d, int cap, const char *s) {
    int i = 0;
    if (!d || cap <= 0) return;
    if (s) for (; s[i] && i < cap - 1; i++) d[i] = s[i];
    d[i] = 0;
}

static void bu_dec(uint32_t v) {
    char b[12]; int o = 0;
    if (v == 0) { ser_putc('0'); return; }
    while (v && o < 11) { b[o++] = (char)('0' + v % 10); v /= 10; }
    while (o > 0) ser_putc(b[--o]);
}

static int bu_append_int(char *d, int o, int v, int pad) {
    char t[12]; int n = 0;
    if (v < 0) { d[o++] = '-'; v = -v; }
    if (v == 0) t[n++] = '0';
    while (v > 0 && n < 11) { t[n++] = (char)('0' + v % 10); v /= 10; }
    while (n < pad) t[n++] = '0';
    while (n > 0) d[o++] = t[--n];
    return o;
}

static uint32_t bu_lerp_rgb(uint32_t a, uint32_t b, int t1000) {
    if (t1000 < 0) t1000 = 0;
    if (t1000 > 1000) t1000 = 1000;
    uint32_t r = ((a >> 16) & 255u) * (uint32_t)(1000 - t1000) / 1000u + ((b >> 16) & 255u) * (uint32_t)t1000 / 1000u;
    uint32_t g = ((a >> 8) & 255u) * (uint32_t)(1000 - t1000) / 1000u + ((b >> 8) & 255u) * (uint32_t)t1000 / 1000u;
    uint32_t bl = (a & 255u) * (uint32_t)(1000 - t1000) / 1000u + (b & 255u) * (uint32_t)t1000 / 1000u;
    return (r << 16) | (g << 8) | bl;
}

static uint32_t bu_accent(void) { return gui_active_style()->accent; }

static blk_spec bu_spec(uint16_t layer, int w, int h) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer;
    s.visible = 1;
    s.scale = 1;
    s.role_fg = ROLE_NONE; s.role_bg = ROLE_NONE; s.role_accent = ROLE_NONE;
    s.fg = 0; s.bg = 0; s.accent = 0;
    return s;
}

/* 固定深色品牌底 + 用户强调色（与桌面设置同一来源） */
static void bu_palette_init(void) {
    unsigned argb;
    gui_theme_set(TOK_DARK);
    if (cdeconf_accent_rgb(&argb) == 0) gui_token_set_accent((uint32_t)argb);
}

/* 全屏 48 条静态色带背景容器（无逐帧开销） */
static block_id bu_bg(block_id parent, int W, int H) {
    blk_spec s = bu_spec(LAYER_BG, W, H);
    s.anchor = ANC_L | ANC_T;
    s.px_x = 0; s.px_y = 0;
    block_id root = b_free(parent, &s);
    const int NB = 48;
    for (int i = 0; i < NB; i++) {
        int y0 = H * i / NB, y1 = H * (i + 1) / NB;
        int h = y1 - y0; if (h < 1) h = 1;
        blk_spec b = bu_spec(LAYER_BG, W, h);
        b.anchor = ANC_L | ANC_T;
        b.px_x = 0; b.px_y = (int16_t)y0;
        b.bg = bu_lerp_rgb(BU_BG_TOP, BU_BG_BOT, NB > 1 ? i * 1000 / (NB - 1) : 0);
        b_rect(root, &b);
    }
    return root;
}

/* ======================== 开机动画 ======================== */

static block_id s_boot_root, s_boot_stage;
static block_id s_boot_tile, s_boot_glyph, s_boot_word, s_boot_tag;
static block_id s_boot_spin, s_boot_prog, s_boot_pct, s_boot_cap;
static int s_boot_frame, s_boot_pct_val, s_boot_spin_val;
static char s_boot_pct_buf[8];

static void bu_glyph_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    icon_glyph_run(b, 8, bu_accent(), b->x, b->y, 4);
}

static void bu_prog_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    uint32_t acc = bu_accent();
    int w = b->w, h = b->h, r = h / 2;
    gui_fill_round_rect(b->x, b->y, w, h, r, BU_BG_TRACK);
    int fw = w * s_boot_pct_val / 100;
    if (fw > 0) {
        if (fw < h) fw = h;
        gui_fill_round_rect(b->x, b->y, fw, h, r, acc);
        int hd = h + 4;
        if (fw >= hd) gui_fill_round_rect(b->x + fw - hd + 2, b->y - 2, hd, hd, hd / 2, BU_WHITE);
    }
}

static void bu_spin_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    uint32_t acc = bu_accent();
    int cx = b->x + b->w / 2, cy = b->y + b->h / 2;
    static const int8_t dxs[8] = { 0, 7, 10, 7, 0, -7, -10, -7 };
    static const int8_t dys[8] = { -10, -7, 0, 7, 10, 7, 0, -7 };
    int hot = (s_boot_spin_val / 2) % 8;
    for (int i = 0; i < 8; i++) {
        int inten = 8 - ((hot - i + 8) % 8);       /* hot=8 -> acc, 尾点最暗 */
        if (inten < 1) inten = 1;
        uint32_t c = bu_lerp_rgb(0x2C3850u, acc, inten * 125);
        gui_fill_round_rect(cx + dxs[i] - 2, cy + dys[i] - 2, 4, 4, 2, c);
    }
}

static void bu_boot_spec_anim(blk_spec *s, uint16_t ms, uint8_t flags, int16_t dy, uint8_t a0) {
    s->anim_ms = ms;
    s->anim_ease = 3;
    s->anim_mask = (uint8_t)((flags & 1 ? 2u : 0u) | (flags & 2 ? 16u : 0u));
    s->anim_flags = flags;
    s->anim_dy = dy;
    s->anim_a0 = a0;
}

static int bu_boot_pct(int f) {
    if (f < 8) return 0;
    int span = BU_BOOT_FRAMES - 1 - 8;
    if (span < 1) span = 1;
    int p = (f - 8) * 100 / span;
    if (p > 100) p = 100;
    if (p < 0) p = 0;
    return p;
}

static void bu_boot_build(void) {
    int W = disp_w(), H = disp_h(), cx = W / 2, cy = H / 2;
    uint32_t acc = bu_accent();
    block *rb = gui_root_block();
    rb->pad_l = rb->pad_r = rb->pad_t = rb->pad_b = 0;
    rb->w = W; rb->h = H;

    s_boot_root = bu_bg(0, W, H);
    blk_spec st = bu_spec(LAYER_CONTENT, W, H);
    st.anchor = ANC_L | ANC_T;
    s_boot_stage = b_free(s_boot_root, &st);
    {
        block *sb = btable_get(s_boot_stage);
        if (sb) sb->anim_stagger = 2;       /* 32 ms / 项 */
    }

    int tileY = cy - 176; if (tileY < 20) tileY = 20;
    int wordY = cy - 72;
    int tagY = wordY + txt_font_h(4, 1) + 4;
    int progY = cy + 86;
    if (progY + 64 > H - 40) progY = H - 104;

    /* 0: 徽标底片（BLK_FREE 容器：自带圆角底/描边/阴影；ENTER_A 淡入） */
    blk_spec ts = bu_spec(LAYER_CONTENT, 88, 88);
    ts.anchor = ANC_L | ANC_T;
    ts.px_x = (int16_t)(cx - 44); ts.px_y = (int16_t)tileY;
    ts.bg = BU_CARD; ts.border_w = 1;
    ts.corner_tl = ts.corner_tr = ts.corner_br = ts.corner_bl = 24;
    ts.elevation = 3;
    bu_boot_spec_anim(&ts, 288, 2, 0, 0);          /* ENTER_A */
    s_boot_tile = b_free(s_boot_stage, &ts);

    /* 徽标猫头 64x64（scale=4，继承父 alpha） */
    blk_spec gs = bu_spec(LAYER_CONTENT, 64, 64);
    gs.anchor = ANC_HCENTER | ANC_VCENTER;
    gs.render = bu_glyph_render;
    s_boot_glyph = b_free(s_boot_tile, &gs);

    /* 1: 字标 "CatOS" 32px 粗体 */
    blk_spec ws = bu_spec(LAYER_CONTENT, 0, 0);
    ws.anchor = ANC_HCENTER | ANC_T; ws.px_y = (int16_t)wordY;
    ws.fg = BU_TEXT; ws.font_size = 4; ws.font_bold = 1;
    bu_boot_spec_anim(&ws, 288, 3, -10, 0);        /* ENTER_A + ENTER_Y */
    s_boot_word = b_text(s_boot_stage, &ws, "CatOS");

    /* 2: 副标 */
    blk_spec ag = bu_spec(LAYER_CONTENT, 0, 0);
    ag.anchor = ANC_HCENTER | ANC_T; ag.px_y = (int16_t)tagY;
    ag.fg = BU_MUTED; ag.font_size = 2;
    bu_boot_spec_anim(&ag, 192, 2, 0, 0);          /* ENTER_A */
    s_boot_tag = b_text(s_boot_stage, &ag,
                        trs("Ocean's Tools - Block Desktop", "Ocean's Tools - 块化桌面"));

    /* 3: 旋转指示 22x22 */
    blk_spec ss = bu_spec(LAYER_CONTENT, 22, 22);
    ss.anchor = ANC_L | ANC_T;
    ss.px_x = (int16_t)(cx - 160); ss.px_y = (int16_t)(progY - 8);
    ss.render = bu_spin_render;
    bu_boot_spec_anim(&ss, 192, 1, 8, 0);          /* ENTER_Y */
    s_boot_spin = b_free(s_boot_stage, &ss);

    /* 4: 进度条 240x6 */
    blk_spec ps = bu_spec(LAYER_CONTENT, 240, 6);
    ps.anchor = ANC_L | ANC_T;
    ps.px_x = (int16_t)(cx - 128); ps.px_y = (int16_t)progY;
    ps.render = bu_prog_render;
    bu_boot_spec_anim(&ps, 192, 1, 8, 0);
    s_boot_prog = b_free(s_boot_stage, &ps);

    /* 5: 百分比文本 */
    blk_spec ns = bu_spec(LAYER_CONTENT, 0, 0);
    ns.anchor = ANC_L | ANC_T;
    ns.px_x = (int16_t)(cx - 128 + 240 + 12); ns.px_y = (int16_t)(progY - 6);
    ns.fg = BU_TEXT; ns.font_size = 2; ns.font_tabular = 1;
    bu_boot_spec_anim(&ns, 192, 1, 8, 0);
    s_boot_pct = b_text(s_boot_stage, &ns, "0%");

    /* 6: 描述行 */
    blk_spec cs = bu_spec(LAYER_CONTENT, 0, 0);
    cs.anchor = ANC_HCENTER | ANC_T; cs.px_y = (int16_t)(progY + 22);
    cs.fg = BU_MUTED; cs.font_size = 2;
    bu_boot_spec_anim(&cs, 192, 3, 6, 0);
    s_boot_cap = b_text(s_boot_stage, &cs, trs("Starting up…", "正在启动…"));

    /* 底栏（静态） */
    blk_spec fs = bu_spec(LAYER_CONTENT, 0, 0);
    fs.anchor = ANC_L | ANC_B; fs.px_x = 28; fs.px_y = 22;
    fs.fg = BU_DIM; fs.font_size = 1;
    b_text(s_boot_stage, &fs, "CatOS v" CATOS_VERSION "  -  Ocean's Tools");

    (void)acc;
    (void)s_boot_glyph;
}

static void bu_boot_apply(int f) {
    s_boot_frame = f;
    s_boot_pct_val = bu_boot_pct(f);
    s_boot_spin_val = f;
    char tmp[8]; int o = 0, p = s_boot_pct_val;
    if (p >= 100) { tmp[o++] = '1'; tmp[o++] = '0'; tmp[o++] = '0'; }
    else if (p >= 10) { tmp[o++] = (char)('0' + p / 10); tmp[o++] = (char)('0' + p % 10); }
    else tmp[o++] = (char)('0' + p);
    tmp[o++] = '%'; tmp[o] = 0;
    for (int i = 0; i <= o && i < (int)sizeof(s_boot_pct_buf); i++) s_boot_pct_buf[i] = tmp[i];
    block *pb = btable_get(s_boot_pct);
    if (pb) { pb->text = s_boot_pct_buf; pb->dirty_layout = 1; gui_mark_dirty(pb->id); }
    if (s_boot_prog) gui_mark_dirty(s_boot_prog);
    if (s_boot_spin) gui_mark_dirty(s_boot_spin);
}

static int bu_tile_alpha(void) {
    block *tb = btable_get(s_boot_tile);
    if (!tb) return 0;
    return tb->alpha ? tb->alpha : 255;
}

static void bu_boot_free(void) {
    block *r = btable_get(s_boot_root);
    if (r) tree_free_subtree(r);
    s_boot_root = s_boot_stage = 0;
    s_boot_tile = s_boot_glyph = s_boot_word = s_boot_tag = 0;
    s_boot_spin = s_boot_prog = s_boot_pct = s_boot_cap = 0;
}

/* 返回 1=播完, -1=用户退出, 2=停帧（hold_f 已到，调用方自旋） */
static int bu_boot_play(int log_frames, int hold_f, int reduced) {
    int total = BU_BOOT_FRAMES;
    anim_reduced(reduced ? 1 : 0);
    bu_boot_build();
    if (reduced) {
        bu_boot_apply(total - 1);
        gui_force_next_frame();
        gui_frame();
        int a = bu_tile_alpha();
        ser_write("GUI:bootanim reduced=1 f=0 ms=0 pct="); bu_dec((uint32_t)s_boot_pct_val);
        ser_write(" a="); bu_dec((uint32_t)a);
        ser_write(" busy="); bu_dec((uint32_t)anim_busy());
        ser_write("\n");
        if (hold_f >= 0) {
            ser_write("GUI:bootanim-hold f=0 pct="); bu_dec((uint32_t)s_boot_pct_val);
            ser_write(" a="); bu_dec((uint32_t)a);
            ser_write(" busy="); bu_dec((uint32_t)anim_busy());
            ser_write(" reduced=1\n");
            return 2;
        }
        ser_write("GUI:bootanim done frames=1 pct="); bu_dec((uint32_t)s_boot_pct_val);
        ser_write(" a="); bu_dec((uint32_t)a);
        ser_write(" busy="); bu_dec((uint32_t)anim_busy());
        ser_write(" reduced=1\n");
        return 1;
    }
    layout_run();
    anim_kick_walk(btable_get(s_boot_stage));
    ser_write("GUI:bootanim start frames="); bu_dec((uint32_t)total);
    ser_write(" reduced=0\n");
    for (int f = 0; f < total; f++) {
        task_sleep_ticks(1);
        bu_boot_apply(f);
        gui_pump_input();
        gui_frame();
        if (log_frames) {
            ser_write("GUI:bootanim f="); bu_dec((uint32_t)f);
            ser_write(" ms="); bu_dec((uint32_t)f * 16u);
            ser_write(" pct="); bu_dec((uint32_t)s_boot_pct_val);
            ser_write(" a="); bu_dec((uint32_t)bu_tile_alpha());
            ser_write(" busy="); bu_dec((uint32_t)anim_busy());
            ser_write("\n");
        }
        if (hold_f >= 0 && f >= hold_f) {
            ser_write("GUI:bootanim-hold f="); bu_dec((uint32_t)f);
            ser_write(" pct="); bu_dec((uint32_t)s_boot_pct_val);
            ser_write(" a="); bu_dec((uint32_t)bu_tile_alpha());
            ser_write(" busy="); bu_dec((uint32_t)anim_busy());
            ser_write("\n");
            return 2;
        }
        if (gui_should_exit()) return -1;
    }
    ser_write("GUI:bootanim done frames="); bu_dec((uint32_t)total);
    ser_write(" pct="); bu_dec((uint32_t)s_boot_pct_val);
    ser_write(" a="); bu_dec((uint32_t)bu_tile_alpha());
    ser_write(" busy="); bu_dec((uint32_t)anim_busy());
    ser_write(" reduced=0\n");
    return 1;
}

/* ======================== 登录界面 ======================== */

static int s_login_active;
static int s_login_commit;
static int s_login_status;         /* 0=等待 1=验证通过 */
static int s_login_reduced;
static block_id s_login_root, s_login_card, s_login_field, s_login_avatar;
static block_id s_login_user_txt, s_login_sub_txt, s_login_err_txt, s_login_btn;
static block_id s_login_clock_txt, s_login_date_txt;
static int s_login_card_x, s_login_card_y;
static char s_login_pw[64];
static int s_login_pwlen;
static int s_login_acct[BU_MAX_ACCT];
static int s_login_nacct;
static int s_login_sel;
static char s_login_name[24];
static char s_login_err_buf[96];
static char s_login_clock_buf[8];
static char s_login_date_buf[64];
static char s_login_ver_buf[16];
static int s_login_tries;
static int s_login_shake_t;
static int s_login_step_n;
static int s_login_cursor_ph;
static char s_login_last_ok[24];

static void bu_avatar_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    gui_fill_round_rect(b->x, b->y, b->w, b->h, b->h / 2, bu_accent());
    icon_glyph_run(b, 8, BU_WHITE, b->x + (b->w - 48) / 2, b->y + (b->h - 48) / 2, 3);
}

static void bu_brand_glyph_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    icon_glyph_run(b, 8, BU_WHITE, b->x, b->y, 2);
}

static void bu_field_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    uint32_t acc = bu_accent();
    int x = b->x, y = b->y, w = b->w, h = b->h;
    gui_fill_round_rect(x, y, w, h, 12, acc);
    gui_fill_round_rect(x + 2, y + 2, w - 4, h - 4, 10, BU_FIELD);
    if (s_login_pwlen == 0) {
        gui_fill_rect(x + 16, y + (h - 18) / 2, 2, 18, acc);
        gui_draw_text_utf8(x + 28, y + (h - 16) / 2, trs("Enter password", "输入口令"), BU_MUTED, 1);
        return;
    }
    int step = 13;
    int maxw = w - 28;
    if (s_login_pwlen * step > maxw) step = maxw / s_login_pwlen;
    if (step < 4) step = 4;
    int dy = y + (h - 8) / 2;
    for (int i = 0; i < s_login_pwlen; i++)
        gui_fill_round_rect(x + 14 + i * step, dy, 8, 8, 4, BU_TEXT);
    if (((s_login_step_n / 5) & 1) == 0) {
        int cxp = x + 14 + s_login_pwlen * step + 2;
        if (cxp > x + w - 10) cxp = x + w - 10;
        gui_fill_rect(cxp, y + (h - 18) / 2, 2, 18, acc);
    }
}

static void bu_login_scan_accounts(void) {
    s_login_nacct = 0;
    for (int i = 0; i < MAX_USERS && s_login_nacct < BU_MAX_ACCT; i++) {
        user_rec_t *u = user_at(i);
        if (u && u->used) s_login_acct[s_login_nacct++] = i;
    }
    s_login_sel = 0;
    if (s_login_nacct <= 0) return;
    int uid = gui_session_uid();
    for (int i = 0; i < s_login_nacct; i++) {
        user_rec_t *u = user_at(s_login_acct[i]);
        if (u && (int)u->uid == uid) { s_login_sel = i; break; }
    }
}

static user_rec_t *bu_login_user(void) {
    if (s_login_nacct <= 0 || s_login_sel < 0 || s_login_sel >= s_login_nacct) return 0;
    return user_at(s_login_acct[s_login_sel]);
}

static void bu_login_refresh_user(void) {
    user_rec_t *u = bu_login_user();
    bu_copy(s_login_name, sizeof(s_login_name), u ? u->name : "?");
    block *b = btable_get(s_login_user_txt);
    if (b) {
        b->text = s_login_name;
        b->dirty_layout = 1;
        gui_mark_dirty(b->id);
    }
    int pwset = u && user_pw_is_set(u);
    b = btable_get(s_login_sub_txt);
    if (b) {
        b->text = pwset ? trs("Enter password to sign in", "输入口令以登录")
                        : trs("No password set - press Enter", "未设口令 - 按 Enter 直接登录");
        b->dirty_layout = 1;
        gui_mark_dirty(b->id);
    }
    if (s_login_field) gui_mark_dirty(s_login_field);
}

static void bu_login_set_err(const char *msg) {
    bu_copy(s_login_err_buf, sizeof(s_login_err_buf), msg ? msg : "");
    block *b = btable_get(s_login_err_txt);
    if (b) {
        b->text = s_login_err_buf;
        b->dirty_layout = 1;
        gui_mark_dirty(b->id);
    }
}

static int bu_wday(int y, int m, int d) {
    static const int t[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    if (m < 3) y -= 1;
    int idx = (m >= 1 && m <= 12) ? m - 1 : 0;
    int w = (y + y / 4 - y / 100 + y / 400 + t[idx] + d) % 7;
    if (w < 0) w += 7;
    return w;     /* 0 = Sunday */
}

static void bu_login_clock(int force) {
    rtc_time_t t;
    rtc_read(&t);
    char clk[8];
    clk[0] = (char)('0' + (t.hour / 10) % 10);
    clk[1] = (char)('0' + t.hour % 10);
    clk[2] = ':';
    clk[3] = (char)('0' + (t.minute / 10) % 10);
    clk[4] = (char)('0' + t.minute % 10);
    clk[5] = 0;
    if (force || !bu_streq(clk, s_login_clock_buf)) {
        bu_copy(s_login_clock_buf, sizeof(s_login_clock_buf), clk);
        block *b = btable_get(s_login_clock_txt);
        if (b) { b->text = s_login_clock_buf; gui_mark_dirty(b->id); }
    }
    static const char *const wd_en[7] = {"Sunday","Monday","Tuesday","Wednesday","Thursday","Friday","Saturday"};
    static const char *const wd_zh[7] = {"星期日","星期一","星期二","星期三","星期四","星期五","星期六"};
    static const char *const mo_en[12] = {"January","February","March","April","May","June","July","August","September","October","November","December"};
    int wd = bu_wday(t.year, t.month, t.day) % 7;
    char db[64]; int o = 0;
    if (lang_get() == LANG_ZH) {
        o = bu_append_int(db, o, t.year, 0); db[o++] = (char)0xE5; db[o++] = (char)0xB9; db[o++] = (char)0xB4;   /* 年 */
        o = bu_append_int(db, o, t.month, 0); db[o++] = (char)0xE6; db[o++] = (char)0x9C; db[o++] = (char)0x88; /* 月 */
        o = bu_append_int(db, o, t.day, 0); db[o++] = (char)0xE6; db[o++] = (char)0x97; db[o++] = (char)0xA5;   /* 日 */
        db[o++] = ' ';
        const char *w = wd_zh[wd];
        for (int i = 0; w[i] && o < 60; i++) db[o++] = w[i];
    } else {
        const char *w = wd_en[wd];
        for (int i = 0; w[i] && o < 30; i++) db[o++] = w[i];
        db[o++] = ','; db[o++] = ' ';
        o = bu_append_int(db, o, t.day, 0); db[o++] = ' ';
        const char *mo = mo_en[(t.month >= 1 && t.month <= 12) ? t.month - 1 : 0];
        for (int i = 0; mo[i] && o < 56; i++) db[o++] = mo[i];
        db[o++] = ' ';
        o = bu_append_int(db, o, t.year, 0);
    }
    db[o] = 0;
    if (force || !bu_streq(db, s_login_date_buf)) {
        for (int i = 0; i <= o && i < (int)sizeof(s_login_date_buf); i++) s_login_date_buf[i] = db[i];
        block *b = btable_get(s_login_date_txt);
        if (b) { b->text = s_login_date_buf; b->dirty_layout = 1; gui_mark_dirty(b->id); }
    }
}

static void bu_login_restore_card(void) {
    block *c = btable_get(s_login_card);
    if (!c) return;
    if (c->x != s_login_card_x || c->y != s_login_card_y)
        gui_set_pos(c, s_login_card_x, s_login_card_y);
}

static void bu_login_submit(void);
static void bu_login_btn_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!s_login_active) return;
    bu_login_submit();
}

static void bu_login_build(void) {
    int W = disp_w(), H = disp_h();
    uint32_t acc = bu_accent();
    block *rb = gui_root_block();
    rb->pad_l = rb->pad_r = rb->pad_t = rb->pad_b = 0;
    rb->w = W; rb->h = H;

    s_login_root = bu_bg(0, W, H);

    /* 左上品牌 */
    int by = H >= 700 ? 24 : 16;
    blk_spec gs = bu_spec(LAYER_CONTENT, 32, 32);
    gs.anchor = ANC_L | ANC_T; gs.px_x = 28; gs.px_y = (int16_t)by;
    gs.render = bu_brand_glyph_render;
    b_free(s_login_root, &gs);
    blk_spec bs = bu_spec(LAYER_CONTENT, 0, 0);
    bs.anchor = ANC_L | ANC_T; bs.px_x = 68; bs.px_y = (int16_t)(by + 2);
    bs.fg = BU_TEXT; bs.font_size = 3; bs.font_bold = 1;
    b_text(s_login_root, &bs, "CatOS");

    /* 右下版本 */
    bu_copy(s_login_ver_buf, sizeof(s_login_ver_buf), "v" CATOS_VERSION);
    blk_spec vs = bu_spec(LAYER_CONTENT, 0, 0);
    vs.anchor = ANC_R | ANC_B; vs.px_x = 28; vs.px_y = 20;
    vs.fg = BU_DIM; vs.font_size = 2;
    b_text(s_login_root, &vs, s_login_ver_buf);

    /* 顶部大时钟 + 日期 */
    int clockY = H >= 700 ? 96 : 60;
    blk_spec cs = bu_spec(LAYER_CONTENT, 0, 0);
    cs.anchor = ANC_HCENTER | ANC_T; cs.px_y = (int16_t)clockY;
    cs.fg = BU_TEXT; cs.font_size = 4; cs.font_bold = 1; cs.font_tabular = 1;
    s_login_clock_txt = b_text(s_login_root, &cs, "00:00");
    {
        blk_spec ds = bu_spec(LAYER_CONTENT, 0, 0);
        ds.anchor = ANC_HCENTER | ANC_T;
        ds.px_y = (int16_t)(clockY + txt_font_h(4, 1) + 4);
        ds.fg = BU_MUTED; ds.font_size = 2;
        s_login_date_txt = b_text(s_login_root, &ds, "");
    }

    /* 居中卡片 384x308（v2.89：高 320→308，收掉底部偏大留白；内部子块 y 不动） */
    int cardW = 384, cardH = 308;
    int cardX = (W - cardW) / 2;
    int cardY = H >= 700 ? 236 : 178;
    if (cardY + cardH > H - 32) cardY = H - 32 - cardH;
    if (cardY < clockY + 70) cardY = clockY + 70;
    s_login_card_x = cardX; s_login_card_y = cardY;
    blk_spec ks = bu_spec(LAYER_CONTENT, cardW, cardH);
    ks.anchor = ANC_L | ANC_T;
    ks.px_x = (int16_t)cardX; ks.px_y = (int16_t)cardY;
    ks.bg = BU_CARD; ks.border_w = 1; ks.elevation = 4;
    ks.corner_tl = ks.corner_tr = ks.corner_br = ks.corner_bl = 16;
    s_login_card = b_free(s_login_root, &ks);

    /* 头像 72x72 */
    blk_spec av = bu_spec(LAYER_CONTENT, 72, 72);
    av.anchor = ANC_HCENTER | ANC_T; av.px_y = 24;
    av.render = bu_avatar_render;
    s_login_avatar = b_free(s_login_card, &av);

    /* 用户名（24px 粗体，居中，自适应宽度） */
    blk_spec us = bu_spec(LAYER_CONTENT, 0, 0);
    us.anchor = ANC_HCENTER | ANC_T; us.px_y = 106;
    us.fg = BU_TEXT; us.font_size = 3; us.font_bold = 1;
    s_login_user_txt = b_text(s_login_card, &us, "root");

    /* 副标 */
    blk_spec ss = bu_spec(LAYER_CONTENT, 0, 0);
    ss.anchor = ANC_HCENTER | ANC_T; ss.px_y = 140;
    ss.fg = BU_MUTED; ss.font_size = 2;
    s_login_sub_txt = b_text(s_login_card, &ss, "");

    /* 口令框 304x38 */
    blk_spec fld = bu_spec(LAYER_CONTENT, 304, 38);
    fld.anchor = ANC_HCENTER | ANC_T; fld.px_y = 164;
    fld.render = bu_field_render;
    s_login_field = b_free(s_login_card, &fld);

    /* 错误行（保留高度，空串时不可见） */
    blk_spec es = bu_spec(LAYER_CONTENT, 0, 0);
    es.anchor = ANC_HCENTER | ANC_T; es.px_y = 208;
    es.fg = BU_RED; es.font_size = 2;
    s_login_err_txt = b_text(s_login_card, &es, "");

    /* 登录按钮 304x40 */
    blk_spec bt = bu_spec(LAYER_CONTENT, 304, 40);
    bt.anchor = ANC_HCENTER | ANC_T; bt.px_y = 238;
    bt.bg = acc;
    bt.fg = BU_WHITE; bt.font_size = 3; bt.font_bold = 1;
    bt.corner_tl = bt.corner_tr = bt.corner_br = bt.corner_bl = 12;
    bt.on_click = bu_login_btn_click;
    s_login_btn = b_button(s_login_card, &bt, trs("Sign in", "登录"));

    /* 卡片下方提示（放屏级，避免长串被卡片框裁切） */
    blk_spec hs = bu_spec(LAYER_CONTENT, 0, 0);
    hs.anchor = ANC_HCENTER | ANC_T; hs.px_y = (int16_t)(cardY + cardH + 14);
    hs.fg = BU_DIM; hs.font_size = 2;
    b_text(s_login_root, &hs,
           trs("Tab: switch user   /   Enter: sign in   /   Esc: console",
               "Tab 切换账户   /   Enter 登录   /   Esc 返回控制台"));
}


static void bu_login_cycle(int dir);
static void bu_login_submit(void);
static int  bu_login_key(int code, void *ud);

/* ---- 键盘接管：返回 1 = 已消费；Esc(27) 返回 0 交默认退出路径 ---- */
static int bu_login_key(int code, void *ud) {
    (void)ud;
    if (!s_login_active) return 0;
    if (code == 27) return 0;
    if (code == 10) { bu_login_submit(); return 1; }
    if (code == 9 || code == KB_TAB || code == KB_RIGHT || code == KB_DOWN) { bu_login_cycle(1); return 1; }
    if (code == KB_LEFT || code == KB_UP) { bu_login_cycle(-1); return 1; }
    if (code == 8) {
        if (s_login_pwlen > 0) { s_login_pwlen--; s_login_pw[s_login_pwlen] = 0; }
        if (s_login_err_buf[0]) bu_login_set_err("");
        if (s_login_field) gui_mark_dirty(s_login_field);
        return 1;
    }
    if (code >= 0x20 && code <= 0x7E) {
        if (s_login_pwlen < (int)sizeof(s_login_pw) - 1) {
            s_login_pw[s_login_pwlen++] = (char)code;
            s_login_pw[s_login_pwlen] = 0;
            if (s_login_err_buf[0]) bu_login_set_err("");
            if (s_login_field) gui_mark_dirty(s_login_field);
        }
        return 1;
    }
    return 0;
}

static void bu_login_cycle(int dir) {
    if (!s_login_active || s_login_nacct <= 1) return;
    s_login_sel = (s_login_sel + dir + s_login_nacct) % s_login_nacct;
    s_login_pwlen = 0; s_login_pw[0] = 0;
    s_login_shake_t = 0;
    bu_login_restore_card();
    bu_login_set_err("");
    bu_login_refresh_user();
    ser_write("GUI:login user="); ser_write(s_login_name); ser_write("\n");
}

static int bu_login_select_uid(int uid) {
    if (!s_login_active) return 0;
    for (int i = 0; i < s_login_nacct; i++) {
        user_rec_t *u = user_at(s_login_acct[i]);
        if (u && (int)u->uid == uid) {
            s_login_sel = i;
            s_login_pwlen = 0; s_login_pw[0] = 0;
            s_login_shake_t = 0;
            bu_login_restore_card();
            bu_login_set_err("");
            bu_login_refresh_user();
            return 1;
        }
    }
    return 0;
}

static void bu_login_submit(void) {
    user_rec_t *u = bu_login_user();
    if (!u) return;
    int need = user_pw_is_set(u);
    int ok = (!need) ? 1 : (user_check_pw(u, s_login_pw) == 0);
    if (ok) {
        s_login_status = 1;
        bu_copy(s_login_last_ok, sizeof(s_login_last_ok), u->name);
        ser_write("GUI:login ok user="); ser_write(u->name);
        ser_write(" typed="); bu_dec(s_login_pwlen > 0 ? 1u : 0u);
        ser_write(" pwset="); bu_dec((uint32_t)need);
        ser_write("\n");
        bu_login_set_err("");
        if (s_login_commit) gui_session_login(u->name);
        return;
    }
    s_login_tries++;
    bu_login_set_err(trs("Incorrect password - try again", "口令错误，请重试"));
    s_login_pwlen = 0; s_login_pw[0] = 0;
    if (s_login_field) gui_mark_dirty(s_login_field);
    if (!s_login_reduced) {
        s_login_shake_t = BU_SHAKE_N;
        ser_write("GUI:login shake=1\n");
    }
    ser_write("GUI:login fail user="); ser_write(u->name);
    ser_write(" tries="); bu_dec((uint32_t)s_login_tries);
    ser_write(" reduced="); bu_dec((uint32_t)s_login_reduced);
    ser_write("\n");
}

static int bu_login_open(int commit, int reduced) {
    s_login_commit = commit;
    s_login_reduced = reduced;
    s_login_status = 0;
    s_login_pwlen = 0; s_login_pw[0] = 0;
    s_login_err_buf[0] = 0;
    s_login_tries = 0;
    s_login_shake_t = 0;
    s_login_step_n = 0;
    s_login_cursor_ph = 0;
    s_login_clock_buf[0] = 0;
    s_login_date_buf[0] = 0;
    s_login_last_ok[0] = 0;
    bu_login_scan_accounts();
    if (s_login_nacct <= 0) return 0;
    block *rb = gui_root_block();
    rb->w = disp_w(); rb->h = disp_h();
    bu_login_build();
    bu_login_refresh_user();
    bu_login_clock(1);
    bu_login_set_err("");
    layout_run();
    gui_force_next_frame();
    gui_frame();
    s_login_active = 1;
    gui_set_key_hook(bu_login_key, 0);
    user_rec_t *u = bu_login_user();
    ser_write("GUI:login ready user="); ser_write(s_login_name);
    ser_write(" users="); bu_dec((uint32_t)s_login_nacct);
    ser_write(" pwset="); bu_dec((uint32_t)((u && user_pw_is_set(u)) ? 1 : 0));
    ser_write(" reduced="); bu_dec((uint32_t)s_login_reduced);
    ser_write("\n");
    return 1;
}

static void bu_login_close(void) {
    gui_set_key_hook(0, 0);
    s_login_active = 0;
    block *r = btable_get(s_login_root);
    if (r) tree_free_subtree(r);
    s_login_root = 0;
    s_login_card = s_login_field = s_login_avatar = 0;
    s_login_user_txt = s_login_sub_txt = s_login_err_txt = s_login_btn = 0;
    s_login_clock_txt = s_login_date_txt = 0;
    s_login_status = 0;
    s_login_pwlen = 0; s_login_pw[0] = 0;
    s_login_shake_t = 0;
}

static void bu_login_step(void) {
    gui_pump_input();
    s_login_step_n++;
    if ((s_login_step_n & 3) == 0) bu_login_clock(0);
    int ph = (s_login_step_n / 5) & 1;
    if (ph != s_login_cursor_ph) {
        s_login_cursor_ph = ph;
        if (s_login_field) gui_mark_dirty(s_login_field);
    }
    if (s_login_shake_t > 0) {
        int idx = BU_SHAKE_N - s_login_shake_t;
        if (idx < 0) idx = 0;
        if (idx >= BU_SHAKE_N) idx = BU_SHAKE_N - 1;
        block *c = btable_get(s_login_card);
        if (c) gui_set_pos(c, s_login_card_x + (int)bu_shake_tab[idx], s_login_card_y);
        s_login_shake_t--;
        if (s_login_shake_t == 0) bu_login_restore_card();
    }
    gui_frame();
}

/* ---- 无参 gui/desktop 的主流程：开机动画 → 登录界面；1 = 继续进桌面，0 = 退出 ---- */
int gui_boot_login_flow(void) {
    int reduced = !gui_anim_pref_on();
    bu_palette_init();
    anim_reduced(reduced ? 1 : 0);
    /* v2.89：开机动画阶段隐藏鼠标指针；进登录界面前恢复（登录/桌面保留指针）。 */
    gfx24_pointer_suppress(1);
    int rc = bu_boot_play(0, -1, reduced);
    bu_boot_free();
    gfx24_pointer_suppress(0);
    if (rc < 0 || gui_should_exit()) return 0;
    if (!bu_login_open(1, reduced)) {
        ser_write("GUI:login no-account\n");
        return 0;
    }
    while (!s_login_status) {
        if (gui_should_exit()) { bu_login_close(); return 0; }
        bu_login_step();
        task_sleep_ticks(1);
    }
    char nm[24];
    bu_copy(nm, sizeof(nm), s_login_last_ok);
    bu_login_close();
    ser_write("GUI:login enter user="); ser_write(nm); ser_write("\n");
    gui_force_next_frame();
    return 1;
}

/* ======================== 探针 ======================== */

static int bu_probe_enter(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        con_set_gui_mode(0);
        return 0;
    }
    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();
    return 1;
}

static void bu_probe_leave(void) {
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

void gui_probe_bootanim(const char *mode) {
    if (!bu_probe_enter()) { ser_write("GUI:bootanim mode-fail\n"); return; }
    bu_palette_init();
    int reduced = 0, hold_f = -1;
    if (mode && mode[0]) {
        if (mode[0] == 'r' && mode[1] == 'e') reduced = 1;
        else if (mode[0] >= '0' && mode[0] <= '9') {
            const char *p = mode; hold_f = 0;
            while (*p >= '0' && *p <= '9') { hold_f = hold_f * 10 + (*p - '0'); p++; }
            if (hold_f >= BU_BOOT_FRAMES) hold_f = BU_BOOT_FRAMES - 1;
        }
    }
    int rc = 0;
    /* v2.89：探针停帧截图同样隐藏指针（hold 自旋期间保持隐藏）。 */
    gfx24_pointer_suppress(1);
    rc = bu_boot_play(1, hold_f, reduced);
    if (rc == 2) { for (;;) task_sleep_ticks(6); }
    bu_boot_free();
    gfx24_pointer_suppress(0);
    bu_probe_leave();
}

static void bu_inject_str(const char *s) {
    for (; s && *s; s++) gui_inject_key((unsigned char)*s);
}

static int bu_mk_temp_user(const char *name, int uid, const char *pw) {
    if (user_by_name(name)) user_del(name);
    if (user_add(name, uid, 0, "/", "/bin/shell.ce", 0) != 0) return 0;
    if (pw) user_set_pw(name, pw);
    return 1;
}

static void bu_pcase(const char *name, int ok) {
    ser_write("GUI:login-case "); ser_write(name); ser_write(ok ? " PASS" : " FAIL");
}

void gui_probe_login(const char *mode) {
    if (!bu_probe_enter()) { ser_write("GUI:login mode-fail\n"); return; }
    bu_palette_init();
    int reduced = !gui_anim_pref_on();
    anim_reduced(reduced ? 1 : 0);

    if (mode && mode[0] == 'h' && mode[1] == 'o') {
        int do_err = bu_streq(mode, "hold-err");
        int do_typed = bu_streq(mode, "hold-typed");
        if (do_err) {
            int made = bu_mk_temp_user("kitest", 95, "cat123");
            ser_write("GUI:login-hold setup="); bu_dec((uint32_t)made); ser_write("\n");
        }
        if (!bu_login_open(0, reduced)) {
            ser_write("GUI:login-hold fail open=0\n");
            bu_probe_leave();
            return;
        }
        if (do_err) {
            bu_login_select_uid(95);
            bu_inject_str("wrong");
            gui_inject_key(10);
            bu_login_step();
            bu_login_step();     /* 停在 shake 中段（错误行可见） */
        } else if (do_typed) {
            bu_inject_str("cat123");
            bu_login_step();
            bu_login_step();
        } else {
            bu_login_step();
        }
        ser_write("GUI:login-hold user="); ser_write(s_login_name);
        ser_write(" pwlen="); bu_dec((uint32_t)s_login_pwlen);
        ser_write(" err="); bu_dec((uint32_t)(s_login_err_buf[0] ? 1u : 0u));
        ser_write(" tries="); bu_dec((uint32_t)s_login_tries);
        ser_write(" shake="); bu_dec((uint32_t)s_login_shake_t);
        ser_write(" reduced="); bu_dec((uint32_t)reduced);
        ser_write("\n");
        for (;;) task_sleep_ticks(6);
    }

    /* ---- run：登录交互自检 ---- */
    int all_ok = 1;
    int created_kitest = 0, created_open = 0;

    /* case 1: 空口令账户 Enter 直通（优先 root） */
    user_rec_t *r = user_by_name("root");
    int c1_ok = 0, c1_pwset = -1, c1_uid = -1;
    if (r && !user_pw_is_set(r)) {
        if (bu_login_open(1, reduced)) {
            bu_login_select_uid(0);
            gui_force_next_frame(); gui_frame();
            gui_inject_key(10);
            c1_ok = (s_login_status == 1 && gui_session_uid() == 0);
            c1_uid = gui_session_uid();
            bu_login_close();
        }
    } else {
        /* root 已设口令：用临时空口令账户验证同一路径 */
        if (bu_mk_temp_user("kiopen", 96, 0)) {
            created_open = 1;
            if (bu_login_open(1, reduced)) {
                bu_login_select_uid(96);
                gui_force_next_frame(); gui_frame();
                gui_inject_key(10);
                c1_ok = (s_login_status == 1 && gui_session_uid() == 96);
                c1_uid = gui_session_uid();
                bu_login_close();
            }
        }
    }
    c1_pwset = created_open ? 0 : (r ? (user_pw_is_set(r) ? 1 : 0) : -1);
    bu_pcase("empty-enter", c1_ok);
    ser_write(" ok="); bu_dec((uint32_t)(c1_ok ? 1u : 0u));
    ser_write(" pwset="); bu_dec((uint32_t)(c1_pwset < 0 ? 9 : c1_pwset));
    ser_write(" uid="); bu_dec((uint32_t)(c1_uid < 0 ? 0 : c1_uid));
    ser_write("\n");
    if (!c1_ok) all_ok = 0;

    /* case 2/3: 临时带口令账户 kitest 错口令 → shake → 正确口令 → 会话切换 */
    int made = bu_mk_temp_user("kitest", 95, "cat123");
    if (made) created_kitest = 1;
    int c2_ok = 0, c3_ok = 0, cshake_ok = 0;
    int c2_tries = 0, c2_err = 0, c2_clear = 0, c2_shake = 0, c2_status = 0;
    int c3_uid = -1, c3_status = 0;
    if (made && bu_login_open(1, reduced)) {
        bu_login_select_uid(95);
        gui_force_next_frame(); gui_frame();
        bu_inject_str("wrong");
        gui_inject_key(10);
        c2_status = s_login_status;
        c2_tries = s_login_tries;
        c2_err = s_login_err_buf[0] ? 1 : 0;
        c2_clear = (s_login_pwlen == 0) ? 1 : 0;
        c2_shake = s_login_shake_t;
        c2_ok = (c2_status == 0 && c2_tries == 1 && c2_err == 1 && c2_clear == 1 &&
                 (reduced ? (c2_shake == 0) : (c2_shake == BU_SHAKE_N)));
        bu_pcase("wrong-pw", c2_ok);
        ser_write(" status="); bu_dec((uint32_t)c2_status);
        ser_write(" tries="); bu_dec((uint32_t)c2_tries);
        ser_write(" err="); bu_dec((uint32_t)c2_err);
        ser_write(" cleared="); bu_dec((uint32_t)c2_clear);
        ser_write(" shake="); bu_dec((uint32_t)c2_shake);
        ser_write(" reduced="); bu_dec((uint32_t)reduced);
        ser_write("\n");

        /* shake 收敛：泵步进直到 shake 结束，卡片回正位 */
        int guard = 0;
        while (s_login_shake_t > 0 && guard < 80) {
            bu_login_step();
            task_sleep_ticks(1);
            guard++;
        }
        block *cb = btable_get(s_login_card);
        int settled = (cb && cb->x == s_login_card_x && cb->y == s_login_card_y);
        cshake_ok = (s_login_shake_t == 0 && settled && s_login_status == 0);
        bu_pcase("shake-settle", cshake_ok);
        ser_write(" steps="); bu_dec((uint32_t)guard);
        ser_write(" back="); bu_dec((uint32_t)(settled ? 1u : 0u));
        ser_write(" status="); bu_dec((uint32_t)s_login_status);
        ser_write("\n");

        /* 继续输入应清错误行（清错） */
        bu_inject_str("cat123");
        int err_cleared_on_edit = (s_login_err_buf[0] == 0) ? 1 : 0;
        gui_inject_key(10);
        c3_status = s_login_status;
        c3_uid = gui_session_uid();
        c3_ok = (err_cleared_on_edit == 1 && c3_status == 1 && c3_uid == 95);
        bu_pcase("right-pw", c3_ok);
        ser_write(" ok="); bu_dec((uint32_t)c3_status);
        ser_write(" uid="); bu_dec((uint32_t)(c3_uid < 0 ? 0 : c3_uid));
        ser_write(" edit-clear="); bu_dec((uint32_t)err_cleared_on_edit);
        ser_write("\n");
        bu_login_close();
    } else {
        bu_pcase("wrong-pw", 0); ser_write(" setup=0\n");
        bu_pcase("shake-settle", 0); ser_write("\n");
        bu_pcase("right-pw", 0); ser_write(" setup=0\n");
    }
    if (!c2_ok || !cshake_ok || !c3_ok) all_ok = 0;

    /* case 4: Tab 切换账户往返 */
    int c4_ok = 0, c4_changed = 0, c4_back = 0, c4_users = 0;
    if (bu_login_open(0, reduced)) {
        c4_users = s_login_nacct;
        bu_login_select_uid(0);
        char before[24]; bu_copy(before, sizeof(before), s_login_name);
        gui_inject_key(KB_TAB);
        c4_changed = !bu_streq(before, s_login_name);
        for (int i = 1; i < s_login_nacct; i++) gui_inject_key(KB_TAB);
        c4_back = bu_streq(before, s_login_name);
        c4_ok = (c4_users >= 2 && c4_changed && c4_back);
        bu_login_close();
    }
    bu_pcase("tab-switch", c4_ok);
    ser_write(" users="); bu_dec((uint32_t)c4_users);
    ser_write(" changed="); bu_dec((uint32_t)c4_changed);
    ser_write(" roundtrip="); bu_dec((uint32_t)c4_back);
    ser_write("\n");
    if (!c4_ok) all_ok = 0;

    /* 清理：删临时账户，会话回 root */
    if (created_kitest) {
        user_del("kitest");
        user_save();
    }
    if (created_open) {
        user_del("kiopen");
        user_save();
    }
    gui_session_login("root");
    int cok = (gui_session_uid() == 0);
    bu_pcase("cleanup", cok);
    ser_write(" uid="); bu_dec((uint32_t)gui_session_uid());
    ser_write("\n");

    ser_write("GUI:login probe "); ser_write(all_ok ? "PASS" : "FAIL");
    ser_write(" reduced="); bu_dec((uint32_t)reduced);
    ser_write("\n");
    bu_probe_leave();
}
