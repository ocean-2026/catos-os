/*
 * chrome.c -- 内核内 demo 块树、shell 主循环与自检探针（规格 §10 M0）。
 *
 * v1 供给方只有内核内模块：任务栏、开始按钮占位、时钟、示例块。
 * 不做应用节点化；CE 接入留 v2。
 */
#include "gui/gui.h"
#include "gui/lnk.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "gui/svg.h"
#include "gfx24.h"
#include "display.h"
#include "render.h"
#include "rtc.h"
#include "serial_log.h"
#include "pf_rag.h"
#include "task.h"
#include "kstring.h"
#include "keyboard.h"
#include "mouse.h"
#include "fs.h"
#include "ata.h"     /* install-firstboot-1211: 目标盘存在性判定 */
#include "lang.h"       /* i18n 第一刀：菜单/标题/任务栏/状态 trs 内联对 */
#include "cdeconf.h"    /* v2.82 A1.4: /etc/cde.conf scheme -> gui token  */
#include "ce.h"         /* ce_blk_rec2_t：声明语法 img=/icon= 探针落地 */
#include "power.h"      /* R17: sys_shutdown() unified entry */
#include "boot_mode.h"  /* T-32: preview badge / first-entry notice */
#include "ro_mode.h"    /* T-31/T-32: read-only session state (delegates) */
#include "cfg.h"        /* 固定列表持久化：/etc/taskbar.cfg key=value 原子写 */

static void geom_walk(block *b);
static void gui_menu_toggle(block_id id, int32_t lx, int32_t ly);

static uint32_t s_idle_frame_tick;
static int gui_idle_step(void);
#ifdef SETTINGS_REPRO
static void rps_frame_tick(void);
#endif

static int strcmp_probe(const char *a, const char *b) {
    while (*a && *b) {
        if (*a != *b) return (unsigned char)*a - (unsigned char)*b;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

/* 前缀比较：freestanding 内核没有 strncmp。 */
static int desk_pref(const char *s, const char *p) {
    if (!s || !p) return 0;
    while (*p) { if (*s != *p) return 0; s++; p++; }
    return 1;
}

/* v2.81 isolated canvas channel (src/gui/cvchan.c). */
extern int  cvchan_self_test(void);
extern void cvchan_frame_tick(void);

int gui_cvchan_probe(void) { return cvchan_self_test(); }
void gui_cvchan_frame_tick(void) { cvchan_frame_tick(); }

/* SAK 安全模式（src/gui/sak.c）。 */
extern void gui_sak_poll(void);
extern int  gui_sak_probe(void);
extern void gui_sak_reset(void);

/* P3 声明式 ABI（src/gui/decl.c）。 */
extern int  decl_self_test(void);
extern void decl_dump_pid(int tid);
extern int  decl_ce_probe_commit(int tid, const void *recs, int n,
                                 const char *strings, int slen, uint32_t rec_size);
extern void decl_ce_probe_cleanup(int tid);
extern block_id decl_ce_probe_local_to_global(int tid, int lid);
extern int  decl_ce_probe_count(int tid);

static void split_word(const char *arg, char *word, int cap, const char **rest) {
    word[0] = 0; *rest = 0;
    if (!arg) return;
    while (*arg == ' ') arg++;
    int n = 0;
    while (*arg && *arg != ' ' && n < cap - 1) word[n++] = *arg++;
    word[n] = 0;
    while (*arg == ' ') arg++;
    *rest = arg;
}

static void xcopy_local(char *d, int cap, const char *s) {
    int n = 0; if (s) while (s[n]) n++;
    if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
}

static void ser_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (v == 0) { ser_write("0"); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

static void ser_hash(uint32_t h) {
    ser_write("0x");
    for (int i = 7; i >= 0; i--) {
        int d = (h >> (i * 4)) & 15;
        ser_putc((char)(d < 10 ? '0' + d : 'A' + d - 10));
    }
}

/* ---- demo 块树 ---------------------------------------------------------- */

static blk_spec spec_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
    blk_spec s;
    memset(&s, 0, sizeof(s));
    s.req_w = w; s.req_h = h;
    s.layer = layer; s.z = 0;
    s.visible = 1; s.focusable = 0; s.inert = 0;
    /* 按语义角色跟随活动令牌，不固化当时 RGB；切主题时整树重解析。 */
    s.role_fg = ROLE_FG; s.role_accent = ROLE_ACCENT;
    if (layer == LAYER_BG)                       s.role_bg = ROLE_BG;
    else if (layer == LAYER_CHROME || layer == LAYER_OVERLAY) s.role_bg = ROLE_BAR;
    else                                          s.role_bg = ROLE_PANEL;
    s.fg = INHERIT_COLOR; s.bg = INHERIT_COLOR; s.accent = INHERIT_COLOR;
    s.scale = 1; s.border_w = border;
    return s;
}

/* v2.92 个性化主题：前置声明（实现见 gui_theme_sync_scheme 上方）。 */
static void theme_apply_cfg_token(int skin);
static int  theme_cfg_skin(void);
static void desk_bg_render(block_id id);
static void up_start_logo_render(block_id id);

static block_id clock_row = 0;
static block_id clock_text_blk = 0;
static char clock_last[16] = "";

/* D 轮 overlay 几何：任务栏/开始按钮句柄 + 任务栏高度档（默认 32，高 48）。 */
static block_id taskbar_id = 0;
/* T-32：预览模式角标 + 首次进入一次性提示（每引导一次只弹一次）。 */
static block_id preview_badge_id = 0;
static block_id preview_note_id = 0;
static int      preview_note_shown = 0;

static void preview_note_dismiss(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *b = btable_get(id);
    if (!b) return;
    b->visible = 0;
    gui_mark_dirty(gui_root_block()->id);
    ser_write("PREVIEW:notice dismissed\n");
}
static block_id start_id   = 0;
static int      taskbar_h   = 32;

/* v2.83 需求 4：桌面可用区（扣任务栏）。全屏窗口按此铺满。 */
void gui_work_area(int *w, int *h) {
    if (w) *w = disp_w();                 /* v2.83 R16 P0：单一几何来源 */
    if (h) *h = disp_h() - taskbar_h;
}
static int      probe_tb_high = 0;
static int      probe_grow = 0;
static int      im_shrink_probe = 0;   /* T-2026-12-06-03：images 收矮取几何 */
static int      br_grow_probe = 0;     /* T-2026-12-06-04：browser 拉高取几何 */
static int      shot_term = 0;    /* 探针：打开一个终端（cascade 槽 0 → (8,8)） */   /* 探针：打开后按拖动右下角手势拉高窗口 */
static int      np_loop = 0;
static int      np_double = 0;   /* 探针：关闭请求连发两次（复现孤儿弹窗） */      /* 探针 T-06-15：notepad「改→关→save」循环次数 */
static int      np_min_probe = 0;
static int      np_dlg_shot = 0;   /* 探针 T-06-07-06：小窗 + 保存询问框几何 */
static int      np_min_hold = 0;  /* 探针：最小化后保持，供像素取证 */ /* 探针 T-06-17：点黄点最小化 + 逐帧看 vis/mined */
static int      probe_menu_tall = 0;

/* 任务栏固定列表持久化（cfg.c key=value，/etc/taskbar.cfg）；只读会话
 * （preview/ISO）降级为内存态，不写盘、不假报成功，并给出串口/控制台提示。 */
#define PIN_PATH  "/etc/taskbar.cfg"
#define PIN_CFGKEY "pins"
#define PIN_MAX  12

/* C1：任务栏运行实例按钮注册表。每个在跑实例一个按钮（标题沿用实例池
 * 现有编号，不重排）；点击 = 聚焦 + raise + 键盘路由回该实例 hook；活动项
 * 高亮口径与点窗口聚焦一致。开始菜单只做启动器，不再列运行实例。 */
typedef struct {
    int       kind;
    inst_kind kindk;        /* registry 实例类型（运行条目）；0 = 固定项 */
    uint32_t  inst_id;      /* registry 句柄；0 = 尚未迁 registry 的遗留私有池条目 */
    block_id  btn;
    char      label[24];
    int       act;          /* 内置应用动作码（固定项与运行条目共用图标映射） */
    uint8_t   pinned;
    uint8_t   running;     /* 固定项：对应应用当前有在跑实例（运行态指示） */
} tb_entry_t;
/* 与 registry 容量对齐：tb_collect 用 n<cap 截断，容量小于 REG 会静默丢按钮 */
#define TB_MAX (PIN_MAX + GUI_REG_CAP)
static tb_entry_t tb_ent[TB_MAX];
static int        tb_n;
static block_id   tb_slot;            /* 任务栏实例按钮容器行 */
static uint32_t   tb_sig;

/* 应用动作码（菜单 ACTION 行 arg）。 */
#define ACT_NONE        0
#define ACT_NOTEPAD     1
#define ACT_CANVAS_DEMO 2
#define ACT_FILES       3
#define ACT_IMAGES      4
#define ACT_BROWSER     5
#define ACT_SETTINGS    6
#define ACT_TERM        7
#define ACT_CALC        8
#define ACT_SHUTDOWN    9
#define ACT_TASKMGR     10
#define ACT_INSTALLER   11
#define ACT_REBOOT      12
/* v2.92 上游经典开始菜单右栏入口（仅菜单动作码，不走应用表）。 */
#define ACT_DOCUMENTS   90
#define ACT_COMPUTER    91
#define ACT_HELP        92

/* 内置 GUI 应用注册表（开始菜单 / 任务栏 / 桌面快捷方式复用同一套图标与动作码）。 */
typedef struct {
    int act;
    const char *en;
    const char *zh;
    uint8_t icon;
    uint8_t visible;   /* 1 出现在菜单/任务栏候选；0 仅图标预留（安装器走 shell） */
} shell_app_t;

static const shell_app_t shell_apps[] = {
    { ACT_NOTEPAD,    "&Notepad",       "记事本(&N)",   ICON_APP_NOTEPAD,  1 },
    { ACT_FILES,      "&Files",         "文件(&F)",     ICON_APP_FILES,    1 },
    { ACT_IMAGES,     "&Images",        "图片(&I)",     9,                  1 },
    { ACT_BROWSER,    "&Browser",       "浏览器(&B)",   ICON_APP_BROWSER, 1 },
    { ACT_SETTINGS,   "&Settings",      "设置(&S)",     2,                  1 },
    { ACT_TERM,       "&Terminal",      "终端(&T)",     ICON_APP_TERM,    1 },
    { ACT_CALC,       "Calculator (&K)","计算器(&K)",  ICON_APP_CALC,   1 },
    { ACT_TASKMGR,    "&Task manager",  "任务管理器(&M)",ICON_APP_TASKMGR,1 },
    { ACT_INSTALLER,  "&Installer",    "安装器(&I)",   ICON_APP_INSTALLER, 0 },
};
#define SHELL_APP_N (sizeof(shell_apps) / sizeof(shell_apps[0]))

static const shell_app_t *app_by_act(int act);
static const char *app_label(const shell_app_t *a);
static void pins_load(void);
static void menu_refresh(void);
static void shell_focus_or_launch(int act);
static inst_kind app_inst_kind(int act);
static int  app_act_from_kind(inst_kind k);
static int  menu_nth_active(int from);

/* 菜单键盘选择：可点行按显示顺序常驻索引。 */
#define MENU_MAX 40
static block_id menu_row_ids[MENU_MAX];
/* 行身份显式 tag：kind 区分动作 / 示例块 / 待 raise 块；arg 语义随 kind 解释，
 * 不再用负值/0/正值同一 int32 编三义（#229 同源的符号编码联合体）。 */
#define MENU_ROW_NONE   0
#define MENU_ROW_ACTION 1   /* arg = 动作码 ACT_* */
/* 编号 2 空号（原示例块行已移除；编号不重排，保留空号） */
#define MENU_ROW_RAISE  3   /* arg = 目标 block id */
#define MENU_ROW_PIN    4   /* 固定项：调度同 ACTION，右键切换固定 */
static uint8_t  menu_row_kind[MENU_MAX];
static int32_t  menu_row_arg[MENU_MAX];
static int      menu_row_n   = 0;
static int      menu_sel     = -1;

/* B12: 菜单动作项文案对（兼容别名，语言同步按动作码回查文案）。 */
static const char *menu_app_en[8] = { "&Notepad", "&Canvas demo", "&Files", "&Images", "&Browser", "&Settings", "&Terminal", "Calculator (&K)" };
static const char *menu_app_zh[8] = { "记事本(&N)", "画布演示(&C)", "文件(&F)", "图片(&I)", "浏览器(&B)", "设置(&S)", "终端(&T)", "计算器(&K)" };
/* R17: shutdown row (after the demo row, behind a separator). */
static const char *menu_off_en = "Shut&down";
static const char *menu_off_zh = "关机(&Q)";
static const char *menu_reb_en = "&Restart";
static const char *menu_reb_zh = "重启(&R)";
static void     menu_scroll_bottom(void);

static int pin_list[PIN_MAX];
static int pin_n = 0;
static int pin_ro = 0;
static char menu_search[24];
static block_id menu_search_text = 0;

#define DEMO_ICON_W 16
#define DEMO_ICON_H 16
static uint8_t demo_icon[DEMO_ICON_W * DEMO_ICON_H * 3];
static int demo_icon_ready;

static void demo_icon_build(void) {
    if (demo_icon_ready) return;
    for (int y = 0; y < DEMO_ICON_H; y++) {
        for (int x = 0; x < DEMO_ICON_W; x++) {
            uint8_t v = ((x ^ y) & 1) ? 0xE0u : 0x20u;
            uint8_t *p = &demo_icon[((y * DEMO_ICON_W) + x) * 3];
            p[0] = v; p[1] = v; p[2] = v;
        }
    }
    demo_icon_ready = 1;
}

/* D7 裁剪探针：一张 200x40 的强调色位图，塞进 80x40 的窄父块，
 * 超出父框的部分必须被裁剪栈切掉，父框外保持桌面底色。 */
#define CROP_BMP_W 200
#define CROP_BMP_H 40
static uint8_t crop_bmp[CROP_BMP_W * CROP_BMP_H * 3];
static int crop_bmp_ready;

static void crop_bmp_build(void) {
    if (crop_bmp_ready) return;
    uint32_t acc = gui_active_style()->accent;
    uint8_t r = (uint8_t)((acc >> 16) & 0xFFu);
    uint8_t g = (uint8_t)((acc >> 8) & 0xFFu);
    uint8_t b = (uint8_t)(acc & 0xFFu);
    for (int i = 0; i < CROP_BMP_W * CROP_BMP_H; i++) {
        crop_bmp[i * 3 + 0] = r;
        crop_bmp[i * 3 + 1] = g;
        crop_bmp[i * 3 + 2] = b;
    }
    crop_bmp_ready = 1;
}

static void shot_crop_build(void) {
    crop_bmp_build();
    blk_spec parent = spec_panel(LAYER_WORK, 80, 40, 1);
    block_id pid = b_column(0, &parent);
    b_image(pid, 0, crop_bmp, CROP_BMP_W, CROP_BMP_H);
    layout_run();
    block *pp = btable_get(pid);
    pp->x = 440; pp->y = 80; pp->w = 80; pp->h = 40; pp->moved = 1;
    for (block *c = pp->first_child; c; c = c->next_sibling) {
        c->x = 440; c->y = 80; c->moved = 1;
    }
}

/* 11b 拖拽残影探针：A 先落在旧矩形 (64,300,120,80)，拖到右侧；
 * 抓帧断言旧矩形区域已回到桌面底色，不残留 A 的旧像素。 */
static void shot_drag_build(void) {
    blk_spec wa = spec_panel(LAYER_WORK, 120, 80, 1);
    block_id A = b_stack(0, &wa);
    b_text(A, 0, "A");
    block_id B = b_stack(0, &wa);
    b_text(B, 0, "B");
    layout_run();
    block *pa = btable_get(A);
    block *pb = btable_get(B);
    pa->x = 64;  pa->y = 300; pa->moved = 1;
    pb->x = 300; pb->y = 300; pb->moved = 1;
    gui_frame();                              /* 先把 A/B 画到固定位置 */
    gui_inject_press(70, 305);
    gui_inject_move(200, 320);
    gui_inject_release();
    gui_frame();                               /* 拖拽后帧：旧矩形应回底色 */
}

/* 样例一：仪表盘式卡片叠放（FREE 内错位叠放，z 递增）。 */
static void shot_free_dash_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);
    const char *names[3] = { "Card 1", "Card 2", "Card 3" };
    for (int i = 0; i < 3; i++) {
        blk_spec s = spec_panel(LAYER_WORK, 220, 140, 1);
        s.anchor = ANC_L | ANC_T;
        s.px_x = 60 + i * 40; s.px_y = 50 + i * 30;
        s.z = i;
        block_id c = b_rect(F, &s);
        blk_spec t = spec_panel(LAYER_WORK, 120, 16, 0);
        b_text(c, &t, names[i]);
    }
}

/* 样例二：右侧固定侧栏 + 中央自适应区。 */
static void shot_free_side_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec side = spec_panel(LAYER_WORK, 180, 0, 1);
    side.anchor = ANC_R | ANC_T | ANC_B; side.pct_h = 1000;
    block_id S = b_rect(F, &side);
    blk_spec st = spec_panel(LAYER_WORK, 160, 16, 0);
    b_text(S, &st, "Sidebar");

    blk_spec main = spec_panel(LAYER_CONTENT, 0, 0, 1);
    main.anchor = ANC_L | ANC_T | ANC_B;
    main.pct_w = 700; main.pct_h = 1000;
    main.m_r = 180;
    block_id M = b_rect(F, &main);
    blk_spec mt = spec_panel(LAYER_CONTENT, 160, 16, 0);
    b_text(M, &mt, "Adaptive center");
}

/* 样例四：溢出三态像素断言。父面板内 VISIBLE 子块拖出父框：旧位置恢复
 * 父底色，新位置显示子块；另放一对叠放块验证 z 高者覆盖重叠区。 */
static void shot_free_overflow_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec par = spec_panel(LAYER_WORK, 240, 160, 1);
    block_id P = b_rect(F, &par);
    block *pp = btable_get(P);
    pp->x = 100; pp->y = 100; pp->moved = 1;

    blk_spec ch = spec_panel(LAYER_WORK, 80, 60, 1);
    ch.overflow = OVF_VISIBLE;
    ch.role_bg = ROLE_BAR;
    ch.drag_mode = DRAG_FULL;
    ch.px_x = 20; ch.px_y = 20;
    block_id C = b_rect(P, &ch);

    /* 叠放对：A 面板在下，B 条色在上（z=1），重叠区只显示 B。 */
    blk_spec oa = spec_panel(LAYER_WORK, 100, 80, 1);
    oa.role_bg = ROLE_PANEL; oa.px_x = 40; oa.px_y = 300;
    b_rect(F, &oa);
    blk_spec ob = spec_panel(LAYER_WORK, 100, 80, 1);
    ob.role_bg = ROLE_BAR; ob.z = 1; ob.px_x = 70; ob.px_y = 320;
    b_rect(F, &ob);
    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
    block *pc = btable_get(C);

    /* 把子块从父内 (120,120) 拖到父外 (300,220)。 */
    gui_inject_press(pc->x + 10, pc->y + 10);
    gui_inject_move(310, 230);
    gui_inject_release();
    gui_frame();
}

/* 样例三：悬浮球 + 百分比定位徽标（OVF_VISIBLE 浮层）。 */
static void shot_free_float_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec ball = spec_panel(LAYER_OVERLAY, 48, 48, 1);
    ball.anchor = ANC_HCENTER | ANC_VCENTER;
    ball.overflow = OVF_VISIBLE;
    b_rect(F, &ball);

    blk_spec badge = spec_panel(LAYER_OVERLAY, 40, 24, 1);
    badge.anchor = ANC_R | ANC_T; badge.pct_y = 150;
    badge.overflow = OVF_VISIBLE;
    b_rect(F, &badge);
}

/* 探针场景标志（仅 shot-* 开屏档使用，不进产品默认桌面）。 */
static int probe_no_sample;     /* 不建示例面板，避免压住待测窗口顶角 */
static int probe_with_sample;   /* v2.83：`gui sample` 显式要一个窗口（像素组用） */
static int probe_menu_raise;    /* 菜单上移，避开任务栏裁切 BL/BR */
static int probe_card_only;     /* 控件卡参照帧：只建卡片，不放按钮/输入栏 */
static int probe_flush_inset;   /* C 轮：父卡内嵌贴左/贴顶 + 贴右/贴底对照子块 */
static int probe_flush_hpair;   /* C 轮：两块横向紧贴，零缝，各自 r12 */
static int probe_flush_vgroup;  /* C 轮：纵向按钮整组，仅外沿四角圆 */
static int probe_flush_bleed;  /* C 轮：full-bleed 通栏底条，bleed=1 */

/* 探针控件卡：一张卡片内放一个按钮与一个输入框，供 r12 / r8 档角部采样。
 * 自由层绝对定位，对齐 shot_free_interact_build 范式，不依赖 column 布局。 */
static void shot_controls_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec card = spec_panel(LAYER_WORK, 320, 160, 1);
    block_id C = b_rect(F, &card);
    block *cp = btable_get(C);
    cp->x = 140; cp->y = 120; cp->moved = 1;

    if (!probe_card_only) {
        blk_spec btn = spec_panel(LAYER_WORK, 120, 24, 1);
        block_id B = b_button(F, &btn, "Button");
        block *bp = btable_get(B);
        bp->x = 156; bp->y = 140; bp->moved = 1;

        blk_spec inp = spec_panel(LAYER_WORK, 180, 24, 1);
        block_id I = b_input(F, &inp, 0);
        block *ip = btable_get(I);
        ip->x = 156; ip->y = 184; ip->moved = 1;
    }
    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
}

/* E1-③ 探针：按钮三态同点采样（idle/hover/pressed 分帧注入，不触发点击/焦点反色）。 */
static block_id e1_btn_id;
static void shot_e1_btn_build(const char *state) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec btn = spec_panel(LAYER_WORK, 160, 28, 1);
    e1_btn_id = b_button(F, &btn, "Btn");
    block *bp = btable_get(e1_btn_id);
    bp->x = 320; bp->y = 280; bp->moved = 1;

    if (state && !strcmp_probe(state, "hover"))
        gui_inject_hover_block(e1_btn_id);
    else if (state && !strcmp_probe(state, "pressed"))
        gui_inject_press_block(e1_btn_id);
    else if (state && !strcmp_probe(state, "blank"))
        gui_inject_press(600, 400);   /* E1-② 桌面空白命中：不应改任何块状态 */

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
    block *b = btable_get(e1_btn_id);
    ser_write("GUI:e1-btn rect ");
    if (b) { ser_dec(b->x); ser_write(","); ser_dec(b->y); ser_write(",");
             ser_dec(b->w); ser_write(","); ser_dec(b->h); }
    ser_write(" state="); ser_write(state ? state : "idle"); ser_write("\n");
}

/* v3 按钮图片资源探针：shot-icons（全量截图）/ shot-icons-bad（仅坏路径）。 */
#define ICON_BTN_N 6
static block_id icon_btn_ids[ICON_BTN_N];

static int icon_hover_on;   /* 探针：把首按钮注入 hover，验证 hover 背景下图标仍可见。 */
static void shot_icons_build(int bad_only, int hover) {
    icon_hover_on = hover;
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);
    struct { const char *img; const char *txt; uint8_t sz; } defs[ICON_BTN_N] = {
        { "/icons/ok.svg",      "OK",     16 },
        { "/icons/folder.svg",  "Folder", 16 },
        { "/icons/missing.svg", "Missing",16 },
        { "/icons/ok.svg",      "Big 24", 24 },
        { "/icons/folder.svg",  "",       16 },
        { "/nope/x.svg",        "NoFile", 16 }
    };
    int start = bad_only ? 5 : 0;
    int n = bad_only ? 1 : ICON_BTN_N;
    for (int i = 0; i < n; i++) {
        int di = start + i;
        blk_spec btn = spec_panel(LAYER_WORK, 220, 32, 1);
        btn.img = defs[di].img;
        btn.icon_sz = defs[di].sz;
        icon_btn_ids[di] = b_button(F, &btn, defs[di].txt);
        block *bp = btable_get(icon_btn_ids[di]);
        if (bp) { bp->x = 40; bp->y = 40 + di * 44; bp->moved = 1; }
    }
    if (icon_hover_on && icon_btn_ids[0])
        gui_inject_hover_block(icon_btn_ids[0]);
    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
}

/* v3 声明语法探针：按钮 img=/icon= 走 CE rec2 声明通道（validate2→apply2）落地。
 * 三按钮：① ok.svg/16；② /nope/x.svg 回落内置；③ ok.svg icon_sz=99（非法档位，
 * 内核忽略该项回默认档，按钮仍正常渲染）。 */
#define DECL_IMG_N 3
static block_id decl_img_btn_ids[DECL_IMG_N];

static int decl_strlen(const char *s) { int n = 0; while (s[n]) n++; return n; }

static void decl_rec2_init(ce_blk_rec2_t *r, int id, int parent, uint8_t kind,
                           int text_off) {
    memset(r, 0, sizeof(*r));
    r->base.id = id;
    r->base.parent = parent;
    r->base.kind = kind;
    r->base.layer = LAYER_WORK;
    r->base.req_w = -1;
    r->base.req_h = -1;
    r->base.text_off = text_off;
    r->base.pix_off = -1;
    r->base.res = -1;
    r->cap_ver = CE_BLK_REC2_VER;
}

static void shot_decl_img_build(void) {
    int tid = 10;
    decl_ce_probe_cleanup(tid);

    ce_blk_rec2_t recs[4];
    decl_rec2_init(&recs[0], 1, 0, BLK_COLUMN, -1);

    const char *p_ok  = "/icons/ok.svg";
    const char *p_bad = "/nope/x.svg";
    const char *t1 = "DeclSVG", *t2 = "DeclFB", *t3 = "BadIcon";
    char pool[160]; int po = 0;
    int off_ok  = po; memcpy(pool + po, p_ok,  (unsigned)decl_strlen(p_ok)  + 1);
                      po += decl_strlen(p_ok)  + 1;
    int off_bad = po; memcpy(pool + po, p_bad, (unsigned)decl_strlen(p_bad) + 1);
                      po += decl_strlen(p_bad) + 1;
    int off_t1  = po; memcpy(pool + po, t1,    (unsigned)decl_strlen(t1)    + 1);
                      po += decl_strlen(t1)    + 1;
    int off_t2  = po; memcpy(pool + po, t2,    (unsigned)decl_strlen(t2)    + 1);
                      po += decl_strlen(t2)    + 1;
    int off_t3  = po; memcpy(pool + po, t3,    (unsigned)decl_strlen(t3)    + 1);
                      po += decl_strlen(t3)    + 1;

    decl_rec2_init(&recs[1], 2, 1, BLK_BUTTON, off_t1);
    recs[1].base.req_w = 220; recs[1].base.req_h = 32;
    recs[1].img_off = off_ok;  recs[1].icon_sz = 16;

    decl_rec2_init(&recs[2], 3, 1, BLK_BUTTON, off_t2);
    recs[2].base.req_w = 220; recs[2].base.req_h = 32;
    recs[2].img_off = off_bad; recs[2].icon_sz = 16;

    decl_rec2_init(&recs[3], 4, 1, BLK_BUTTON, off_t3);
    recs[3].base.req_w = 220; recs[3].base.req_h = 32;
    recs[3].img_off = off_ok;  recs[3].icon_sz = 99;  /* 非法档位：应被忽略 */

    int rc = decl_ce_probe_commit(tid, recs, 4, pool, (uint32_t)po,
                                  (uint32_t)sizeof(ce_blk_rec2_t));
    if (rc != 0) {
        ser_write("GUI:decl-img FAIL commit rc="); ser_dec(rc); ser_putc('\n');
        return;
    }
    for (int di = 0; di < DECL_IMG_N; di++) {
        block_id gid = decl_ce_probe_local_to_global(tid, di + 2);
        decl_img_btn_ids[di] = gid;
        block *bp = btable_get(gid);
        if (bp) { bp->x = 40; bp->y = 40 + di * 44; bp->moved = 1; }
    }
    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);

    for (int di = 0; di < DECL_IMG_N; di++) {
        block *b = btable_get(decl_img_btn_ids[di]);
        ser_write("GUI:decl-img btn="); ser_dec(di);
        ser_write(" img="); ser_write(b && b->img ? b->img : "-");
        ser_write(" sz="); ser_dec(b ? b->icon_sz : 0);
        ser_putc('\n');
    }
}

/* v3 图片资源自检：图标墨迹、越界、缓存槽位 / 回落计数。 */
static void gui_probe_icon_audit(void) {
    ser_write("GUI:icon-audit enter\n");
    gui_begin();
    shot_icons_build(0, 0);
    int miss = 0, fall = 0;
    int slots = 0;
    int bad = 0;
    for (int i = 0; i < ICON_BTN_N; i++) {
        block *b = btable_get(icon_btn_ids[i]);
        if (!b) { bad = 1; continue; }
        const struct svg_icon *ic = b->img ? svg_resolve(b->img, b->icon_sz, 0) : 0;
        int ink = 0;
        if (ic) {
            for (int k = 0; k < ic->w * ic->h; k++)
                if (ic->mask[k]) { ink = 1; break; }
        }
        int inside = b->x >= 0 && b->y >= 0 &&
                     b->x + b->w <= disp_w() && b->y + b->h <= disp_h();
        if (!ink) bad = 1;
        if (!inside) bad = 1;
        ser_write("GUI:icon btn="); ser_dec(i);
        ser_write(" ink="); ser_dec(ink);
        ser_write(" mono="); ser_dec(ic ? ic->mono : 0);
        ser_write(" rect "); ser_dec(b->x); ser_write(","); ser_dec(b->y);
        ser_write(","); ser_dec(b->w); ser_write(","); ser_dec(b->h);
        ser_write("\n");
    }
    slots = svg_cache_stats(&miss, &fall);
    ser_write("GUI:icon-audit slots="); ser_dec(slots);
    ser_write(" miss="); ser_dec(miss);
    ser_write(" fallback="); ser_dec(fall);
    ser_write(" result="); ser_dec(bad ? 0 : 1); ser_write("\n");
    gui_end();
}

/* E1-① 描边正反例：A 行 border=1 必显环；B 行 border=0 环上不得取到描边色。 */
static block_id e1_row_a, e1_row_b;
static void shot_e1_outline_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec a = spec_panel(LAYER_WORK, 240, 24, 1);
    e1_row_a = b_row(F, &a);
    block *pa = btable_get(e1_row_a); pa->x = 280; pa->y = 220; pa->moved = 1;
    b_text(e1_row_a, 0, "Stroked");

    blk_spec b = spec_panel(LAYER_WORK, 240, 24, 0);
    e1_row_b = b_row(F, &b);
    block *pb = btable_get(e1_row_b); pb->x = 280; pb->y = 270; pb->moved = 1;
    b_text(e1_row_b, 0, "Plain");

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
    block *A = btable_get(e1_row_a), *B = btable_get(e1_row_b);
    ser_write("GUI:e1-outline a ");
    if (A) { ser_dec(A->x); ser_write(","); ser_dec(A->y); ser_write(",");
             ser_dec(A->w); ser_write(","); ser_dec(A->h); }
    ser_write(" b ");
    if (B) { ser_dec(B->x); ser_write(","); ser_dec(B->y); ser_write(",");
             ser_dec(B->w); ser_write(","); ser_dec(B->h); }
    ser_write("\n");
}

/* E1-② 点击残留：标题带 / nav 项 / 正文 / 任务栏 Start 四切片。
 * idle 帧不注入；其余变体在 layout 后单点命中目标块并释放，串口上报各块矩形，
 * 断言主体区(y<568)未涉及块 diff=0、无块尺寸方块残留。 */
static block_id e1_res_title, e1_res_nav, e1_res_body;
static void shot_e1_residue_build(const char *state) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec t = spec_panel(LAYER_WORK, 300, 28, 1);
    e1_res_title = b_row(F, &t);
    block *tp = btable_get(e1_res_title); tp->x = 200; tp->y = 80; tp->moved = 1;
    b_text(e1_res_title, 0, "Title");

    blk_spec n = spec_panel(LAYER_WORK, 140, 28, 1);
    e1_res_nav = b_row(F, &n);
    block *np = btable_get(e1_res_nav); np->x = 40; np->y = 130; np->moved = 1;
    b_text(e1_res_nav, 0, "Nav");

    blk_spec d = spec_panel(LAYER_WORK, 300, 120, 1);
    e1_res_body = b_rect(F, &d);
    block *dp = btable_get(e1_res_body); dp->x = 200; dp->y = 130; dp->moved = 1;

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);

    block *T = btable_get(e1_res_title), *N = btable_get(e1_res_nav), *D = btable_get(e1_res_body);
    if (state && !strcmp_probe(state, "title")) {
        gui_inject_press(T->x + T->w / 2, T->y + T->h / 2); gui_inject_release();
    } else if (state && !strcmp_probe(state, "nav")) {
        gui_inject_press(N->x + N->w / 2, N->y + N->h / 2); gui_inject_release();
    } else if (state && !strcmp_probe(state, "body")) {
        gui_inject_press(D->x + D->w / 2, D->y + D->h / 2); gui_inject_release();
    } else if (state && !strcmp_probe(state, "start")) {
        gui_inject_press(20, 584); gui_inject_release();
    }

    ser_write("GUI:e1-residue state="); ser_write(state ? state : "idle");
    ser_write(" title ");
    if (T) { ser_dec(T->x); ser_write(","); ser_dec(T->y); ser_write(",");
             ser_dec(T->w); ser_write(","); ser_dec(T->h); }
    ser_write(" nav ");
    if (N) { ser_dec(N->x); ser_write(","); ser_dec(N->y); ser_write(",");
             ser_dec(N->w); ser_write(","); ser_dec(N->h); }
    ser_write(" body ");
    if (D) { ser_dec(D->x); ser_write(","); ser_dec(D->y); ser_write(",");
             ser_dec(D->w); ser_write(","); ser_dec(D->h); }
    ser_write("\n");
}

/* E3-④ 输入框光标/键入：idle 聚焦空框；typed 聚焦后键入 abc。串口上报矩形 + len/pos。 */
static block_id e3_input_id;
static void shot_e3_input_build(const char *state) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec in = spec_panel(LAYER_WORK, 240, 28, 1);
    e3_input_id = b_input(F, &in, 0);
    block *ip = btable_get(e3_input_id); ip->x = 200; ip->y = 200; ip->moved = 1;

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);

    gui_inject_press(ip->x + ip->w / 2, ip->y + ip->h / 2);   /* 聚焦接管键盘 */
    if (state && !strcmp_probe(state, "typed")) {
        gui_inject_key(0x61); gui_inject_key(0x62); gui_inject_key(0x63);  /* a b c */
    }
    gui_inject_release();

    int len = 0, pos = 0; ib_get_state(&len, &pos);
    ser_write("GUI:e3-input state="); ser_write(state ? state : "idle");
    ser_write(" rect ");
    if (ip) { ser_dec(ip->x); ser_write(","); ser_dec(ip->y); ser_write(",");
              ser_dec(ip->w); ser_write(","); ser_dec(ip->h); }
    ser_write(" len="); ser_dec(len); ser_write(" pos="); ser_dec(pos); ser_write("\n");
}

/* E2-⑤ z-order：下层大卡 + 上层小卡重叠。base 仅下层（基线）；stack 两层同叠。
 * 重叠区取样应取到上层（bar 色）；base 原重叠区与下层非重叠区同色、diff=0。 */
static block_id e2z_lo, e2z_hi;
static void shot_e2_z_build(const char *state) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec lo = spec_panel(LAYER_WORK, 280, 160, 1);
    e2z_lo = b_rect(F, &lo);
    block *lp = btable_get(e2z_lo); lp->x = 160; lp->y = 160; lp->moved = 1;

    e2z_hi = 0;
    if (!(state && !strcmp_probe(state, "base"))) {
        blk_spec hi = spec_panel(LAYER_WORK, 160, 80, 1);
        hi.role_bg = ROLE_BAR;
        e2z_hi = b_rect(F, &hi);
        block *hp = btable_get(e2z_hi); hp->x = 280; hp->y = 200; hp->moved = 1;
    }

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);

    block *L = btable_get(e2z_lo), *H = btable_get(e2z_hi);
    ser_write("GUI:e2-z state="); ser_write(state ? state : "stack");
    ser_write(" lo ");
    if (L) { ser_dec(L->x); ser_write(","); ser_dec(L->y); ser_write(",");
             ser_dec(L->w); ser_write(","); ser_dec(L->h); }
    ser_write(" hi ");
    if (H) { ser_dec(H->x); ser_write(","); ser_dec(H->y); ser_write(",");
             ser_dec(H->w); ser_write(","); ser_dec(H->h); }
    ser_write("\n");
}

/* C 轮组 1：父卡 r16 内嵌两子块——C1 贴左+贴顶，C2 贴右+贴底（对照）。
 * 自由层绝对定位，8pt 网格；父卡 pad=0，内容框即整框。 */
static void shot_flush_inset_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec par = spec_panel(LAYER_WORK, 320, 200, 1);
    block_id P = b_rect(F, &par);
    block *pp = btable_get(P);
    pp->x = 80; pp->y = 80; pp->moved = 1;
    pp->st.corner_radius = 16;

    blk_spec c1 = spec_panel(LAYER_WORK, 120, 80, 1);
    block_id C1 = b_rect(P, &c1);
    block *c1p = btable_get(C1);
    c1p->x = 80;  c1p->y = 80;  c1p->moved = 1;

    blk_spec c2 = spec_panel(LAYER_WORK, 120, 80, 1);
    block_id C2 = b_rect(P, &c2);
    block *c2p = btable_get(C2);
    c2p->x = 280; c2p->y = 200; c2p->moved = 1;

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
}

/* C 轮组 2：两块横向紧贴，B.x = A.x + A.w（精确相等、零缝），各自 r12。 */
static void shot_flush_hpair_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec a = spec_panel(LAYER_WORK, 160, 80, 1);
    block_id A = b_rect(F, &a);
    block *ap = btable_get(A);
    ap->x = 80;  ap->y = 120; ap->moved = 1;
    ap->st.corner_radius = 12;

    blk_spec b = spec_panel(LAYER_WORK, 160, 80, 1);
    block_id B = b_rect(F, &b);
    block *bp = btable_get(B);
    bp->x = 240; bp->y = 120; bp->moved = 1;
    bp->st.corner_radius = 12;

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
}

/* C 轮组 3：纵向按钮整组 4 行，行高 24、y 严格相接；仅整组最外沿四角圆，
 * 组内相接边方角（同列兄弟紧贴由 flush_edges 判 flush）。 */
static void shot_flush_vgroup_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    for (int i = 0; i < 4; i++) {
        blk_spec r = spec_panel(LAYER_WORK, 160, 24, 1);
        block_id id = b_button(F, &r, "Item");
        block *p = btable_get(id);
        p->x = 80; p->y = 100 + i * 24; p->moved = 1;
    }
    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
}

/* C 轮组 4：full-bleed 通栏底条，左右顶满屏幕，bleed=1；左右角方角、
 * 不新画弧，外侧沿用屏幕边。 */
static void shot_flush_bleed_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec bar = spec_panel(LAYER_WORK, disp_w(), 48, 0);
    bar.role_bg = ROLE_BAR;
    block_id Bar = b_rect(F, &bar);
    block *bp = btable_get(Bar);
    bp->x = 0; bp->y = 552; bp->moved = 1;
    bp->bleed = 1;

    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);
}

/* 样例五：左手柄缩放像素断言。BAR 块初始 (230,90,160,100)，拖左手柄
 * 左移到 180：左边界随动，右边界保持 390 不动（min 80 / max 300）。 */
static void shot_free_interact_build(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);

    blk_spec par = spec_panel(LAYER_WORK, 300, 200, 1);
    block_id P = b_rect(F, &par);
    block *pp = btable_get(P);
    pp->x = 180; pp->y = 60; pp->moved = 1;

    blk_spec r = spec_panel(LAYER_WORK, 160, 100, 1);
    r.role_bg = ROLE_BAR;
    r.resize_dir = RESIZE_L | RESIZE_R;
    r.resize_min_w = 80; r.resize_max_w = 300;
    block_id R = b_rect(P, &r);
    block *pr = btable_get(R);
    pr->x = 230; pr->y = 90; pr->moved = 1;
    layout_run();
    /* 夹具，非运行期路径：探针取证帧手动 layout_run 清脏位后，整树强制重绘。 */
    gui_mark_dirty(gui_root_block()->id);

    gui_inject_press(pr->x + 3, pr->y + pr->h / 2);
    gui_inject_move(180, pr->y + pr->h / 2);
    gui_inject_release();
    gui_frame();
}

static block_id demo_add_sample(void) {
    block_id root_id = gui_root_block()->id;
    blk_spec sample_spec = spec_panel(LAYER_WORK, 320, 200, 1);
    sample_spec.focusable = 1;
    sample_spec.drag_mode = DRAG_TITLE;
    sample_spec.border_w = 1;   /* P1-2：示例窗 1px 外框 */
    sample_spec.pad_l = sample_spec.pad_r = sample_spec.pad_t = sample_spec.pad_b = 0;
    block_id sample = b_column(root_id, &sample_spec);

    blk_spec title = spec_panel(LAYER_WORK, 320, 24, 0);
    title.pad_l = 4;
    title.align_cross = XALN_CENTER;
    title.role_bg = ROLE_BAR;
    title.bg = INHERIT_COLOR;
    block_id bar = b_row(sample, &title);
    blk_spec title_txt = spec_panel(LAYER_WORK, 96, 16, 0);
    title_txt.role_bg = ROLE_BAR;   /* 与标题条同底：文字块不得再铺一块 panel 色 */
    title_txt.align_cross = XALN_CENTER;
    b_text(bar, &title_txt, trs("Window", "窗口"));

    blk_spec body = spec_panel(LAYER_WORK, 320, 176, 0);
    body.pad_l = 4; body.pad_r = 4; body.pad_t = 4; body.pad_b = 4;
    body.gap = 8;
    block_id body_id = b_column(sample, &body);
    blk_spec body_txt = spec_panel(LAYER_WORK, 200, 16, 0);
    b_text(body_id, &body_txt, trs("demo content area", "示例内容区"));

    /* 完整链路样例：TEXT → DIVIDER → IMAGE → SPACER 竖排（COLUMN）。 */
    blk_spec rule = spec_panel(LAYER_WORK, 200, 1, 0);
    b_divider(body_id, &rule);
    demo_icon_build();
    b_image(body_id, 0, demo_icon, DEMO_ICON_W, DEMO_ICON_H);
    b_space(body_id, 200, 8);
    return sample;
}

/* ---- /Desktop 图标列 ------------------------------------------------------- */

#define DESK_MAX_ITEMS 6
#define DESK_ITEM_W    96
#define DESK_ITEM_H    52
#define DESK_LAYOUT    "/etc/desktop.layout"

static char desk_names[DESK_MAX_ITEMS][FS_NAME_MAX];
static int  desk_n;
static block_id desk_item_blk[DESK_MAX_ITEMS];
/* P1-1: 当前选中条目序号；-1 = 无选中。内部运行时状态，不入 blk_spec / CE ABI。 */
static int  desk_sel = -1;

/* R5: 拖拽位置持久层（/etc/desktop.layout，行格式 `name x y`）。开机枚举时
 * 按名读回；无记录的条目走右侧纵向列兜底。FS 单条目内存视图上限 FS_DATA_MAX
 * (4096B)，每行 ≈ 名称(≤48)+坐标，6 条目远低于上限；追加满则本条位置不落盘，
 * 保留内存内几何降级。 */
static char desk_save_name[DESK_MAX_ITEMS][FS_NAME_MAX];
static int  desk_save_x[DESK_MAX_ITEMS];
static int  desk_save_y[DESK_MAX_ITEMS];
static int  desk_save_n;

/* shell.c 远程命令执行入口：桌面双击 .ce/.exe 复用同一条 run 分发路径。 */
extern int shell_ssh_exec_line(const char *line, char *out, int outmax, int *rc);

static int desk_xlen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }

static void desk_copy(char *d, int cap, const char *s) {
    int k = 0;
    while (s[k] && k < cap - 1) { d[k] = s[k]; k++; }
    d[k] = 0;
}

static int desk_ext_is(const char *name, const char *ext) {
    int dot = -1, n = desk_xlen(name);
    for (int k = 0; k < n; k++) if (name[k] == '.') dot = k;
    if (dot < 0) return 0;
    const char *e = name + dot + 1;
    for (int i = 0; ext[i]; i++) {
        char a = e[i], b = ext[i];
        if (a >= 'a' && a <= 'z') a -= 32;
        if (b >= 'a' && b <= 'z') b -= 32;
        if (a != b) return 0;
    }
    return e[desk_xlen(ext)] == 0;
}

/* 名称比较：先字节精确，再大小写不敏感兜底（FAT 卷大小写不敏感）。 */
static int desk_name_eq(const char *a, const char *b) {
    if (!strcmp_probe(a, b)) return 1;
    while (*a && *b) {
        char ca = *a, cb = *b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb) return 0;
        a++; b++;
    }
    return *a == 0 && *b == 0;
}

/* 解析 `name x y` 行；名称不含空白。返回 0 成功。 */
static int desk_layout_parse(const char *line, char *name, int namecap,
                             int *x, int *y) {
    int o = 0, k = 0;
    while (line[k] && line[k] != ' ' && line[k] != '\t') {
        if (o < namecap - 1) name[o++] = line[k];
        k++;
    }
    name[o] = 0;
    if (!name[0]) return -1;
    while (line[k] == ' ' || line[k] == '\t') k++;
    *x = 0;
    while (line[k] >= '0' && line[k] <= '9') { *x = *x * 10 + (line[k] - '0'); k++; }
    while (line[k] == ' ' || line[k] == '\t') k++;
    *y = 0;
    while (line[k] >= '0' && line[k] <= '9') { *y = *y * 10 + (line[k] - '0'); k++; }
    return 0;
}

static void desk_append_int(char *d, int cap, int *o, int v) {
    char tmp[12]; int n = 0;
    if (v <= 0) tmp[n++] = '0';
    while (v > 0 && n < 11) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    while (n > 0 && *o < cap - 1) d[(*o)++] = tmp[--n];
}

static void desk_layout_load(void) {
    desk_save_n = 0;
    fs_entry_t *f = fs_open_file(DESK_LAYOUT);
    if (!f) return;
    int cnt = fs_line_count(f);
    for (int i = 0; i < cnt; i++) {
        char line[FS_NAME_MAX + 24], nm[FS_NAME_MAX];
        int x, y;
        if (fs_get_line(f, i, line, sizeof(line)) < 0) continue;
        if (desk_layout_parse(line, nm, sizeof(nm), &x, &y) < 0) continue;
        if (desk_save_n >= DESK_MAX_ITEMS) break;
        desk_copy(desk_save_name[desk_save_n], FS_NAME_MAX, nm);
        desk_save_x[desk_save_n] = x;
        desk_save_y[desk_save_n] = y;
        desk_save_n++;
    }
}

static int desk_save_lookup(const char *name, int *x, int *y) {
    for (int i = 0; i < desk_save_n; i++) {
        if (desk_name_eq(desk_save_name[i], name)) {
            *x = desk_save_x[i]; *y = desk_save_y[i]; return 1;
        }
    }
    return 0;
}

/* 拖动结束：按名更新持久层（同名旧行删行后追加；无则追加），再落盘。 */
static void desk_layout_save(int i, int x, int y) {
    fs_entry_t *f = fs_create_file(DESK_LAYOUT);
    if (!f) { ser_write("GUI:desk layout open fail\n"); return; }
    int cnt = fs_line_count(f);
    for (int k = 0; k < cnt; k++) {
        char line[FS_NAME_MAX + 24], nm[FS_NAME_MAX];
        int ox, oy;
        if (fs_get_line(f, k, line, sizeof(line)) < 0) continue;
        if (desk_layout_parse(line, nm, sizeof(nm), &ox, &oy) == 0 &&
            desk_name_eq(nm, desk_names[i])) {
            fs_delete_line(f, k);
            break;
        }
    }
    char rec[FS_NAME_MAX + 24]; int o = 0, k = 0;
    while (desk_names[i][k] && o < (int)sizeof(rec) - 8) rec[o++] = desk_names[i][k++];
    rec[o++] = ' '; desk_append_int(rec, sizeof(rec), &o, x);
    rec[o++] = ' '; desk_append_int(rec, sizeof(rec), &o, y);
    rec[o] = 0;
    if (fs_append_line(f, rec) < 0) {
        ser_write("GUI:desk layout full, pos not saved\n");
        return;
    }
    fs_save(f);
}

/* 按块 id 反查条目序号（z 字段在拖拽/合成过程中会被改写，不能作为索引）。 */
static int desk_item_index(block_id id) {
    for (int i = 0; i < desk_n; i++)
        if (desk_item_blk[i] == id) return i;
    return -1;
}

static void desk_open_entry(int i) {
    /* T-2026-12-05-03：打开即消费选中态。desk_sel 原只在点空白/重建桌面时清零，
     * 双击/回车开窗后仍残留，桌面回车就会在窗口有焦点时继续抢键。 */
    if (desk_sel >= 0 && desk_sel < desk_n) {
        block *o = btable_get(desk_item_blk[desk_sel]);
        if (o) gui_mark_dirty(o->id);
        desk_sel = -1;
    }
    char nm[FS_NAME_MAX];
    desk_copy(nm, sizeof(nm), desk_names[i]);
    int n = desk_xlen(nm);
    int is_dir = n && nm[n - 1] == '/';
    if (is_dir) nm[--n] = 0;
    char path[FS_PATH_MAX];
    desk_copy(path, sizeof(path), "/Desktop/");
    /* xcat 等价拼接 */
    { int o = desk_xlen(path); int k = 0;
      while (nm[k] && o < (int)sizeof(path) - 1) path[o++] = nm[k++];
      path[o] = 0; }

    /* v2.83 R15：.lnk 解析目标后按目标类型分派（最多 4 层，防环）。 */
    if (lnk_is_path(nm)) {
        char tgt[FS_PATH_MAX]; int dep = 0;
        int rc2 = lnk_resolve(path, tgt, sizeof(tgt), &dep);
        ser_write("LNK:desk src="); ser_write(path);
        ser_write(" rc="); ser_write(lnk_err_name(rc2));
        ser_write(" depth="); ser_dec((uint32_t)dep);
        if (rc2 == LNK_OK) { ser_write(" tgt="); ser_write(tgt); }
        ser_write("\n");
        if (rc2 == LNK_OK) {
            /* /bin/<app>：内建应用的伪目标（桌面默认快捷方式用），磁盘上无此文件，
             * 直接开窗；否则会落到下面的 fs_resolve_file 失败分支打成 dangling。 */
            if (desk_pref(tgt, "/bin/")) {
                const char *a = tgt + 5;
                if (desk_pref(a, "term"))          { gui_term_open(); return; }
                if (desk_pref(a, "files"))         { gui_filemgr_open(0); return; }
                if (desk_pref(a, "settings"))      { gui_settings_open(); return; }
                if (desk_pref(a, "browser"))       { gui_browser_open(0); return; }
                if (desk_pref(a, "notepad"))       { gui_notepad_open(0); return; }
            }
            /* 安装器目标一般不是真实文件（shell 内建），先交给分派器给说明，
             * 否则这里会打一条 LNK:dangling 然后静默返回，用户点了没反应。 */
            if (lnk_is_installer(tgt)) { lnk_dispatch(tgt); return; }
            if (!fs_is_dir(tgt)) {
                uint32_t cl = 0, sz = 0;
                if (fs_resolve_file(tgt, &cl, &sz) != 0) {
                    ser_write("LNK:dangling\n");
                    return;
                }
            }
            lnk_dispatch(tgt);
            return;
        }
        return;
    }
    if (is_dir)                       { gui_filemgr_open(path); return; }
    if (desk_ext_is(nm, "txt"))       { gui_notepad_open(path); return; }
    if (desk_ext_is(nm, "md"))        { gui_browser_open(path); return; }
    if (desk_ext_is(nm, "bmp") || desk_ext_is(nm, "ppm"))
                                      { gui_images_open(path); return; }
}

/* hov 是否落在块 b 的子树内（含 b 自身）。hover 目标是最深叶子，条目容器需沿父链上溯。 */
static int desk_in_subtree(block *hov, block *b) {
    for (block *p = hov; p; p = p->parent)
        if (p == b) return 1;
    return 0;
}

/* P1-1 条目自绘：hover 走 border 令牌细描边；选中走 accent 令牌粗描边 + panel 淡底。
 * 颜色全部取活动令牌，dark/light 对版，不硬编码 RGB；命中仍走既有 leaf，本回调只读
 * gui_hover_target() 与 desk_sel，不改命中链。render 在默认绘制之后、子块之前回调，
 * 淡底位于图标/标签之下。 */
static void desk_item_render(block_id id) {
    int i = desk_item_index(id);
    block *b = btable_get(id);
    if (i < 0 || !b) return;
    const struct style *tok = gui_active_style();
    block *hov = gui_hover_target();
    int hovered = hov && desk_in_subtree(hov, b);
    if (desk_sel == i) {
        if (tok->flavor == FLAVOR_UPSTREAM) {
            /* v2.92 上游：深蓝桌面上用亮蓝半透底 + 白框（panel 白底会刺眼） */
            gui_fill_rect(b->x, b->y, b->w, b->h, tok->task_idle);
            gui_draw_border(b->x, b->y, b->w, b->h, tok->desk_fg, 1);
        } else {
            gui_fill_rect(b->x, b->y, b->w, b->h, tok->panel);
            gui_draw_border(b->x, b->y, b->w, b->h, tok->accent, 2);
        }
    } else if (hovered) {
        gui_draw_border(b->x, b->y, b->w, b->h,
                        tok->flavor == FLAVOR_UPSTREAM ? tok->bar_hi : tok->border, 1);
    }
}

/* 点桌面空白（背景块）：取消选中，不触发任何打开动作。 */
static void desk_blank_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (desk_sel >= 0) {
        block *o = btable_get(desk_item_blk[desk_sel]);
        if (o) gui_mark_dirty(o->id);
        desk_sel = -1;
        ser_write("GUI:desk sel=-1\n");
    }
}

static void desk_icon_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    int i = desk_item_index(id);
    if (i < 0) return;
    /* 选中切换：再点同一条目取消，点其它条目改选；单击打开契约保持不变。 */
    int old = desk_sel;
    desk_sel = (desk_sel == i) ? -1 : i;
    if (old >= 0) { block *o = btable_get(desk_item_blk[old]); if (o) gui_mark_dirty(o->id); }
    block *nb = btable_get(desk_item_blk[i]); if (nb) gui_mark_dirty(nb->id);
    ser_write("GUI:desk sel=");
    if (desk_sel < 0) ser_write("-1"); else ser_dec((uint32_t)desk_sel);
    ser_write("\n");
    /* v2.83 T-06：单击只选中，不再打开；打开走双击 / Enter。 */
}

/* v2.83 T-06：桌面键盘回车打开选中条目（选中态由单击/空白点维护）。 */
int gui_desk_key_enter(void) {
    if (desk_sel < 0 || desk_sel >= desk_n) return 0;
    ser_write("GUI:desk key=enter idx="); ser_dec((uint32_t)desk_sel);
    ser_write("\n");
    desk_open_entry(desk_sel);
    return 1;
}

/* R5 双击：.ce/.exe 走现有 `run` 路径真运行；目录→FM；其余类型双击等同单击。 */
static void desk_icon_dblclick(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    int i = desk_item_index(id);
    if (i < 0) return;
    char nm[FS_NAME_MAX];
    desk_copy(nm, sizeof(nm), desk_names[i]);
    int n = desk_xlen(nm);
    int is_dir = n && nm[n - 1] == '/';
    if (is_dir) { desk_open_entry(i); return; }
    if (desk_ext_is(nm, "ce") || desk_ext_is(nm, "exe")) {
        char path[FS_PATH_MAX];
        desk_copy(path, sizeof(path), "/Desktop/");
        { int o = desk_xlen(path); int k = 0;
          while (nm[k] && o < (int)sizeof(path) - 1) path[o++] = nm[k++];
          path[o] = 0; }
        char line[FS_PATH_MAX + 8]; int lo = 0;
        line[lo++] = 'r'; line[lo++] = 'u'; line[lo++] = 'n'; line[lo++] = ' ';
        int p = 0;
        while (path[p] && lo < (int)sizeof(line) - 1) line[lo++] = path[p++];
        line[lo] = 0;
        static char dbl_cap[1024]; int rc = 0;
        shell_ssh_exec_line(line, dbl_cap, sizeof(dbl_cap), &rc);
        ser_write("GUI:desk dbl run="); ser_write(path);
        ser_write(" rc="); ser_dec((uint32_t)rc); ser_write("\n");
        return;
    }
    desk_open_entry(i);
}

/* R5 拖拽结束回调：把条目桌面坐标落持久层。phase 2 = 松手。 */
static void desk_item_drag(block_id id, int32_t dx, int32_t dy, uint8_t phase) {
    (void)dx; (void)dy;
    if (phase != 2) return;
    int i = desk_item_index(id);
    block *b = btable_get(id);
    if (i < 0 || !b) return;
    desk_layout_save(i, b->x, b->y);
}

/* v2.82 R3: 桌面条目显示为"桌面上的文件"——每个条目一个图标 + 文件名。
 * R5: 条目为根块下的自由布局容器，整块可拖；A7.6 用 BOUND_LOOSE（顶部条在屏内、
 * 可部分出屏），位置持久化到 /etc/desktop.layout；无记录条目按右侧纵向列兜底排布。 */
/* v2.83 需求 7：桌面与资源管理器共用 icon_for_entry()（此处只做转发）。 */
static uint8_t desk_item_icon(const char *name, int is_dir) {
    return icon_for_entry(name, is_dir);
}

/* 一个 UTF-8 码点的字节长度（非法序列按单字节回落，与内核 utf8_to_u16 一致）。 */
static int desk_u8_len(const char *s) {
    unsigned char c = (unsigned char)s[0];
    if (c < 0x80) return 1;
    if ((c & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) return 2;
    if ((c & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 &&
        (s[2] & 0xC0) == 0x80) return 3;
    if ((c & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 &&
        (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) return 4;
    return 1;
}

/* 标签截断：按码点计宽——ASCII 记 1 单位、其它记 2 单位，上限 9 单位，
 * 超限以 "..." 结尾。必须按码点步进，否则 UTF-8 续字节会被重复计宽，
 * 中文名字被过早截断。 */
static void desk_label(const char *name, char *out, int cap) {
    int units = 0, k = 0, o = 0;
    while (name[k] && o < cap - 3) {
        int clen = desk_u8_len(name + k);
        int u = ((unsigned char)name[k] < 128) ? 1 : 2;
        if (units + u > 9) break;           /* 9 单位 + "..." ≈ 96px 列宽 */
        if (o + clen > cap - 3) break;      /* 不留半截多字节字符 */
        for (int j = 0; j < clen; j++) out[o++] = name[k++];
        units += u;
    }
    if (name[k]) { out[o++] = '.'; out[o++] = '.'; out[o++] = '.'; }
    out[o] = 0;
}

/* 2026-12-11 需求：桌面默认快捷方式不在内核里播种——预览/ISO 会话的根 FS
 * 是只读的（fs.c ro_mode + FAT 层只读），内核写不进去，试过 write_text 旁路
 * 也在块层失败。默认 .lnk 改由镜像构建时落盘（build/mkdisk.py 的 /Desktop 段），
 * 即盘装态自带；ISO 预览要有，需先做 RAM 覆盖写，属架构改动。 */

static void build_desktop_icons(block_id root_id);

/* v2.91.1: Settings「图标大小」变更后重建桌面图标列（块几何按新档位重算）。 */
void gui_desktop_icons_rebuild(void) {
    block *r = gui_root_block();
    if (!r) return;
    build_desktop_icons(r->id);
    gui_mark_dirty(r->id);
    gui_force_next_frame();
}

static void build_desktop_icons(block_id root_id) {
    static char desk_labels[DESK_MAX_ITEMS][FS_NAME_MAX];  /* b_text 只存指针，必须常驻 */
    fs_mkdir("/Desktop");   /* 已存在则忽略 */
    char names[DESK_MAX_ITEMS][FS_NAME_MAX];
    int n = fs_enum_entries("/Desktop", names, DESK_MAX_ITEMS);
    if (n < 0) n = 0;
    if (n > DESK_MAX_ITEMS) n = DESK_MAX_ITEMS;  /* 枚举返回总数，超上限静默截断，不得越界写 desk_names/desk_labels */
    desk_n = n;
    desk_sel = -1;   /* P1-1：每轮重建桌面清空选中态 */
    desk_layout_load();

    if (n == 0) {
        /* v2.83 需求 7：桌面为空时不画任何提示（不留 "Empty"/"空桌面"），
         * 直接留空；有文件时由下面的图标列承担信息量。 */
        ser_write("DESK:empty n=0\n");
    } else {
        /* v2.91.1: 图标大小设置接入运行时（0=小 24px / 1=中 32px 现状 / 2=大 40px）。 */
        int ipref = gui_pref_iconsize();
        if (ipref < 0 || ipref > 2) ipref = 1;
        int isz = ipref == 0 ? 24 : (ipref == 2 ? 40 : 32);
        int dw  = ipref == 0 ? 76 : (ipref == 2 ? 112 : DESK_ITEM_W);
        int dh  = ipref == 0 ? 44 : (ipref == 2 ? 60  : DESK_ITEM_H);
        /* 兜底纵向列：靠右、从上到下；持久化坐标覆盖兜底位置。 */
        int fx = disp_w() - 64 - dw;
        int fy0 = 64;
        int pitch = dh + 8;
        for (int i = 0; i < n; i++) {
            char shown[FS_NAME_MAX];
            desk_copy(desk_names[i], FS_NAME_MAX, names[i]);
            desk_copy(shown, sizeof(shown), names[i]);
            int sl = desk_xlen(shown);
            int is_dir = sl && shown[sl - 1] == '/';
            if (is_dir) shown[sl - 1] = 0;      /* 标签不带尾 '/' */

            int sx = 0, sy = 0, saved = desk_save_lookup(desk_names[i], &sx, &sy);

            blk_spec item = spec_panel(LAYER_WORK, dw, dh, 0);
            item.gap = 1;
            item.role_bg = ROLE_NONE;
            item.bg = INHERIT_COLOR;
            item.align_cross = XALN_CENTER;
            item.on_click = desk_icon_click;
            item.on_dblclick = desk_icon_dblclick;
            item.on_drag = desk_item_drag;
            item.render = desk_item_render;
            item.drag_mode = DRAG_FULL;
            item.drag_bounds = BOUND_LOOSE;
            block_id it = b_column(root_id, &item);
            desk_item_blk[i] = it;
            block *pi = btable_get(it);
            /* 根块是 STACK 布局：STACK 忽略子块 px_x/anchor，只保留 moved
             * 绝对几何。兜底位置也显式落 x/y + moved=1，与可拖窗口同口径。 */
            int ix = saved ? sx : fx;
            int iy = saved ? sy : fy0 + i * pitch;
            /* 条目摆放只走声明位置 setter；px_x/px_y 为锚点偏移声明，保留直写。 */
            gui_set_pos(pi, ix, iy);
            pi->px_x = ix; pi->px_y = iy;

            blk_spec ic = spec_panel(LAYER_WORK, isz, isz, 0);
            ic.align_cross = XALN_CENTER;
            ic.tint_role = (gui_flavor() == FLAVOR_UPSTREAM) ? 5 : 3;  /* 上游：白图标；其余 accent */
            uint8_t icon_idx = desk_item_icon(shown, is_dir);
            block_id ic_id = b_icon(it, &ic, icon_idx);
            block *ic_b = btable_get(ic_id);
            if (ic_b) ic_b->icon_fit = 1;      /* P0-2：桌面图标墨迹撑满块框 */

            ser_write("DESK:item "); ser_write(shown);
            ser_write(" icon="); ser_dec((uint32_t)icon_idx);
            ser_write(" dir="); ser_dec(is_dir ? 1u : 0u); ser_write("\n");
            desk_label(shown, desk_labels[i], sizeof(desk_labels[i]));
            blk_spec lb = spec_panel(LAYER_WORK, 0, 16, 0);   /* 自然宽 + 居中，文件名才像 Windows 图标下标签 */
            lb.role_bg = ROLE_NONE;            /* P0-1r：标签去面板底色条，继承桌面背景 */
            lb.role_fg = ROLE_DESK_FG;         /* v2.92：标签随主题（原本=fg，上游白，小清新墨绿） */
            lb.bg = INHERIT_COLOR;
            lb.align_cross = XALN_CENTER;
            lb.wrap_lines = 1; lb.ellipsis = 1;
            b_text(it, &lb, desk_labels[i]);
        }
    }
    ser_write("GUI:desk items="); ser_dec((uint32_t)n); ser_write("\n");
}

/* ---- C1 任务栏实例按钮 --------------------------------------------------- */

static int tb_xlen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }

static void tb_make_label(char *out, int cap, const char *prefix, int idx) {
    xcopy_local(out, cap, prefix);
    int o = tb_xlen(out);
    int num = idx + 1;
    char tmp[12]; int m = 0;
    if (num == 0) tmp[m++] = '0';
    while (num) { tmp[m++] = (char)('0' + num % 10); num /= 10; }
    while (m && o < cap - 1) out[o++] = tmp[--m];
    out[o] = 0;
}

/* 全部查 k_inst_kinds 单表：新增 kind 只改表，不在这里加 case */
static int tb_kind_from_reg(inst_kind k) {
    if (k <= 0 || k >= INST_KIND_MAX) return 0;
    return k_inst_kinds[k].tb_kind;
}

/* 活动高亮唯一口径：按钮记录的 inst_id 与 registry 的 active 比对（04-C4.1 / F-3）。
 * 已删 legacy "槽索引 == 身份" 分支：所有组件都在 registry 登记，idx 已无产品意义。 */
static int tb_is_active(uint32_t inst_id) {
    if (!inst_id) return 0;
    const inst_rec_t *a = inst_active();
    return a && a->inst_id == inst_id;
}

static const char *tb_kind_name(int kind) {
    for (int k = INST_KIND_TERM; k < INST_KIND_MAX; k++)
        if (k_inst_kinds[k].name && k_inst_kinds[k].tb_kind == kind)
            return k_inst_kinds[k].name;
    return "?";
}

/* 汇总当前在跑实例：主源 = registry inst_iterate() 投影（04-C4.1）。
 * P4-c 遗留兜底：BR 尚未登记 registry，暂保留私有池扫描；term/NP/IM/FM 已全量走 registry。 */
static int tb_icon_for_act(int act) {
    const shell_app_t *a = app_by_act(act);
    return a ? a->icon : 3;
}

/* 采集在跑实例：tb_kind、registry 实例类型、inst_id、标题。 */
static int tb_collect(int *kind, inst_kind *kindk, uint32_t *inst_id,
                      char (*labels)[24], int cap) {
    int n = 0;
    inst_rec_t recs[TB_MAX];
    int nr = inst_iterate(recs, TB_MAX);
    /* 主源已是唯一来源：所有组件（含 browser）都在 registry 登记，不再有私有兜底扫描。 */
    for (int i = 0; i < nr && n < cap; i++) {
        kind[n]    = tb_kind_from_reg(recs[i].kind);
        kindk[n]   = recs[i].kind;
        inst_id[n] = recs[i].inst_id;
        xcopy_local(labels[n], 24, recs[i].title ? recs[i].title : "?");
        n++;
    }
    return n;
}

/* 该动作码当前是否有在跑实例（固定项运行态指示）。 */
static int tb_app_running(int act) {
    inst_kind k = app_inst_kind(act);
    if (!k) return 0;
    inst_rec_t recs[GUI_REG_CAP];
    int nr = inst_iterate(recs, GUI_REG_CAP);
    for (int i = 0; i < nr; i++)
        if (recs[i].kind == k && recs[i].inst_id) return 1;
    return 0;
}

static void tb_btn_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    tb_entry_t *e = bl ? (tb_entry_t *)bl->usr : 0;
    if (!e) return;
    if (e->pinned) { shell_focus_or_launch(e->act); return; }
    if (!e->inst_id) return;
    /* 已激活且未最小化 → 再点最小化；否则聚焦 / 还原（gui_focus_set 负责 unmin）。 */
    const inst_rec_t *a = inst_active();
    block *w = 0;
    inst_rec_t recs[GUI_REG_CAP];
    int nr = inst_iterate(recs, GUI_REG_CAP);
    for (int i = 0; i < nr; i++)
        if (recs[i].inst_id == e->inst_id) { w = btable_get(recs[i].root); break; }
    if (a && a->inst_id == e->inst_id && w && !w->mined) {
        w->mined = 1; w->visible = 0;
        w->dirty_layout = 1; w->dirty_paint = 1;
        gui_focus_set(0);
        gui_mark_dirty(gui_root_block()->id);
        gui_force_next_frame();
        ser_write("TBAR:min click inst="); ser_dec(e->inst_id); ser_write("\n");
    } else {
        gui_focus_set(e->inst_id);
    }
}

/* v2.92 上游主题：任务钮换装——活动亮蓝 / 空闲暗蓝 + 白字粗体 + 3D 凸起。 */
static void tb_style_btn(block *bb, int active) {
    const struct style *tok = gui_active_style();
    if (!bb) return;
    if (tok->flavor != FLAVOR_UPSTREAM) return;
    bb->st.role_bg = ROLE_NONE;
    bb->st.bg = active ? tok->task_active : tok->task_idle;
    /* 上游经典任务钮文字为黑色（灰/亮蓝底上黑字）；其余主题跟随桌面前景色。 */
    bb->st.role_fg = (tok->flavor == FLAVOR_UPSTREAM) ? ROLE_FG : ROLE_DESK_FG;
    if (tok->bold_title) bb->font_bold = 1;
}

static void tb_rebuild(void) {
    if (!taskbar_id || !tb_slot) return;
    block *slot = btable_get(tb_slot);
    if (slot) {
        while (slot->first_child) b_remove(slot->first_child->id);
    }
    tb_n = 0;
    /* 固定应用按钮（左侧）：图标 + 标签；点击聚焦在跑实例或启动。 */
    for (int i = 0; i < pin_n && tb_n < TB_MAX; i++) {
        const shell_app_t *a = app_by_act(pin_list[i]);
        if (!a) continue;
        tb_entry_t *e = &tb_ent[tb_n];
        e->kind = 0; e->kindk = 0; e->inst_id = 0;
        e->act = a->act; e->pinned = 1;
        e->running = tb_app_running(a->act);
        xcopy_local(e->label, 24, app_label(a));
        blk_spec b = spec_panel(LAYER_CHROME, 0, 24, 1);
        /* 在跑固定项用面板底（运行态指示）；未运行回落到任务栏 bar 底。 */
        b.role_bg = e->running ? ROLE_PANEL : ROLE_BAR;
        b.pad_l = 6; b.pad_r = 6; b.gap = 6;
        b.align_cross = XALN_CENTER;
        b.on_click = tb_btn_click;
        block_id bid = b_row(tb_slot, &b);
        b.usr = e;
        blk_spec ic = spec_panel(LAYER_CHROME, 16, 16, 0);
        ic.tint_role = (gui_flavor() == FLAVOR_UPSTREAM) ? 5 : 3;
        b_icon(bid, &ic, a->icon);
        b_text(bid, 0, e->label);
        e->btn = bid;
        tb_style_btn(btable_get(bid), tb_is_active(e->inst_id));
        tb_n++;
    }
    int kind[TB_MAX];
    inst_kind kindk[TB_MAX];
    uint32_t inst_id[TB_MAX];
    char labels[TB_MAX][24];
    int n = tb_collect(kind, kindk, inst_id, labels, TB_MAX);
    /* T-2026-12-13-11：固定项已占 tb_n 个槽，第二段必须再判总上界。
     * 当前 PIN_MAX+GUI_REG_CAP 恰好等于 TB_MAX，属“刚好不溢出”的脆弱
     * 不变量，加守卫防止任一常量单独调大后越界写 tb_ent[]。 */
    for (int i = 0; i < n && tb_n < TB_MAX; i++) {
        int act = app_act_from_kind(kindk[i]);
        tb_entry_t *e = &tb_ent[tb_n];
        e->kind = kind[i]; e->kindk = kindk[i];
        e->inst_id = inst_id[i]; e->act = act;
        e->pinned = 0; e->running = 1;
        xcopy_local(e->label, 24, labels[i]);
        blk_spec b = spec_panel(LAYER_CHROME, 0, 24, 1);
        b.role_bg = ROLE_PANEL;
        b.pad_l = 6; b.pad_r = 6; b.gap = 6;
        b.align_cross = XALN_CENTER;
        b.on_click = tb_btn_click;
        block_id bid = b_row(tb_slot, &b);
        b.usr = e;
        blk_spec ic = spec_panel(LAYER_CHROME, 16, 16, 0);
        ic.tint_role = (gui_flavor() == FLAVOR_UPSTREAM) ? 5 : 3;
        b_icon(bid, &ic, tb_icon_for_act(act));
        b_text(bid, 0, e->label);
        e->btn = bid;
        tb_style_btn(btable_get(bid), tb_is_active(e->inst_id));
        tb_n++;
    }
    layout_run();
    /* 此处手动 layout_run 会清脏位，故补整子树强制重绘：动态重建的按钮
     * 在手动布局后脏位被清，整子树补标画脏，否则本帧损伤矩形不覆盖任务栏，
     * 按钮底色/文字不上屏。（附则 D4：整子树强制重绘，不做矩形并集） */
    gui_mark_dirty(tb_slot);
}

/* 每帧轮询：实例集合变化才重建按钮；否则只刷新活动高亮。 */
static void tb_poll(void) {
    if (!taskbar_id) return;
    int kind[TB_MAX];
    inst_kind kindk[TB_MAX];
    uint32_t inst_id[TB_MAX];
    char labels[TB_MAX][24];
    int n = tb_collect(kind, kindk, inst_id, labels, TB_MAX);
    uint32_t sig = 2166136261u;
    for (int i = 0; i < n; i++) {
        sig = sig * 31u + (uint32_t)kind[i];
        sig = sig * 131u + inst_id[i];
        for (const char *p = labels[i]; *p; p++) sig = sig * 33u + (uint32_t)*p;
    }
    if (sig != tb_sig) {
        tb_rebuild();
        tb_sig = sig;
    }
    for (int i = 0; i < tb_n; i++) {
        block *bb = btable_get(tb_ent[i].btn);
        if (!bb) continue;
        int act = tb_is_active(tb_ent[i].inst_id);
        if (bb->focused != act) {
            bb->focused = act;
            tb_style_btn(bb, act);
            gui_mark_dirty(bb->id);
        }
    }
}

/* 探针打点：转储当前任务栏条目（kind / 编号 / 标签 / 活动）。 */
static void tb_dump(void) {
    for (int i = 0; i < tb_n; i++) {
        ser_write("TB:entry kind=");
        ser_write(tb_kind_name(tb_ent[i].kind));

        ser_write(" label="); ser_write(tb_ent[i].label);
        ser_write(" active="); ser_dec(tb_is_active(tb_ent[i].inst_id) ? 1 : 0);
        ser_write("\n");
    }
}

/* 探针打点：registry 实时在跑实例投影（inst_iterate 产品路径读取，04-C4.1）。
 * 每行 REG:live n=<条数> active=<inst_id> | id= kind= active= title=... */
static void gui_probe_rlive(void) {
    inst_rec_t recs[16];
    int n = inst_iterate(recs, 16);
    const inst_rec_t *a = inst_active();
    ser_write("REG:live n="); ser_dec((uint32_t)n);
    ser_write(" active="); ser_dec(a ? a->inst_id : 0);
    for (int i = 0; i < n; i++) {
        ser_write(" | id="); ser_dec(recs[i].inst_id);
        ser_write(" kind="); ser_dec((uint32_t)recs[i].kind);
        ser_write(" active="); ser_dec(recs[i].active);
        ser_write(" title="); ser_write(recs[i].title ? recs[i].title : "?");
    }
    ser_write("\n");
}

static void clock_refresh(int force) {
    rtc_time_t t;
    rtc_read(&t);
    char clk[16];
    int o = 0;
    /* 上游经典时钟只显示 24h HH:MM（上游 cde_time_text：5 字符，无秒）；
     * 其余主题保持 HH:MM:SS 不变。 */
    int up_clock = (gui_active_style()->flavor == FLAVOR_UPSTREAM);
    clk[o++] = (char)('0' + t.hour / 10); clk[o++] = (char)('0' + t.hour % 10);
    clk[o++] = ':';
    clk[o++] = (char)('0' + t.minute / 10); clk[o++] = (char)('0' + t.minute % 10);
    if (!up_clock) {
        clk[o++] = ':';
        clk[o++] = (char)('0' + t.second / 10); clk[o++] = (char)('0' + t.second % 10);
    }
    clk[o] = 0;
    if (!force && clock_last[0] && strcmp_probe(clk, clock_last) == 0) return;
    for (int i = 0; i < 16; i++) clock_last[i] = clk[i];
    block *tb = btable_get(clock_text_blk);
    if (tb) {
        tb->text = clock_last;
        gui_mark_dirty(tb->id);   /* 只打自身脏位，不整树重排 */
    }
}

void gui_demo_build(void) {
    gui_style_load();   /* 开机 / 进桌面读取 /etc/style 档位，默认 app */
    /* v2.92：先读个性化主题风格（/etc/desk.cfg skin=，探针可覆盖），
     * 原本主题再回落 /etc/cde.conf 的 theme(light/dark) + accent。 */
    theme_apply_cfg_token(theme_cfg_skin());
    block *root = gui_root_block();
    root->w = disp_w(); root->h = disp_h();
    root->pad_l = 64; root->pad_r = 64; root->pad_t = 64; root->pad_b = 64;
    block_id root_id = root->id;

    /* 桌面底色：全出血贴屏，忽略父级 padding。 */
    blk_spec bg = spec_panel(LAYER_BG, disp_w(), disp_h(), 0);
    bg.on_click = desk_blank_click;   /* P1-1：点桌面空白取消选中，不触发打开 */
    bg.render = desk_bg_render;       /* v2.92：小清新壁纸图案（其余档 no-op） */
    block_id bg_id = b_rect(root_id, &bg);
    btable_get(bg_id)->bleed = 1;

    /* v2.83 需求 6：开机不再自建示例面板；只有菜单 `launch demo` 或显式探针
     * （gui sample / shot-*）才建。空桌面由桌面图标列承担信息量。 */
    if (probe_with_sample) demo_add_sample();

    /* 任务栏：全出血贴底，宽 = 屏宽，交叉轴 END 钉下边缘。高度两档：默认 32，高 48。 */
    taskbar_h = probe_tb_high ? DISP_TASKBAR + 16 : DISP_TASKBAR;
    blk_spec bar_tb = spec_panel(LAYER_CHROME, disp_w(), taskbar_h, 0);
    bar_tb.role_bg = ROLE_TASKBAR;    /* v2.92：随主题渐变/配色（原本=原 bar 色） */
    bar_tb.align_cross = XALN_END;
    bar_tb.pad_l = 8; bar_tb.pad_r = 8;   /* v2.82 R1 P1-1: symmetric side padding */
    taskbar_id = b_row(root_id, &bar_tb);
    block *taskbar = btable_get(taskbar_id);
    taskbar->bleed = 1;
    /* v2.82 R1 P1-1: distribute the row so Start stays at the left edge and
     * the clock block is pinned to the right edge (no elastic spacer block). */
    taskbar->align_main = ALN_SPACE_BETWEEN;

    /* P1-4：Start 走按钮语汇（panel 底 + 1px 描边），与任务钮同一套控件形态 */
    blk_spec start = spec_panel(LAYER_CHROME, 72, 24, 0);
    start.pad_l = 4;
    start.icon = 8;   /* 品牌：CatOS 猫头入 Start 按钮（icon_glyph_run 统一绘制） */
    start.align_cross = XALN_CENTER;
    start.role_bg = ROLE_PANEL;
    start.border_w = 1;
    start.on_click = gui_menu_toggle;
    {
        const struct style *tk = gui_active_style();
        if (tk->flavor == FLAVOR_UPSTREAM) {
            /* 上游经典：灰面 3D 凸起 Start 钮 + 彩色四格窗徽 + 黑色文字
             * （上游 paint_taskbar：box_rect 凸起灰钮，黑字，四色 3x3 旗徽）。 */
            start.req_w = 84;
            start.pad_l = 28; start.pad_r = 6;
            start.icon = 0;
            start.role_bg = ROLE_BAR;
            start.role_fg = ROLE_FG;
            start.border_w = 1;
            start.render = up_start_logo_render;
        } else if (tk->flavor == FLAVOR_FRESH) {
            /* 小清新：薄荷胶囊 Start 钮（圆角 + 无描边） */
            start.role_bg = ROLE_NONE;
            start.bg = tk->start_a;
            start.role_fg = ROLE_TITLE_FG;
            start.border_w = 0;
            start.req_w = 76;
        }
    }
    start_id = b_button(taskbar_id, &start, trs("Start", "开始"));
    { block *sb0 = btable_get(start_id); if (sb0) sb0->click_on_up = 1; }
    /* 按钮自带文本（b_button 第三参），不要再挂第二个 text 叶子：
     * 双文本会让 "Start" 与译文各画一次，并在按钮框外露出 ".t" 残字（回归修复） */

    /* C1：运行实例按钮容器（Start 与时钟之间）；按钮由 tb_poll 按在跑实例填充。 */
    blk_spec tb_s = spec_panel(LAYER_CHROME, 0, 24, 0);
    tb_s.role_bg = ROLE_NONE;   /* v2.92：透明槽，继承任务栏渐变（原先默认灰底） */
    tb_s.gap = 4;
    tb_s.align_cross = XALN_CENTER;
    tb_slot = b_row(taskbar_id, &tb_s);

    blk_spec clk_s = spec_panel(LAYER_CHROME, 180, 24, 0);
    clk_s.role_bg = ROLE_NONE;  /* v2.92：透明，时钟叠在任务栏渐变上 */
    clk_s.align_main = ALN_END;
    clk_s.align_cross = XALN_CENTER;
    clk_s.pad_l = 4;
    clock_row = b_row(taskbar_id, &clk_s);
    blk_spec clk_txt = spec_panel(LAYER_CHROME, 64, 16, 0);
    clk_txt.role_bg = ROLE_NONE;
    clk_txt.align_cross = XALN_CENTER;
    clk_txt.role_fg = ROLE_DESK_FG;    /* v2.92：任务栏文字随主题（上游白/小清新墨绿） */
    clock_text_blk = b_text(clock_row, &clk_txt, "00:00:00");
    if (gui_active_style()->bold_title) {
        block *cb0 = btable_get(clock_text_blk);
        if (cb0) cb0->font_bold = 1;
    }
    clock_refresh(1);

    /* T-32：预览模式常驻角标（任务栏时钟左侧，不遮挡操作；跟令牌配色走）。 */
    if (boot_mode_is_preview()) {
        blk_spec pv = spec_panel(LAYER_CHROME, 88, 20, 1);
        pv.align_cross = XALN_CENTER;
        pv.role_bg = ROLE_PANEL;
        pv.role_fg = ROLE_ACCENT;
        blk_spec pvt = spec_panel(LAYER_CHROME, 80, 16, 0);
        pvt.align_cross = XALN_CENTER;
        pvt.role_fg = ROLE_ACCENT;
        block_id pv_row = b_row(clock_row, &pv);
        preview_badge_id = b_text(pv_row, &pvt, trs("PREVIEW", "预览"));
        ser_write("PREVIEW:badge=1\n");
    } else {
        preview_badge_id = 0;
        ser_write("PREVIEW:badge=0\n");
    }

    /* T-32：首次进入一次性提示（顶部居中浮层，点一下关掉；不挡任务栏/图标）。 */
    if (boot_mode_is_preview() && !preview_note_shown) {
        preview_note_shown = 1;
        blk_spec nt = spec_panel(LAYER_TOAST, 520, 44, 1);
        nt.role_bg = ROLE_BAR;
        nt.border_w = 1;
        nt.overflow = OVF_VISIBLE;
        nt.inert = 0;
        nt.on_click = preview_note_dismiss;
        preview_note_id = b_rect(root_id, &nt);
        {
            /* COLUMN 父块不消费 HCENTER/px_y；用 moved 坐标钉在顶部居中，
             * 只占 44px 高，不压任务栏和桌面图标。 */
            block *nb = btable_get(preview_note_id);
            /* 2026-12-11：原来钉在 y=72（顶部居中），正好压在窗口标题条/工具条上，
             * 浏览器地址栏被整条盖住（用户反馈"输入框看不清"）。改到任务栏上方
             * 的底部居中，仍不压任务栏与桌面图标，也不挡任何窗口顶栏。 */
            if (nb) gui_set_pos(nb, (disp_w() - 520) / 2, disp_h() - 84);
        }
        blk_spec ntx = spec_panel(LAYER_TOAST, 500, 24, 0);
        ntx.align_main = ALN_CENTER;
        ntx.role_fg = ROLE_ACCENT;
        b_text(preview_note_id, &ntx,
               trs("Preview mode: browsing only - changes are NOT saved",
                   "预览模式：仅可浏览，改动不会保存"));
        ser_write("PREVIEW:notice=1\n");
    }

    pins_load();
    build_desktop_icons(root_id);

    /* T-32 判据：预览模式角标。只读会话在桌面右上角常驻一条可读标识，
     * 硬盘安装态（ro_mode_active()=0）不出现——用户一眼能分辨“这是 ISO
     * 体验态，改动不落盘”。串口同步打 IB:preview-badge 供门禁取证。 */
    /* 说明：桌面右上角的第二枚角标已与上面任务栏常驻角标去重（合流后
     * ro_mode 与 boot_mode 是同一判据，保留两枚会造成双角标）。这里只留
     * 串口兼容锚点，T-31/T-33 老证据脚本仍能取到。 */
    if (ro_mode_active()) {
        ser_write("IB:preview-badge shown\n");
    }
}

/* ================= v2.92 个性化主题风格（原本 / 小清新 / 上游） ============= */

/* 依据持久层的主题风格 + 明暗档，把令牌推到活动样式。
 * 小清新 / 上游 固定配色；原本主题沿用 /etc/cde.conf 的 theme + accent。 */
static void theme_apply_cfg_token(int skin) {
    const char *sc = cdeconf_scheme();
    int light = (gui_probe_light_override >= 0) ? gui_probe_light_override :
                (sc && *sc && strcmp_probe(sc, "light") == 0);
    gui_theme_set(gui_flavor_token(skin, light));
    /* v2.95：强调色对全部主题档生效（High Contrast 自身黄强调除外，由令牌固定）。 */
    if (skin != FLAVOR_HIGH_CONTRAST) {
        unsigned argb;
        if (cdeconf_accent_rgb(&argb) == 0)
            gui_token_set_accent((uint32_t)argb);
    }
}

/* 当前应生效的主题风格：探针覆盖优先，否则读 /etc/desk.cfg skin=。 */
static int theme_cfg_skin(void) {
    if (gui_probe_skin_override >= 0) return gui_probe_skin_override;
    return cdeconf_skin();
}

/* 小清新壁纸图案：斜向波点 + 柔白云朵 + 薄荷小星点（底色渐变由 paint 按
 * ROLE_BG + desk_grad 画；这里只叠图案，只在 fresh 档生效）。 */
static void desk_bg_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    if (!tok->desk_pattern) return;
    int W = b->w, H = b->h;
    if (W <= 0 || H <= 0) return;
    if (W > disp_w()) W = disp_w();
    if (H > disp_h()) H = disp_h();
    int bx = b->x, by = b->y;
    /* 1) 柔白波点（48px 错行网格） */
    for (int gy = 22; gy < H - 6; gy += 48) {
        int off = ((gy / 48) & 1) ? 24 : 0;
        for (int gx = 22 + off; gx < W - 6; gx += 48) {
            gui_fill_round_rect(bx + gx, by + gy, 5, 5, 2, tok->desk_pat);
        }
    }
    /* 2) 云朵：按位置预混的柔白圆角团（不透明，贴合渐变底色） */
    {
        static const int cl[4][3] = { { 7, 11, 132 }, { 57, 8, 156 }, { 72, 39, 118 }, { 10, 60, 124 } };
        for (int i = 0; i < 4; i++) {
            int cx = W * cl[i][0] / 100, cy = H * cl[i][1] / 100, cw = cl[i][2];
            if (cw > W / 4) cw = W / 4;
            uint32_t bgc = gui_mix_rgb(tok->desk_top, tok->desk_bot, cy * 256 / (H > 0 ? H : 1));
            uint32_t cc = gui_mix_rgb(bgc, 0xFFFFFFu, 128);
            gui_fill_round_rect(bx + cx, by + cy + 8, cw, 20, 10, cc);
            gui_fill_round_rect(bx + cx + cw / 8, by + cy, cw * 5 / 10, 24, 12, cc);
            gui_fill_round_rect(bx + cx + cw * 42 / 100, by + cy + 5, cw * 46 / 100, 18, 9, cc);
        }
    }
    /* 3) 薄荷小星点（十字闪光）+ 点缀小圆 */
    {
        static const int sp[6][2] = { { 16, 30 }, { 44, 20 }, { 80, 24 }, { 26, 70 }, { 62, 62 }, { 88, 76 } };
        for (int i = 0; i < 6; i++) {
            int sx = W * sp[i][0] / 100, sy = H * sp[i][1] / 100;
            gui_fill_rect(bx + sx - 5, by + sy, 11, 2, tok->desk_pat2);
            gui_fill_rect(bx + sx, by + sy - 5, 2, 11, tok->desk_pat2);
            gui_fill_rect(bx + sx - 1, by + sy - 1, 4, 4, tok->desk_pat2);
            gui_fill_round_rect(bx + sx + 26, by + sy + 22, 6, 6, 3, tok->desk_pat2);
        }
    }
}

/* 上游 Start 按钮：彩色四格窗徽（红/绿/蓝/黄 2x2）叠在按钮左侧。 */
static void up_start_logo_render(block_id id) {
    block *b = btable_get(id);
    if (!b || b->w < 24 || b->h < 16) return;
    int x = b->x + 7, y = b->y + (b->h - 17) / 2;
    gui_fill_rect(x,      y,      8, 8, 0xB91C1Cu);
    gui_fill_rect(x + 9,  y,      8, 8, 0x0B6E4Fu);
    gui_fill_rect(x,      y + 9,  8, 8, 0x1E3A8Au);
    gui_fill_rect(x + 9,  y + 9,  8, 8, 0xFDE68Au);
}

/* 切换个性化主题风格（设置页 / 终端 skin 命令共用）。
 * persist=1 时落盘 /etc/desk.cfg skin=（探针覆盖态下不落盘）。 */
void gui_skin_apply(int skin, int persist) {
    if (skin < 0 || skin >= FLAVOR_N) return;
    if (persist && gui_probe_skin_override < 0) cdeconf_save_skin(skin);
    theme_apply_cfg_token(skin);
    gui_settings_on_skin_change(skin);   /* 设置窗开着则延迟重建（窗控/圆角随档） */
    gui_repaint_all();
    gui_force_next_frame();
}

/* v2.82 R1 P0-1: live theme sync from the shell.  Maps the active scheme onto
 * the GUI token palette and forces the whole tree to repaint, so a desktop
 * that is already built follows `theme light|dark` immediately instead of
 * waiting for the next gui_demo_build().  If no tree exists yet this only
 * caches the token; gui_demo_build() re-derives it from cdeconf_scheme() too. */
void gui_theme_sync_scheme(const char *scheme) {
    /* v2.95：明暗模式跟随 scheme；High Contrast 自身忽略明暗，令牌固定。 */
    int light = scheme && *scheme && strcmp_probe(scheme, "light") == 0;
    gui_theme_set(gui_flavor_token(gui_flavor(), light));
    /* I2: keep the accent= override across a theme switch. */
    {
        unsigned argb;
        if (cdeconf_accent_rgb(&argb) == 0)
            gui_token_set_accent((uint32_t)argb);
    }
    gui_force_next_frame();
}

/* B12: 开始菜单行文案重解析（定义在 menu_open 状态声明之后）。 */
static void menu_lang_sync(void);

/* B12: 运行时语言切换同步（推模型）。由 shell `lang en|zh` 在 lang_set() 之后
 * 调用——返回 0（已持久化）与 -2（只读盘 session-only，内存态已切）都调，
 * 会话内可见。
 *
 * 边界：CE 程序文案来自 PE 内嵌字面量，不经内核文案层；当前 ABI 没有 UI 语言
 * 查询槽，也没有切换通知回调，已运行的 CE 窗口本批不跟随重译（后续 ABI 缺口，
 * 见 artifacts/nightshift/B12-方案.md §4），不在此假装覆盖。
 *
 * 树未建（无 gui_root_block()）时 no-op：下次创建时点本就按当前 g_lang 求值。
 * 文案重写只在命令路径执行；paint 回调只读已写好的常驻缓冲，不分配、不重解析。 */
void gui_lang_sync(void) {
    block *root = gui_root_block();
    if (!root) return;
    txt_cache_reset();
    term_lang_sync();
    fm_lang_sync();
    br_lang_sync();
    np_lang_sync();
    st_lang_sync();
    sak_lang_sync();
    menu_lang_sync();
    /* 任务栏标签跟注册表标题缓冲走：实例标题已重写，重建按钮刷新投影。 */
    tb_rebuild();
    gui_repaint_all();
    gui_force_next_frame();
}

/* ---- 开始菜单（LAYER_OVERLAY，模态） ---------------------------------- */

static block_id menu_root = 0;
static int      menu_open = 0;

/* B12: 开始菜单行文案重解析。动作项按动作码映射回 app_en/app_zh 对；
 * 示例行单独重译；Raise 行（待 raise 块标题）随实例标题缓冲由任务栏/注册表口径覆盖。 */
static void menu_lang_sync(void) {
    if (!menu_open) return;
    for (int i = 0; i < menu_row_n; i++) {
        block *row = btable_get(menu_row_ids[i]);
        if (!row) continue;
        const char *label = 0;
        if (menu_row_kind[i] == MENU_ROW_ACTION ||
            menu_row_kind[i] == MENU_ROW_PIN) {
            if (menu_row_arg[i] == ACT_SHUTDOWN) {
                label = trs(menu_off_en, menu_off_zh);
            } else {
                const shell_app_t *a = app_by_act(menu_row_arg[i]);
                if (a) label = trs(a->en, a->zh);
            }
        }
        if (!label) continue;
        for (block *c = row->first_child; c; c = c->next_sibling) {
            if (c->kind == BLK_TEXT) { c->text = label; gui_mark_dirty(c->id); break; }
        }
    }
}

static void id_label(block_id id, char *out) {
    const char *pre = "block ";
    int o = 0;
    while (*pre) out[o++] = *pre++;
    char num[10]; int n = 0;
    if (id == 0) num[n++] = '0';
    while (id) { num[n++] = (char)('0' + id % 10); id /= 10; }
    while (n) out[o++] = num[--n];
    out[o] = 0;
}

static void menu_clear_inert(void) {
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (b) b->inert = 0;
    }
}

static int menu_collect(block_id *out, int cap) {
    int n = 0;
    for (uint32_t id = 1; id <= btable_capacity() && n < cap; id++) {
        block *b = btable_get(id);
        if (b && b->layer == LAYER_WORK && b->focusable) out[n++] = id;
    }
    return n;
}

/* 行容器自身可能不挂文本，标签在其首个子文本块上；取用于加速键匹配。 */
static const char *row_label(block *r) {
    if (!r) return 0;
    if (r->text) return r->text;
    for (block *c = r->first_child; c; c = c->next_sibling)
        if (c->text) return c->text;
    return 0;
}

/* 按行身份查找：kind 匹配且 arg 匹配；找不到返回 -1。 */
static int menu_row_find(uint8_t kind, int32_t arg) {
    for (int i = 0; i < menu_row_n; i++)
        if (menu_row_kind[i] == kind && menu_row_arg[i] == arg) return i;
    return -1;
}

/* ---- 应用注册表 / 固定列表（任务 A/B 共用） -------------------------------- */

static const shell_app_t *app_by_act(int act) {
    for (unsigned i = 0; i < SHELL_APP_N; i++)
        if (shell_apps[i].act == act) return &shell_apps[i];
    return 0;
}

static const char *app_label(const shell_app_t *a) {
    return a ? trs(a->en, a->zh) : "?";
}

/* 动作码 → 注册表实例类型（0 = 不在 registry 登记，只能启动）。 */
static inst_kind app_inst_kind(int act) {
    switch (act) {
    case ACT_NOTEPAD: return INST_KIND_NP;
    case ACT_FILES:   return INST_KIND_FM;
    case ACT_IMAGES:  return INST_KIND_IM;
    case ACT_BROWSER: return INST_KIND_BR;
    case ACT_SETTINGS:return INST_KIND_SET;
    case ACT_TASKMGR: return INST_KIND_TM;
    case ACT_TERM:    return INST_KIND_TERM;
    default:          return 0;
    }
}

static int pin_index(int act) {
    for (int i = 0; i < pin_n; i++) if (pin_list[i] == act) return i;
    return -1;
}
static int pin_is_pinned(int act) { return pin_index(act) >= 0; }

/* 注册表实例类型 → 内置应用动作码（任务栏运行按钮取同一套图标）。 */
static int app_act_from_kind(inst_kind k) {
    switch (k) {
    case INST_KIND_NP:  return ACT_NOTEPAD;
    case INST_KIND_FM:  return ACT_FILES;
    case INST_KIND_IM:  return ACT_IMAGES;
    case INST_KIND_BR:  return ACT_BROWSER;
    case INST_KIND_SET: return ACT_SETTINGS;
    case INST_KIND_TM:  return ACT_TASKMGR;
    case INST_KIND_TERM:return ACT_TERM;
    default:            return 0;
    }
}

/* 只读会话（preview/ISO）：固定列表只留内存，不写盘、不假报成功。 */
static void pins_load(void) {
    pin_n = 0;
    pin_ro = (boot_mode_is_preview() || ro_mode_active()) ? 1 : 0;
    if (pin_ro) { ser_write("PIN:read-only session, memory-only\n"); return; }
    char buf[128]; buf[0] = 0;
    if (cfg_get(PIN_PATH, PIN_CFGKEY, buf, (int)sizeof(buf) - 1) <= 0) return;
    char *q = buf;
    while (*q) {
        char *p = q;
        while (*q && *q != ',' && *q != ' ' && *q != '\n') q++;
        if (*q) *q++ = 0;
        while (*p == ' ') p++;
        int act = 0, any = 0;
        while (*p >= '0' && *p <= '9') { act = act * 10 + (*p - '0'); p++; any = 1; }
        if (any && pin_n < PIN_MAX && app_by_act(act) && pin_index(act) < 0)
            pin_list[pin_n++] = act;
    }
}

static void pins_save(void) {
    if (pin_ro) {
        ser_write("PIN:read-only, not persisted\n");
        con_write("taskbar: read-only session, pins not saved\n");
        return;
    }
    if (pin_n == 0) { fs_delete(PIN_PATH); return; }  /* 全部取消固定：清配置 */
    char buf[128]; int o = 0;
    for (int i = 0; i < pin_n; i++) {
        char num[8]; int k = 0, v = pin_list[i];
        if (!v) num[k++] = '0';
        while (v) { num[k++] = (char)('0' + v % 10); v /= 10; }
        while (k) buf[o++] = num[--k];
        if (i < pin_n - 1) buf[o++] = ',';
    }
    buf[o] = 0;
    if (cfg_set(PIN_PATH, PIN_CFGKEY, buf) != 0) {
        ser_write("PIN:cfg-set failed (read-only or busy)\n");
        con_write("taskbar: could not save pins\n");
    }
}

static void pin_toggle(int act) {
    int ix = pin_index(act);
    if (ix >= 0) {
        for (int i = ix; i < pin_n - 1; i++) pin_list[i] = pin_list[i + 1];
        pin_n--;
    } else if (pin_n < PIN_MAX) {
        pin_list[pin_n++] = act;
    }
    pins_save();
}

/* 启动一个内置应用（菜单/固定按钮共用）。关机/重启不走这里，统一在
 * on_menu_row 经 dirty 保护后调 sys_shutdown()。 */
static void shell_app_launch(int act) {
    switch (act) {
    case ACT_NOTEPAD:     gui_notepad_open(0); break;
    case ACT_FILES:       gui_filemgr_open(0); break;
    case ACT_IMAGES:      gui_images_open(0);  break;
    case ACT_BROWSER:     gui_browser_open(0); break;
    case ACT_SETTINGS:    gui_settings_open(); break;
    case ACT_TERM:        gui_term_open();     break;
    case ACT_CALC:        gui_calc_open();     break;
    case ACT_TASKMGR:     gui_taskmgr_open(0); break;
    case ACT_INSTALLER:   /* 安装器走 shell/TUI，菜单不直接开窗 */ break;
    default: break;
    }
}

/* 固定按钮：已有在跑实例则聚焦，否则启动。 */
static void shell_focus_or_launch(int act) {
    inst_kind k = app_inst_kind(act);
    if (k) {
        inst_rec_t recs[GUI_REG_CAP];
        int nr = inst_iterate(recs, GUI_REG_CAP);
        for (int i = 0; i < nr; i++) {
            if (recs[i].kind == k && recs[i].inst_id) {
                gui_focus_set(recs[i].inst_id);
                return;
            }
        }
    }
    shell_app_launch(act);
}

/* 执行一个菜单动作码（v2.92：从 on_menu_row 抽出，供上游菜单的关机按钮等复用）。 */
static void menu_run_action(int32_t arg) {
    if (arg == ACT_SHUTDOWN || arg == ACT_REBOOT) {
        /* R17: dirty-notepad guard, same rule as the terminal path.  Only
         * a live notepad window can be dirty; a closed one must not block. */
        int mode = (arg == ACT_REBOOT) ? 1 : 0;
        if (gui_notepad_active() && gui_notepad_dirty()) {
            const char *np = gui_notepad_path();
            ser_write("SHUTDOWN: result=refused reason=notepad-dirty action=");
            ser_write(mode ? "reboot" : "shutdown");
            ser_write(" path="); ser_write(np ? np : "?");
            ser_write("\n");
            con_write("power: refused -- unsaved notepad (");
            con_write(np ? np : "?");
            con_write(")\n");
            return;
        }
        sys_shutdown(mode);
    } else if (arg == ACT_DOCUMENTS) {
        fs_mkdir("/Documents");
        gui_filemgr_open("/Documents");
    } else if (arg == ACT_COMPUTER) {
        gui_filemgr_open("/");
    } else if (arg == ACT_HELP) {
        gui_browser_open(0);
    } else {
        shell_app_launch((int)arg);
    }
}

static void on_menu_row(block_id id, int32_t lx, int32_t ly) {
    block *row = btable_get(id);
    if (!row) return;
    uint8_t kind = MENU_ROW_NONE;
    int32_t arg = 0;
    for (int i = 0; i < menu_row_n; i++)
        if (menu_row_ids[i] == id) { kind = menu_row_kind[i]; arg = menu_row_arg[i]; break; }
    /* Separator row: no-op, keep the menu open (no close, no action). */
    if (kind == MENU_ROW_NONE) return;
    /* 顺序硬约束：先收菜单再执行动作。gui_menu_close() 会把全局 key hook
     * 清空，若先 open 组件再 close，组件刚装的键盘钩子会被这一清抹掉，
     * 表现为"窗口打开了但一个字都打不进去"（R4 终端无法输入根因）。 */
    gui_menu_close();
    switch (kind) {
    case MENU_ROW_RAISE:
        gui_focus_raise((block_id)arg);
        break;
    case MENU_ROW_ACTION:
    case MENU_ROW_PIN:
        menu_run_action(arg);
        break;
    default:
        break;
    }
}

/* 右键：固定 / 取消固定到任务栏。菜单保持打开；固定列表变更后重建菜单。 */
static void on_menu_row_rclick(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    for (int i = 0; i < menu_row_n; i++) {
        if (menu_row_ids[i] != id) continue;
        if (menu_row_kind[i] != MENU_ROW_ACTION &&
            menu_row_kind[i] != MENU_ROW_PIN) return;
        if (menu_row_arg[i] == ACT_SHUTDOWN || menu_row_arg[i] == ACT_REBOOT) return;
        pin_toggle((int)menu_row_arg[i]);
        if (menu_open) { gui_menu_close(); gui_menu_open(); }
        tb_rebuild();
        return;
    }
}

/* ---- D 轮 overlay 几何契约（规格 §16 新增规格） -------------------------- */
/* 求解顺序（固定，不可调换）：
 *   1. 期望尺寸（shrink-to-content：列布局按内容收敛自然宽高）；
 *   2. 按可用区钳制宽高（max_w/max_h = 屏幕 − 任务栏带 − 安全边距）；
 *   3. 最后才定锚点 / 放置方向（place above|below，空间不足 flip 到另一侧），
 *      再把整框 clamp 回屏内安全区。
 * 新字段语义：anchor 锚定参照（Start 按钮左边）、place 上方/下方、flip 翻侧、
 * clamp 钳制进可用区、max_w/max_h 尺寸上限。overlay 与任务栏不同父，不套 §14。 */
#define MENU_SAFE   8
#define MENU_GAP    8

static int menu_place_above = 1;   /* 1=above 任务栏之上；0=below（翻转后） */
static int menu_flip        = 0;
static int menu_natural_h   = 0;

/* v2.90：b_text 只存指针不拷贝串——分组头字母曾用栈缓冲 char g[2] 传入，
 * 函数返回后悬空，27 个分组头全渲染成 '?'。改存常驻缓冲。 */
static char menu_grp_buf[32][2];
static int  menu_grp_n;

/* v2.90：搜索框随全局 caret 相位闪烁。空搜索词时光标停在左端，占位文本
 * 带一个前导空格把文字让开光标位。 */
static void menu_search_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    if (!gui_caret_visible()) return;
    const char *s = menu_search[0] ? menu_search : "";
    int x = b->x + gui_text_width_utf8(s);
    int y = b->y + (b->h > 16 ? (b->h - 16) / 2 : 0);
    gui_fill_rect(x, y, 2, 16, gui_active_style()->accent);
}

/* A row that accepts focus/activation: separator (MENU_ROW_NONE) rows are
 * skipped by keyboard navigation and ignored by Enter/mouse click. */
static int row_is_active(int i) {
    return i >= 0 && i < menu_row_n && menu_row_kind[i] != MENU_ROW_NONE;
}

/* 从 from 起（含）找第一个可激活行；没有则回绕到开头。-1 = 一个都没有。 */
static int menu_nth_active(int from) {
    for (int step = 0; step < menu_row_n; step++) {
        int i = from + step;
        if (i >= menu_row_n) i -= menu_row_n;
        if (row_is_active(i)) return i;
    }
    return -1;
}

/* 焦点态：选中行用选中底/选中文字反色（可见焦点环），失焦回落到角色底色。 */
static void menu_paint_sel(void) {
    const struct style *tok = gui_active_style();
    for (int i = 0; i < menu_row_n; i++) {
        block *r = btable_get(menu_row_ids[i]);
        if (!r) continue;
        int on = (i == menu_sel);
        r->focused = on;
        if (on) {
            r->st.bg = tok->menu_sel_bg;
            r->st.fg = tok->menu_sel_fg;
            r->st.role_bg = 0;
        } else {
            r->st.bg = 0; r->st.fg = 0;   /* 回落到角色色，不固化白色哨兵 */
            /* v2.92 上游：行底继承父栏（左白/右钢蓝），不再刷任务栏色 */
            r->st.role_bg = (tok->flavor == FLAVOR_UPSTREAM) ? ROLE_NONE : ROLE_BAR;
        }
#ifndef CATOS_PF_AB_DIRTY
        gui_mark_dirty(r->id);
#endif
    }
    PF_RAG(menu_paint_sel);
}

static int menu_key(int code, void *ud) {
    (void)ud;
    if (!menu_open) return 0;
    gui_caret_poke();   /* 按键即重置闪烁相位：光标先保持可见半秒再闪 */
    switch (code) {
    case KB_UP: {
        if (menu_row_n <= 0) return 1;
        int cur = row_is_active(menu_sel) ? menu_sel : -1;
        int next = cur;
        for (int step = 0; step < menu_row_n; step++) {
            next = (next <= 0) ? menu_row_n - 1 : next - 1;
            if (row_is_active(next)) break;
        }
        if (row_is_active(next)) { menu_sel = next; menu_paint_sel(); }
        return 1;
    }
    case KB_DOWN: {
        if (menu_row_n <= 0) return 1;
        int cur = row_is_active(menu_sel) ? menu_sel : -1;
        int next = cur;
        for (int step = 0; step < menu_row_n; step++) {
            next = (next >= menu_row_n - 1) ? 0 : next + 1;
            if (row_is_active(next)) break;
        }
        if (row_is_active(next)) { menu_sel = next; menu_paint_sel(); }
        return 1;
    }
    case 10: {  /* Enter：执行选中项；未选中时启动第一个命中项；分隔行 no-op */
        int i = row_is_active(menu_sel) ? menu_sel : menu_nth_active(0);
        if (i < 0) return 1;
        menu_sel = i;
        block *r = btable_get(menu_row_ids[i]);
        if (r && r->on_click) r->on_click(r->id, 0, 0);
        return 1;
    }
    case 27:   /* Esc：关闭菜单（与全局 Esc 路径一致，钩子消费） */
        gui_menu_close(); return 1;
    case 8: {  /* Backspace：删除搜索词末位，重建列表 */
        int n = 0; while (menu_search[n]) n++;
        if (n > 0) { menu_search[n - 1] = 0; menu_refresh(); }
        return 1;
    }
    default: {
        /* 可打印字母进入搜索框过滤；菜单打开期间未匹配的键一律吞掉，
         * 不得漏进背后的输入框。 */
        int c = code;
        if (c >= 'A' && c <= 'Z') c += 32;
        if (c >= 'a' && c <= 'z') {
            int n = 0; while (menu_search[n]) n++;
            if (n < 23) { menu_search[n] = (char)c; menu_search[n + 1] = 0; }
            menu_refresh();
            return 1;
        }
        return 0;
    }
    }
}

static int menu_match(const char *label, const char *needle) {
    if (!needle[0]) return 1;
    char n[24]; int k = 0;
    for (const char *p = needle; *p && k < 23; p++) {
        char c = *p; if (c >= 'A' && c <= 'Z') c += 32; n[k++] = c;
    }
    n[k] = 0;
    for (const char *p = label; *p; p++) {
        int q = 0;
        while (n[q] && p[q]) {
            char d = p[q]; if (d >= 'A' && d <= 'Z') d += 32;
            if (d != n[q]) break;
            q++;
        }
        if (!n[q]) return 1;
    }
    return 0;
}

static void menu_refresh(void) {
    if (menu_open) gui_menu_close();
    gui_menu_open();
}

static void menu_register(uint8_t kind, int32_t arg, block_id id) {
    if (menu_row_n >= MENU_MAX) return;
    menu_row_ids[menu_row_n] = id;
    menu_row_kind[menu_row_n] = kind;
    menu_row_arg[menu_row_n] = arg;
    menu_row_n++;
}

/* 去掉加速键 &，大小写不敏感比较：x 排在 y 前返回 1。 */
static int app_ci_less(const char *x, const char *y) {
    char a[24], b[24]; int n = 0;
    for (const char *p = x; *p && n < 23; p++) { if (*p != '&') a[n++] = *p; }
    a[n] = 0; n = 0;
    for (const char *p = y; *p && n < 23; p++) { if (*p != '&') b[n++] = *p; }
    b[n] = 0;
    int i = 0;
    while (a[i] && b[i]) {
        char ca = (char)(a[i] | 32), cb = (char)(b[i] | 32);
        if (ca != cb) return ca < cb;
        i++;
    }
    return !a[i] && b[i];
}

/* 一行应用条目：图标 + 标签；pinned=1 登记为固定项（右键切换固定）。 */
static block_id menu_app_row(block_id parent, const shell_app_t *a, int pinned) {
    /* req_w=0：跟随主列宽度（父列 XALN_STRETCH 拉满），不再写死 252。 */
    blk_spec row = spec_panel(LAYER_OVERLAY, 0, 24, 0);
    row.pad_l = 8; row.gap = 6;
    /* 行自身在父列里横向拉满（align_cross 对父列是水平轴）；行内图标/文字
     * 的纵向居中改由各自 align_cross 负责（对父 ROW 是垂直轴）。 */
    row.align_cross = XALN_STRETCH;
    row.on_click = on_menu_row;
    row.on_rclick = on_menu_row_rclick;
    block_id rid = b_row(parent, &row);
    { block *r = btable_get(rid); if (r) r->click_on_up = 1; }
    blk_spec ic = spec_panel(LAYER_OVERLAY, 16, 16, 0);
    ic.tint_role = 3; ic.align_cross = XALN_CENTER;
    b_icon(rid, &ic, a->icon);
    block_id txid = b_text(rid, 0, app_label(a));
    { block *tb = btable_get(txid); if (tb) tb->align_cross = XALN_CENTER; }
    menu_register(pinned ? MENU_ROW_PIN : MENU_ROW_ACTION, a->act, rid);
    return rid;
}


/* ---- v2.92 上游主题：经典两栏开始菜单（白底左栏 + 钢蓝右栏） ------------ */
static int menu_up_allprog = 0;

static void menu_up_search_render(block_id id) {
    block *b = btable_get(id);
    if (!b || b->w < 8 || b->h < 8) return;
    int x = b->x, y = b->y, w = b->w, h = b->h;
    gui_fill_rect(x, y, w, h, 0xFFFFFFu);
    gui_draw_border(x, y, w, h, 0x000000u, 1);
    gui_fill_rect(x + 1, y + 1, w - 2, 1, 0x6B7280u);
    gui_fill_rect(x + 1, y + 1, 1, h - 2, 0x6B7280u);
}

static void menu_up_tri_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    for (int i = 0; i < 5; i++)
        gui_fill_rect(b->x + 2 + i, b->y + 4 + i, 1, (5 - i) * 2, 0x000000u);
}

/* 右栏顶部向日葵头像（浅蓝底 + 16×16 像素花瓣/棕盘/茎叶，2× 整数放大）。
 * v2.92.3 P2-5: 旧几何圆叠加在 40px 槽内锯齿明显；改为 16×16 位图掩码整数放大，
 * 边缘齐整、与经典主题位图语汇一致。 */
static const uint16_t up_avatar_petal[16] = {
    0x0000,0x0E70,0x0E70,0x0E70,0x742E,0x781E,0x700E,0x0000,
    0x700E,0x781E,0x742E,0x0E70,0x0E70,0x0E70,0x0000,0x0000 };
static const uint16_t up_avatar_center[16] = {
    0x0000,0x0000,0x0000,0x0000,0x03C0,0x07E0,0x0FF0,0x0FF0,
    0x0FF0,0x07E0,0x03C0,0x0000,0x0000,0x0000,0x0000,0x0000 };
static const uint16_t up_avatar_green[16] = {
    0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,0x0000,
    0x0000,0x0000,0x0000,0x0180,0x1188,0x0180,0x0180,0x0180 };
static void up_avatar_mask(int x0, int y0, const uint16_t *m, uint32_t rgb) {
    for (int r = 0; r < 16; r++) {
        uint16_t bits = m[r];
        for (int c = 0; c < 16; c++) {
            if (!(bits & (1u << (15 - c)))) continue;
            gui_fill_rect(x0 + c * 2, y0 + r * 2, 2, 2, rgb);
        }
    }
}
static void menu_up_avatar_render(block_id id) {
    block *b = btable_get(id);
    if (!b || b->w < 16) return;
    int x = b->x, y = b->y, w = b->w, h = b->h;
    gui_fill_rect(x, y, w, h, 0xBFD9F2u);
    gui_draw_border(x, y, w, h, 0x1E3A5Fu, 1);
    int sx = x + (w - 32) / 2, sy = y + (h - 32) / 2;
    if (sx < x + 2) sx = x + 2;
    if (sy < y + 2) sy = y + 2;
    up_avatar_mask(sx, sy, up_avatar_green, 0x3F7D3Au);
    up_avatar_mask(sx, sy, up_avatar_petal, 0xF7C948u);
    up_avatar_mask(sx, sy, up_avatar_center, 0x6B4226u);
}

static void menu_up_power_render(block_id id) {
    block *b = btable_get(id);
    if (!b || b->w < 10) return;
    int x = b->x, y = b->y, w = b->w, h = b->h;
    uint32_t ink = 0xE5484Du;
    int cx = x + w / 2;
    gui_fill_rect(cx - 1, y + 1, 2, h / 2, ink);
    gui_fill_rect(cx - w / 2 + 2, y + 4, 2, h - 6, ink);
    gui_fill_rect(cx + w / 2 - 4, y + 4, 2, h - 6, ink);
    gui_fill_rect(cx - w / 2 + 3, y + h - 4, w - 6, 2, ink);
}

static void menu_up_allprog_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    menu_up_allprog = !menu_up_allprog;
    menu_refresh();
}

static void menu_up_shutdown_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_menu_close();
    menu_run_action(ACT_SHUTDOWN);
}

static block_id menu_up_app_row(block_id parent, const shell_app_t *a, int pinned) {
    blk_spec row = spec_panel(LAYER_OVERLAY, 0, 30, 0);
    row.role_bg = ROLE_NONE;
    row.pad_l = 8; row.gap = 10; row.align_cross = XALN_STRETCH;
    row.on_click = on_menu_row; row.on_rclick = on_menu_row_rclick;
    block_id rid = b_row(parent, &row);
    { block *r = btable_get(rid); if (r) r->click_on_up = 1; }
    blk_spec ic = spec_panel(LAYER_OVERLAY, 18, 18, 0);
    ic.role_bg = ROLE_NONE;
    ic.tint_role = 3; ic.align_cross = XALN_CENTER;
    b_icon(rid, &ic, a->icon);
    block_id txid = b_text(rid, 0, app_label(a));
    { block *tb = btable_get(txid); if (tb) tb->align_cross = XALN_CENTER; }
    menu_register(pinned ? MENU_ROW_PIN : MENU_ROW_ACTION, a->act, rid);
    return rid;
}

static void menu_up_feat_row(block_id parent, const shell_app_t *a, const char *nm) {
    const struct style *tok = gui_active_style();
    blk_spec row = spec_panel(LAYER_OVERLAY, 0, 42, 0);
    row.role_bg = ROLE_NONE;
    row.pad_l = 8; row.gap = 10; row.align_cross = XALN_STRETCH;
    row.on_click = on_menu_row; row.on_rclick = on_menu_row_rclick;
    block_id rid = b_row(parent, &row);
    { block *r = btable_get(rid); if (r) r->click_on_up = 1; }
    blk_spec ic = spec_panel(LAYER_OVERLAY, 24, 24, 0);
    ic.role_bg = ROLE_NONE;
    ic.tint_role = 3; ic.align_cross = XALN_CENTER;
    b_icon(rid, &ic, a->icon);
    block_id txid = b_text(rid, 0, nm);
    { block *tb = btable_get(txid); if (tb) { tb->align_cross = XALN_CENTER;
        if (tok->bold_title) tb->font_bold = 1; } }   /* v2.92.3 审美 P1: 走令牌，不硬编码 */
    menu_register(MENU_ROW_ACTION, a->act, rid);
}

static void menu_up_build(block_id root_id) {
    const struct style *tok = gui_active_style();
    blk_spec menu = spec_panel(LAYER_OVERLAY, 0, 0, 1);
    menu.role_bg = ROLE_NONE; menu.bg = tok->bar; menu.role_fg = ROLE_FG;
    menu.pad_l = menu.pad_r = menu.pad_t = menu.pad_b = 3;
    menu.gap = 0;
    menu_root = b_row(root_id, &menu);
    block *mr = btable_get(menu_root);
    mr->moved = 1;

    /* 左栏：白底主列 */
    blk_spec left = spec_panel(LAYER_OVERLAY, 238, 0, 0);
    left.role_bg = ROLE_NONE; left.bg = 0xFFFFFFu; left.role_fg = ROLE_FG;
    left.pad_l = 8; left.pad_r = 8; left.pad_t = 10; left.pad_b = 8;
    left.gap = 2; left.align_cross = XALN_STRETCH;
    block_id lid = b_column(menu_root, &left);

    if (menu_search[0] || menu_up_allprog) {
        blk_spec ac = spec_panel(LAYER_OVERLAY, 0, 0, 0);
        ac.role_bg = ROLE_NONE;
        ac.grow = 1; ac.align_cross = XALN_STRETCH;
        ac.overflow = OVF_SCROLL;
        block_id apps_col = b_column(lid, &ac);
        const shell_app_t *sorted[SHELL_APP_N];
        int sn = 0;
        for (unsigned i = 0; i < SHELL_APP_N; i++) {
            const shell_app_t *a = &shell_apps[i];
            if (!a->visible) continue;
            if (!menu_match(app_label(a), menu_search) &&
                !menu_match(a->en, menu_search)) continue;
            sorted[sn++] = a;
        }
        for (int i = 1; i < sn; i++) {
            const shell_app_t *t = sorted[i]; int j = i - 1;
            while (j >= 0 && app_ci_less(t->en, sorted[j]->en)) {
                sorted[j + 1] = sorted[j]; j--;
            }
            sorted[j + 1] = t;
        }
        for (int i = 0; i < sn; i++) menu_up_app_row(apps_col, sorted[i], 0);
    } else {
        static const int feat[4] = { ACT_FILES, ACT_TERM, ACT_NOTEPAD, ACT_SETTINGS };
        for (int i = 0; i < 4; i++) {
            const shell_app_t *a = app_by_act(feat[i]);
            if (!a) continue;
            const char *nm = (i == 0) ? trs("My Computer", "我的电脑")
                           : (i == 1) ? trs("Terminal", "终端")
                           : (i == 2) ? trs("Editor", "记事本")
                                      : trs("Settings", "设置");
            menu_up_feat_row(lid, a, nm);
        }
        blk_spec sp = spec_panel(LAYER_OVERLAY, 0, 0, 0); sp.role_bg = ROLE_NONE; sp.grow = 1;
        b_column(lid, &sp);
        blk_spec sep = spec_panel(LAYER_OVERLAY, 0, 2, 0);
        sep.role_bg = ROLE_NONE; sep.bg = tok->line;
        b_rect(lid, &sep);
        blk_spec apr = spec_panel(LAYER_OVERLAY, 0, 28, 0);
        apr.role_bg = ROLE_NONE;
        apr.pad_l = 8; apr.gap = 6; apr.align_cross = XALN_STRETCH;
        apr.on_click = menu_up_allprog_click;
        block_id apid = b_row(lid, &apr);
        blk_spec tri = spec_panel(LAYER_OVERLAY, 10, 12, 0);
        tri.role_bg = ROLE_NONE;
        tri.align_cross = XALN_CENTER; tri.render = menu_up_tri_render;
        b_rect(apid, &tri);
        block_id apt = b_text(apid, 0, trs("All programs", "所有程序"));
        { block *tb = btable_get(apt); if (tb) { tb->align_cross = XALN_CENTER;
            if (tok->bold_title) tb->font_bold = 1; } }   /* v2.92.3 审美 P1: 走令牌 */
    }

    /* 底部搜索框（内凹白框 + 放大镜 + 占位/已输入词） */
    blk_spec sr = spec_panel(LAYER_OVERLAY, 0, 30, 0);
    sr.role_bg = ROLE_NONE; sr.bg = 0xFFFFFFu; sr.role_fg = ROLE_FG;
    sr.pad_l = 6; sr.pad_r = 6; sr.gap = 6; sr.align_cross = XALN_STRETCH;
    sr.render = menu_up_search_render;
    block_id srid = b_row(lid, &sr);
    blk_spec mg = spec_panel(LAYER_OVERLAY, 14, 14, 0);
    mg.role_bg = ROLE_NONE;
    mg.tint_role = 3; mg.align_cross = XALN_CENTER;
    b_icon(srid, &mg, 1);
    blk_spec stx = spec_panel(LAYER_OVERLAY, 0, 16, 0);
    stx.role_bg = ROLE_NONE;
    stx.grow = 1; stx.align_cross = XALN_CENTER;
    menu_search_text = b_text(srid, &stx,
        menu_search[0] ? menu_search : trs(" Search programs and files", " 搜索程序和文件"));
    { block *sb = btable_get(menu_search_text);
      if (sb) { sb->render = menu_search_render; sb->st.fg = menu_search[0] ? 0x111827u : 0x6B7280u; } }

    /* 右栏：钢蓝底 */
    blk_spec rail = spec_panel(LAYER_OVERLAY, 172, 0, 0);
    rail.role_bg = ROLE_NONE; rail.bg = tok->menu_rail_bg; rail.role_fg = ROLE_DESK_FG;
    rail.pad_l = 10; rail.pad_r = 10; rail.pad_t = 12; rail.pad_b = 10;
    rail.gap = 4; rail.align_cross = XALN_STRETCH;
    block_id rid = b_column(menu_root, &rail);

    blk_spec urow = spec_panel(LAYER_OVERLAY, 0, 46, 0);
    urow.role_bg = ROLE_NONE;
    urow.gap = 8; urow.align_cross = XALN_STRETCH;
    block_id urid = b_row(rid, &urow);
    blk_spec av = spec_panel(LAYER_OVERLAY, 40, 40, 0);
    av.role_bg = ROLE_NONE;
    av.align_cross = XALN_CENTER; av.render = menu_up_avatar_render;
    b_rect(urid, &av);
    {
        blk_spec ut = spec_panel(LAYER_OVERLAY, 0, 16, 0);
        ut.role_bg = ROLE_NONE;
        ut.grow = 1; ut.align_cross = XALN_CENTER; ut.role_fg = ROLE_DESK_FG;
        block_id utid = b_text(urid, &ut, "root");
        block *utb = btable_get(utid);
        if (utb && tok->bold_title) utb->font_bold = 1;   /* v2.92.3 审美 P1: 走 bold_title 令牌 */
    }
    blk_spec rsep = spec_panel(LAYER_OVERLAY, 0, 1, 0);
    rsep.role_bg = ROLE_NONE; rsep.bg = tok->line;
    b_rect(rid, &rsep);

    {
        static const int ract[4] = { ACT_DOCUMENTS, ACT_COMPUTER, ACT_SETTINGS, ACT_HELP };
        static const uint8_t ricon[4] = { 3, ICON_APP_FILES, 2, 6 };
        for (int i = 0; i < 4; i++) {
            const char *nm = (i == 0) ? trs("Documents", "文档")
                           : (i == 1) ? trs("Computer", "计算机")
                           : (i == 2) ? trs("Control Panel", "控制面板")
                                      : trs("Help and Support", "帮助和支持");
            blk_spec rr = spec_panel(LAYER_OVERLAY, 0, 26, 0);
            rr.role_bg = ROLE_NONE;
            rr.pad_l = 6; rr.gap = 8; rr.align_cross = XALN_STRETCH;
            rr.on_click = on_menu_row;
            block_id rrid = b_row(rid, &rr);
            { block *r = btable_get(rrid); if (r) r->click_on_up = 1; }
            blk_spec ic = spec_panel(LAYER_OVERLAY, 16, 16, 0);
            ic.role_bg = ROLE_NONE;
            ic.tint_role = 5; ic.align_cross = XALN_CENTER;
            b_icon(rrid, &ic, ricon[i]);
            block_id txid = b_text(rrid, 0, nm);
            { block *tb = btable_get(txid); if (tb) { tb->align_cross = XALN_CENTER; tb->st.role_fg = ROLE_DESK_FG; } }
            menu_register(MENU_ROW_ACTION, ract[i], rrid);
        }
    }
    blk_spec rsp = spec_panel(LAYER_OVERLAY, 0, 0, 0); rsp.role_bg = ROLE_NONE; rsp.grow = 1;
    b_column(rid, &rsp);
    {
        blk_spec sdb = spec_panel(LAYER_OVERLAY, 0, 32, 1);
        sdb.role_bg = ROLE_NONE; sdb.bg = 0x16306Bu; sdb.role_fg = ROLE_DESK_FG;
        sdb.pad_l = 10; sdb.pad_r = 8; sdb.gap = 8; sdb.align_cross = XALN_STRETCH;
        sdb.on_click = menu_up_shutdown_click;
        block_id sdid = b_row(rid, &sdb);
        { block *r = btable_get(sdid); if (r) r->click_on_up = 1; }
        blk_spec pi = spec_panel(LAYER_OVERLAY, 12, 14, 0);
        pi.role_bg = ROLE_NONE;
        pi.align_cross = XALN_CENTER; pi.render = menu_up_power_render;
        b_rect(sdid, &pi);
        block_id sdt = b_text(sdid, 0, trs("Shut down", "关机"));
        { block *tb = btable_get(sdt); if (tb) { tb->align_cross = XALN_CENTER; tb->st.role_fg = ROLE_DESK_FG;
            if (tok->bold_title) tb->font_bold = 1; } }   /* v2.92.3 审美 P1: 走 bold_title 令牌 */
    }
}

void gui_menu_open(void) {
    if (menu_open) return;
    block_id root_id = gui_root_block()->id;

    menu_row_n = 0;
    menu_grp_n = 0;
    int up_menu = (gui_active_style()->flavor == FLAVOR_UPSTREAM);
    block *mr = 0;
    if (up_menu) {
        /* v2.92 上游：经典两栏开始菜单 */
        menu_up_build(root_id);
    } else {

    blk_spec menu = spec_panel(LAYER_OVERLAY, 0, 0, 2);
    /* pad 6：圆角 r16 的弧内缩量 r*(1-cos45°)≈4.7px，内边距 ≥5 才能保证
     * 子块矩形完全落在圆角轮廓内（不把方角填色漏到弧外）。 */
    menu.pad_l = 6; menu.pad_r = 6; menu.pad_t = 6; menu.pad_b = 6; menu.gap = 6;
    /* 不声明 align_cross=STRETCH：根 STACK 会把直挂子块纵向拉到父内容框高，
     * 首次 layout 把菜单自然高顶成 896（页面撑满大半屏、内容只占上段）。 */
    /* §16.1 菜单外框 r16：圆角必须声明在逐角字段上，body/shadow/halo 才用
     * 同一圆角轮廓（只写 st.corner_radius 不参与绘制判定）。 */
    menu.corner_tl = menu.corner_tr = menu.corner_br = menu.corner_bl = 16;
    /* Win10 骨架：根为左右两行栏——左窄栏（头像 + 弹簧 + 重启/关机），
     * 右主列（搜索 + 固定 + A–Z 全部应用）；宽 ≈1/3 屏，高按内容收敛贴任务栏上方。 */
    menu_root = b_row(root_id, &menu);
    mr = btable_get(menu_root);
    mr->moved = 1;   /* 浮层固定锚点，根 STACK 布局不得改写其绝对位置 */
    mr->st.corner_radius = 16;   /* §16.1 菜单外框 r16 */

    /* ---- 左窄栏 ---- */
    /* 76 宽 + 按钮 68：8px 字体下 "Shutdown"(8 字符=64px) 不再被裁尾。 */
    blk_spec rail = spec_panel(LAYER_OVERLAY, 76, 0, 0);
    /* 在父 ROW 里纵向拉伸到整行高（子块居中由各自 align_cross 负责）；
     * 头像贴顶、弹簧撑开、Restart/Shutdown 贴底。 */
    rail.gap = 6; rail.align_cross = XALN_STRETCH;
    block_id rail_id = b_column(menu_root, &rail);

    blk_spec av = spec_panel(LAYER_OVERLAY, 40, 40, 0);
    av.tint_role = 3; av.align_cross = XALN_CENTER;
    b_icon(rail_id, &av, 8);   /* 头像占位：复用 Start 猫头图标 */

    blk_spec rail_sp = spec_panel(LAYER_OVERLAY, 0, 0, 0);
    rail_sp.grow = 1;
    b_column(rail_id, &rail_sp);

    blk_spec reb = spec_panel(LAYER_OVERLAY, 68, 28, 1);
    reb.align_cross = XALN_CENTER; reb.role_bg = ROLE_PANEL;
    reb.on_click = on_menu_row;
    block_id reb_id = b_button(rail_id, &reb, trs(menu_reb_en, menu_reb_zh));
    menu_register(MENU_ROW_ACTION, ACT_REBOOT, reb_id);
    blk_spec power = spec_panel(LAYER_OVERLAY, 68, 28, 1);
    power.align_cross = XALN_CENTER; power.role_bg = ROLE_PANEL;
    power.on_click = on_menu_row;
    block_id pow_id = b_button(rail_id, &power, trs(menu_off_en, menu_off_zh));
    menu_register(MENU_ROW_ACTION, ACT_SHUTDOWN, pow_id);

    /* ---- 右主列 ---- */
    blk_spec main = spec_panel(LAYER_OVERLAY, 0, 0, 0);
    main.gap = 6; main.grow = 1; main.align_cross = XALN_STRETCH;
    block_id main_id = b_column(menu_root, &main);

    /* 搜索行：放大镜图标 + 搜索框文本（占位提示）。 */
    blk_spec sr = spec_panel(LAYER_OVERLAY, 0, 24, 1);
    sr.pad_l = 6; sr.pad_r = 6; sr.gap = 6; sr.align_cross = XALN_STRETCH;
    block_id sr_id = b_row(main_id, &sr);
    blk_spec sic = spec_panel(LAYER_OVERLAY, 16, 16, 0);
    sic.tint_role = 3; sic.align_cross = XALN_CENTER;
    b_icon(sr_id, &sic, 1);
    blk_spec stx = spec_panel(LAYER_OVERLAY, 0, 16, 0);
    stx.grow = 1; stx.align_cross = XALN_CENTER;
    menu_search_text = b_text(sr_id, &stx,
        menu_search[0] ? menu_search : trs(" Search apps", " 搜索应用"));
    { block *sb = btable_get(menu_search_text); if (sb) sb->render = menu_search_render; }

    int searching = menu_search[0] != 0;

    /* 固定网格（无搜索词时展示；固定项右键可取消）。3 列瓷砖布局。 */
    if (!searching && pin_n > 0) {
        blk_spec ph = spec_panel(LAYER_OVERLAY, 0, 14, 0);
        b_text(main_id, &ph, trs("Pinned", "固定"));
        const shell_app_t *pins[PIN_MAX]; int pn = 0;
        for (int i = 0; i < pin_n && pn < PIN_MAX; i++) {
            const shell_app_t *a = app_by_act(pin_list[i]);
            if (a) pins[pn++] = a;
        }
        for (int r0 = 0; r0 < pn; r0 += 3) {
            blk_spec prow = spec_panel(LAYER_OVERLAY, 0, 0, 0);
            prow.gap = 4; prow.align_cross = XALN_CENTER;
            block_id pid = b_row(main_id, &prow);
            for (int c = 0; c < 3 && r0 + c < pn; c++) {
                const shell_app_t *a = pins[r0 + c];
                blk_spec tile = spec_panel(LAYER_OVERLAY, 76, 52, 0);
                tile.align_cross = XALN_CENTER; tile.gap = 2;
                tile.on_click = on_menu_row;
                tile.on_rclick = on_menu_row_rclick;
                block_id t = b_column(pid, &tile);
                menu_register(MENU_ROW_PIN, a->act, t);
                blk_spec tic = spec_panel(LAYER_OVERLAY, 28, 28, 0);
                tic.tint_role = 3;
                b_icon(t, &tic, a->icon);
                b_text(t, 0, app_label(a));
            }
        }
    }

    /* 所有应用：过滤词命中标签即显示；先按英文名（忽略 & 与大小写）排序，
     * 再按首字母分组，列表超高由主列 OVF_SCROLL 内部滚动。 */
    blk_spec ah = spec_panel(LAYER_OVERLAY, 0, 14, 0);
    b_text(main_id, &ah, trs("All apps", "所有应用"));
    blk_spec ac = spec_panel(LAYER_OVERLAY, 0, 0, 0);
    ac.grow = 1; ac.align_cross = XALN_STRETCH;
    ac.overflow = OVF_SCROLL;
    block_id apps_col = b_column(main_id, &ac);

    const shell_app_t *sorted[SHELL_APP_N];
    int sn = 0;
    for (unsigned i = 0; i < SHELL_APP_N; i++) {
        const shell_app_t *a = &shell_apps[i];
        if (!a->visible) continue;
        if (!menu_match(app_label(a), menu_search) &&
            !menu_match(a->en, menu_search)) continue;
        sorted[sn++] = a;
    }
    for (int i = 1; i < sn; i++) {
        const shell_app_t *t = sorted[i]; int j = i - 1;
        while (j >= 0 && app_ci_less(t->en, sorted[j]->en)) {
            sorted[j + 1] = sorted[j]; j--;
        }
        sorted[j + 1] = t;
    }
    char last_grp = 0;
    for (int i = 0; i < sn; i++) {
        const shell_app_t *a = sorted[i];
        char grp = '#';
        for (const char *p = a->en; *p; p++) {
            if ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z')) {
                grp = (*p >= 'a' && *p <= 'z') ? (char)(*p - 32) : *p;
                break;
            }
        }
        if (grp != last_grp) {
            /* b_text 只保存指针：字母必须放进常驻缓冲，不能放栈上。 */
            const char *gl = "?";
            if (menu_grp_n < 32) {
                menu_grp_buf[menu_grp_n][0] = grp;
                menu_grp_buf[menu_grp_n][1] = 0;
                gl = menu_grp_buf[menu_grp_n++];
            }
            blk_spec gh = spec_panel(LAYER_OVERLAY, 0, 14, 0);
            b_text(apps_col, &gh, gl);
            last_grp = grp;
        }
        menu_app_row(apps_col, a, 0);
    }

    /* 探针超高例：追加若干合成行，强制内容高度超过 max_h，走内部滚动。 */
    if (probe_menu_tall) {
        static char tall_labels[16][16];
        for (int t = 0; t < 16 && menu_row_n < MENU_MAX; t++) {
            blk_spec row = spec_panel(LAYER_OVERLAY, 0, 24, 0);
            row.pad_l = 8;
            row.on_click = on_menu_row;
            block_id tid = b_row(apps_col, &row);
            menu_register(MENU_ROW_NONE, 0, tid);
            int o = 0; const char *pre = "Item ";
            while (*pre) tall_labels[t][o++] = *pre++;
            tall_labels[t][o++] = (char)('1' + t); tall_labels[t][o] = 0;
            b_text(tid, 0, tall_labels[t]);
        }
    }

    }   /* end !up_menu */
    mr = btable_get(menu_root);

    layout_run();   /* ① shrink-to-content：按内容收敛自然宽高 */
    menu_natural_h = mr->h;

    /* ② 按可用区钳制（屏幕 − 任务栏带 − 安全边距）。 */
    block *tb = btable_get(taskbar_id);
    block *st = btable_get(start_id);
    int avail_l = MENU_SAFE;
    int avail_r = disp_w() - MENU_SAFE;
    int avail_t = MENU_SAFE;
    int avail_b = tb ? tb->y - MENU_GAP : disp_h() - MENU_SAFE;
    int max_w = avail_r - avail_l;
    int max_h = avail_b - avail_t;

    /* 宽 ≈1/3 屏；高按内容收敛（上限 = 可用区高），底边贴任务栏上方 MENU_GAP；
     * 列表超高（自然高 > max_h）时仍由内部 OVF_SCROLL 滚动。旧实现 mh=max_h
     * 把菜单强行撑满可用区，看起来上对齐贴顶。 */
    int mw = up_menu ? 416 : max_w / 3;
    if (mw > max_w) mw = max_w;
    if (mw < 180) mw = 180;   /* 窄屏下限，保证两栏可读 */
    int mh = menu_natural_h;
    if (mh <= 0 || mh > max_h) mh = max_h;
    mr->max_w = (int16_t)max_w;
    mr->max_h = (int16_t)max_h;
    mr->req_w = mw; mr->req_h = mh;   /* 二次 measure 保留钳制后的视口尺寸 */
    mr->w = mw; mr->h = mh;
    mr->overflow = OVF_SCROLL;
    mr->scroll_y = 0;

    /* ③ 定锚点 / 方向：锚 Start 左边，默认 above（底边贴任务栏上沿）；
     * 上方空间不足则 flip 到任务栏下方；最后 clamp 回屏内安全区。 */
    int ax = st ? st->x : MENU_SAFE;
    menu_place_above = 1; menu_flip = 0;
    int y = avail_b - mh;
    if (y < avail_t) {
        menu_place_above = 0; menu_flip = 1;
        y = (tb ? tb->y + tb->h : disp_h() - MENU_SAFE) + MENU_GAP;
    }
    int x = ax;
    if (x + mw > avail_r) x = avail_r - mw;
    if (x < avail_l) x = avail_l;
    if (y < avail_t) y = avail_t;
    if (y + mh > disp_h() - MENU_SAFE) y = disp_h() - MENU_SAFE - mh;
    /* 绝对几何只经声明 setter 落：旧实现直接写 mr->x/y 后 layout_run，
     * 但 layout 只认 pos_x/pos_y（moved=1），结果菜单被放回 0,0。
     * 见 T-2026-12-01-01 / 证据 artifacts/final-shots-r4/10-menu.png。 */
    gui_set_geom(mr, mw, mh);
    gui_set_pos(mr, x, y);
    layout_run();

    menu_sel = menu_row_n > 0 ? 0 : -1;   /* 打开即预选首项（既有口径） */
    menu_paint_sel();
    if (probe_menu_tall) menu_scroll_bottom();
    gui_modal_inert(menu_root);
    gui_set_key_hook(menu_key, 0);
    menu_open = 1;
    gui_caret_poke();
}

void gui_menu_close(void) {
    if (!menu_open) return;
    if (menu_root) { b_remove(menu_root); menu_root = 0; }
    menu_clear_inert();
    gui_set_key_hook(0, 0);
    menu_row_n = 0; menu_sel = -1;
    menu_search[0] = 0; menu_search_text = 0;
    menu_up_allprog = 0;
    menu_open = 0;
}

int gui_menu_is_open(void) { return menu_open; }

/* v2.83 Alt+字母加速键：菜单未开则先打开（预选首项）；已开则按行标签 `&X`
 * 直达匹配并高亮该行。任何 Alt+字母都由本路径吞掉，不落到背后输入框。
 * 返回 1 = 已消费；非字母返回 0。 */
int gui_menu_accel(int code) {
    int c = code;
    if (c >= 'A' && c <= 'Z') c += 32;
    if (c < 'a' || c > 'z') return 0;
    if (!menu_open) gui_menu_open();
    if (menu_row_n <= 0) return 1;
    for (int i = 0; i < menu_row_n; i++) {
        block *r = btable_get(menu_row_ids[i]);
        if (r && txt_accel_char(row_label(r)) == c) {
            menu_sel = i; menu_paint_sel(); return 1;
        }
    }
    return 1;   /* 未匹配：保持预选首项，吞键 */
}

/* v2.93 Tab/Shift+Tab：在菜单可执行行间循环，不触发动作。 */
int gui_menu_tab(int backward) {
    if (!menu_open) return 0;
    return menu_key(backward ? KB_UP : KB_DOWN, 0);
}

static void gui_menu_toggle(block_id id, int32_t lx, int32_t ly) {
    if (menu_open) gui_menu_close(); else gui_menu_open();
}

/* 超高例：滚到底（末项完整进内容框，首项滚出视口）。 */
static void menu_scroll_bottom(void) {
    block *mr = btable_get(menu_root);
    if (!mr || mr->overflow != OVF_SCROLL) return;
    int content = menu_natural_h;
    int view = mr->h;
    mr->scroll_y = (int16_t)(content > view ? content - view : 0);
    gui_mark_dirty(mr->id);
    for (int i = 0; i < menu_row_n; i++) {
        block *r = btable_get(menu_row_ids[i]);
        if (r) gui_mark_dirty(r->id);
    }
}

/* D 轮探针：把菜单 / 任务栏 / 开始按钮矩形与几何状态打到串口，供像素断言对照。 */
static void menu_report_rects(void) {
    block *mr = btable_get(menu_root);
    block *tb = btable_get(taskbar_id);
    block *st = btable_get(start_id);
    ser_write("GUI:menu-rect ");
    if (mr) { ser_dec(mr->x); ser_write(","); ser_dec(mr->y); ser_write(",");
              ser_dec(mr->w); ser_write(","); ser_dec(mr->h); }
    else ser_write("-1,-1,-1,-1");
    ser_write(" taskbar-rect ");
    if (tb) { ser_dec(tb->x); ser_write(","); ser_dec(tb->y); ser_write(",");
              ser_dec(tb->w); ser_write(","); ser_dec(tb->h); }
    else ser_write("-1,-1,-1,-1");
    ser_write(" start-rect ");
    if (st) { ser_dec(st->x); ser_write(","); ser_dec(st->y); ser_write(",");
              ser_dec(st->w); ser_write(","); ser_dec(st->h); }
    else ser_write("-1,-1,-1,-1");
    ser_write(" place="); ser_dec(menu_place_above);
    ser_write(" flip="); ser_dec(menu_flip);
    ser_write(" maxh="); ser_dec(mr ? mr->max_h : 0);
    ser_write(" nat="); ser_dec(menu_natural_h);
    ser_write(" scroll="); ser_dec(mr ? mr->scroll_y : 0);
    ser_write(" sel="); ser_dec(menu_sel);
    ser_write(" rows="); ser_dec(menu_row_n);
    ser_write(" ovf="); ser_dec(mr ? mr->overflow : 0);
    if (menu_row_n > 0) {
        block *f = btable_get(menu_row_ids[0]);
        block *l = btable_get(menu_row_ids[menu_row_n - 1]);
        ser_write(" first ");
        if (f) { ser_dec(f->x); ser_write(","); ser_dec(f->y); ser_write(",");
                 ser_dec(f->w); ser_write(","); ser_dec(f->h); }
        ser_write(" last ");
        if (l) { ser_dec(l->x); ser_write(","); ser_dec(l->y); ser_write(",");
                 ser_dec(l->w); ser_write(","); ser_dec(l->h); }
    }
    ser_write("\n");
}

/* ---- 自检探针 ---------------------------------------------------------- */

#define PROBE_DESC_MAX 64

void gui_probe_idempotent(void) {
    static blk_desc descs[PROBE_DESC_MAX];
    static blk_spec specs[PROBE_DESC_MAX];
    uint32_t seed = 2463534242u;
    int fail = 0;

    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();

    for (int round = 0; round < 20; round++) {
        seed = seed * 1664525u + 1013904223u;
        int n = 5 + (int)((seed >> 16) % 20);
        if (n > PROBE_DESC_MAX) n = PROBE_DESC_MAX;
        for (int i = 0; i < n; i++) {
            seed = seed * 1664525u + 1013904223u;
            memset(&specs[i], 0, sizeof(specs[i]));
            specs[i].req_w = 20 + (int)((seed >> 13) % 200);
            specs[i].req_h = 20 + (int)((seed >> 7) % 120);
            specs[i].pad_l = specs[i].pad_r = 2;
            specs[i].pad_t = specs[i].pad_b = 2;
            specs[i].gap = 2;
            specs[i].layer = LAYER_CONTENT;
            specs[i].visible = 1;
            specs[i].border_w = 1; specs[i].scale = 1;
            specs[i].fg = gui_active_style()->fg;
            specs[i].bg = gui_active_style()->bg;
            descs[i].id = (block_id)(i + 1);
            descs[i].kind = i == 0 ? BLK_STACK
                : (blk_kind)(BLK_RECT + ((seed >> 5) % 4));
            descs[i].parent = i == 0 ? 0 : 1;
            descs[i].spec = &specs[i];
            descs[i].text = 0; descs[i].pix = 0;
        }
        gui_rebuild(descs, n);
        layout_run();
        uint32_t h1 = gui_tree_hash();
        gui_commit_desc(descs, n);
        layout_run();
        uint32_t h2 = gui_tree_hash();
        if (h1 != h2) fail = 1;
        ser_write("GUI:idempotent round="); ser_dec((uint32_t)round);
        ser_write(" hash="); ser_hash(h2);
        ser_write(" match="); ser_dec(h1 == h2 ? 1 : 0); ser_write("\n");
    }
    ser_write(fail ? "GUI:idempotent=FAIL\n" : "GUI:idempotent=OK\n");
    gui_end();
}

void gui_probe_leak(void) {
    gui_begin();
    for (int i = 0; i < 1000; i++) {
        block_id id = b_rect(0, 0);
        b_remove(id);
        /* 批次回收：两轮 sweep 对应 leaving 两帧，句柄归还空闲链。 */
        if ((i & 7) == 7) { gui_presence_sweep(); gui_presence_sweep(); }
    }
    gui_presence_sweep();
    gui_presence_sweep();
    ser_write("GUI:leak live="); ser_dec(stat_blocks_live());
    ser_write(" tree="); ser_dec(tree_count_nodes());
    ser_write(" leaked="); ser_dec(stat_blocks_leaked()); ser_write("\n");
    gui_end();
}

void gui_probe_dirty(void) {
    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();

    blk_spec col = spec_panel(LAYER_CONTENT, 0, 0, 0);
    col.gap = 2;
    col.pad_l = col.pad_r = col.pad_t = col.pad_b = 2;
    block_id A = b_column(0, &col);
    blk_spec leaf = spec_panel(LAYER_CONTENT, 60, 40, 1);
    block_id a1 = b_rect(A, &leaf);
    b_rect(A, &leaf);
    block_id B = b_column(0, &col);
    b_rect(B, &leaf);
    b_rect(B, &leaf);

    layout_run();

    blk_spec ch = leaf;
    ch.req_w = 120;
    b_set_props(a1, &ch);
    layout_run();

    uint32_t measured = stat_layout_nodes();
    uint32_t total = tree_count_nodes();
    block *pa = btable_get(A);
    uint32_t sub = tree_count_subtree(pa);

    ser_write("GUI:dirty measured="); ser_dec(measured);
    ser_write(" total="); ser_dec(total);
    ser_write(" affected_subtree="); ser_dec(sub);
    ser_write(" untouched="); ser_dec(total - sub - 1);
    int ok = (measured <= sub + 1) && (measured < total);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    geom_walk(gui_root_block());
    gui_end();
}

void gui_probe_drag(void) {
    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();

    blk_spec wa = spec_panel(LAYER_WORK, 120, 80, 1);
    block_id A = b_stack(0, &wa);
    b_text(A, 0, "A");
    block_id B = b_stack(0, &wa);
    b_text(B, 0, "B");
    layout_run();

    block *pa = btable_get(A);
    block *pb = btable_get(B);
    /* v2.91.1: input.c 已取消「drag_mode==0 回落标题带可拖」，真实窗口根都显式
     * 声明 DRAG_TITLE；夹具同步声明，拖拽门禁才测的是真窗口行为。 */
    pa->drag_mode = DRAG_TITLE;
    /* B 挪到右下，避免与 A 在原点重叠造成命中归属歧义。 */
    pb->x = 200; pb->y = 100; pb->moved = 1;
    pb->pos_x = 200; pb->pos_y = 100;   /* v2.91.1: moved 块几何取 pos_x/pos_y，跨帧不重置 */
    int b0x = pb->x, b0y = pb->y, b0w = pb->w, b0h = pb->h;

    gui_inject_press(20, 10);    /* A 标题栏区域 */
    gui_inject_move(130, 110);    /* 拖到新位置 */
    gui_inject_release();

    gui_frame();
    uint32_t measured = stat_layout_nodes();
    uint32_t rects = stat_damage_rects();
    uint32_t area = stat_damage_area();
    uint32_t us = stat_last_frame_us();
    uint32_t sub = tree_count_subtree(pa);
    int b_same = pb->x == b0x && pb->y == b0y && pb->w == b0w && pb->h == b0h;

    ser_write("GUI:drag ax="); ser_dec((uint32_t)pa->x);
    ser_write(" ay="); ser_dec((uint32_t)pa->y);
    ser_write(" bx="); ser_dec((uint32_t)pb->x);
    ser_write(" by="); ser_dec((uint32_t)pb->y);
    ser_write(" measured="); ser_dec(measured);
    ser_write(" total="); ser_dec(tree_count_nodes());
    ser_write(" subtree="); ser_dec(sub);
    ser_write(" damage_rects="); ser_dec(rects);
    ser_write(" damage_area="); ser_dec(area);
    ser_write(" frame_us="); ser_dec(us);
    /* 单帧墙钟受宿主调度抖动影响（共享 2 vCPU 负载），只作报告指标：
     * budget_ok 仅记录，不参与正确性判定；预算阈值收口留 P5 单一口径。 */
    int budget_ok = us <= 4000u;
    ser_write(" budget_ok="); ser_dec(budget_ok ? 1 : 0);
    ser_write(" b_same="); ser_dec(b_same ? 1 : 0);
    /* 结构性判据才是正确性：B 几何未变 / 脏标范围不超子树 / 损伤面积在上限内。 */
    int ok = b_same && measured <= sub + 1 && area <= 120000u;
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* 禁拖自检：背景/图标/任务栏等硬禁拖块被拖动时几何必须零变化；
 * 正控：显式 DRAG_TITLE 的示例面板标题带仍应可拖。 */
void gui_probe_deny(void) {
    gui_begin();
    gui_demo_build();
    demo_add_sample();          /* v2.83：开机不再自建，探针显式要一个正控窗 */
    layout_run();

    block *root = gui_root_block();
    block *denied[8]; int dn = 0;
    int sx[8], sy[8], sw[8], sh[8];
    block *sample = 0;
    for (block *c = root->first_child; c && dn < 8; c = c->next_sibling) {
        if (c->drag_mode == DRAG_TITLE || c->drag_mode == DRAG_FULL) {
            sample = c;
            continue;
        }
        denied[dn] = c;
        sx[dn] = c->x; sy[dn] = c->y; sw[dn] = c->w; sh[dn] = c->h;
        dn++;
    }

    /* 空白桌面拖 10 步，再拖桌面图标；禁拖块几何不得变化。 */
    gui_inject_press(400, 300);
    for (int i = 0; i < 10; i++)
        gui_inject_move(400 + 10 * (i + 1), 300 + 6 * (i + 1));
    gui_inject_release();
    gui_inject_press(668, 64);
    for (int i = 0; i < 10; i++)
        gui_inject_move(668 - 8 * (i + 1), 64 + 6 * (i + 1));
    gui_inject_release();

    int moved = 0;
    for (int k = 0; k < dn; k++) {
        block *c = denied[k];
        if (c->x != sx[k] || c->y != sy[k] ||
            c->w != sw[k] || c->h != sh[k])
            moved++;
    }

    int sample_before_x = sample ? sample->x : 0;
    int sample_before_y = sample ? sample->y : 0;
    if (sample) {
        gui_inject_press(224, 76);
        gui_inject_move(320, 140);
        gui_inject_release();
        layout_run();   /* setter 只标脏；泵一帧落绝对几何后再回读。 */
    }
    int sample_moved = sample &&
        (sample->x != sample_before_x || sample->y != sample_before_y);

    ser_write("GUI:deny denied="); ser_dec(dn);
    ser_write(" denied_moved="); ser_dec(moved);
    ser_write(" sample_moved="); ser_dec(sample_moved ? 1 : 0);
    int ok = (moved == 0) && sample_moved;
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

void gui_probe_hit(void) {
    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();

    blk_spec lo = spec_panel(LAYER_CONTENT, 160, 100, 1);
    b_stack(0, &lo);
    blk_spec hi = spec_panel(LAYER_CONTENT, 160, 100, 1);
    hi.z = 1;
    block_id Hi = b_stack(0, &hi);
    layout_run();

    block_id hit = gui_hit_test(80, 80);
    ser_write("GUI:hit hit="); ser_dec(hit);
    ser_write(" want="); ser_dec(Hi);
    int ok = hit == Hi;

    /* 父块角 3px 内返回 RESIZE：边缘带优先于子块命中。放到空白右下角。 */
    blk_spec pc = spec_panel(LAYER_CONTENT, 160, 100, 1);
    pc.resize_dir = RESIZE_R | RESIZE_B;
    block_id P2 = b_rect(0, &pc);
    layout_run();
    block *pp2 = btable_get(P2);
    pp2->x = 560; pp2->y = 420; pp2->moved = 1;
    block_id act = 0; uint8_t rdir = 0;
    int mode = gui_interaction_at(pp2->x + pp2->w - 3,
                                  pp2->y + pp2->h - 3, &act, &rdir);
    int resize_hit = (mode == GUI_IT_RESIZE && act == P2 &&
                      (rdir & RESIZE_R) && (rdir & RESIZE_B));
    ok = ok && resize_hit;
    ser_write(" resize_hit="); ser_dec(resize_hit);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

extern volatile uint32_t timer_ticks;

void gui_probe_rate(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    uint32_t t0 = timer_ticks;
    for (int i = 0; i < 33; i++) {   /* 约 1 秒，3 tick/帧 */
        gui_frame();
        task_sleep_ticks(3);
    }
    uint32_t frames = stat_frames();
    uint32_t dc = stat_double_commit();
    ser_write("GUI:rate frames="); ser_dec(frames);
    ser_write(" double_commit="); ser_dec(dc);
    ser_write(" ticks="); ser_dec(timer_ticks - t0);
    int ok = frames <= 33 && dc == 0;
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* 生产节流实测：走与空闲循环同一条 gui_idle_step 路径跑满 99 tick（≈1s），
 * 不自行 sleep 3 tick 造节拍；帧计数应 ≈33（≤33），同 tick 重复提交为 0。 */
void gui_probe_idle(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    s_idle_frame_tick = timer_ticks - 3;   /* 首帧立即提交 */
    uint32_t t0 = timer_ticks;
    while (timer_ticks - t0 < 99) {
        gui_idle_step();
        task_sleep_ticks(1);
    }
    uint32_t frames = stat_frames();
    uint32_t dc = stat_double_commit();
    ser_write("GUI:idle frames="); ser_dec(frames);
    ser_write(" double_commit="); ser_dec(dc);
    ser_write(" ticks="); ser_dec(timer_ticks - t0);
    int ok = frames <= 33 && dc == 0;
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* 取证夹具（render-1211，非运行期路径）：进桌面后静置 3 秒（300 tick），
 * 前后各打一次 surf_report() 快照，并记录 stat_frames 差分与末帧损伤面积。
 * 纯只读诊断：不改动合成 / 玻璃算法。零重绘判据见 perf.md §3。 */
void gui_probe_idle3(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    gui_frame();

    uint32_t f0 = stat_frames();
    ser_write("GUI:idle3 frames0="); ser_dec(f0); ser_write("\n");
    surf_report();

    s_idle_frame_tick = timer_ticks - 3;
    uint32_t t0 = timer_ticks;
    while (timer_ticks - t0 < 300) {
        gui_idle_step();
        task_sleep_ticks(1);
    }
    uint32_t f1 = stat_frames();
    surf_report();
    ser_write("GUI:idle3 frames1="); ser_dec(f1);
    ser_write(" ticks="); ser_dec(timer_ticks - t0);
    ser_write(" dmg_rects="); ser_dec(stat_damage_rects());
    ser_write(" dmg_area="); ser_dec(stat_damage_area());
    ser_write(" double_commit="); ser_dec(stat_double_commit());
    ser_write("\n");
    gui_end();
}

/* ---- render-1211 A/B 玻璃取证夹具（只读探针，非运行期路径） ------------------ */

static const char *glab_role_name(uint8_t role) {
    switch (role) {
    case ROLE_BG:     return "BG";
    case ROLE_PANEL:  return "PANEL";
    case ROLE_BAR:    return "BAR";
    default:          return "NONE";
    }
}

static void glab_hex(uint32_t c) {
    static const char hx[] = "0123456789ABCDEF";
    ser_putc('0'); ser_putc('x');
    ser_putc(hx[(c >> 20) & 15]); ser_putc(hx[(c >> 16) & 15]);
    ser_putc(hx[(c >> 12) & 15]); ser_putc(hx[(c >> 8) & 15]);
    ser_putc(hx[(c >> 4) & 15]);  ser_putc(hx[c & 15]);
}

static int glab_lum(uint32_t c) {
    return (((c >> 16) & 255) * 30 + ((c >> 8) & 255) * 59 + (c & 255) * 11) / 100;
}

/* 受控双层场景：A 整屏黑白竖条背景，B 180x140 中灰玻璃窗压在条纹上。
 * F1 条纹在下面；F2 条纹统一改中灰。同一局部坐标读 g_a 采样 / g_c 模糊 / 最终帧
 * 缓冲与左右边缘带像素，输出 GL:sample / GL:blur / GL:hl / GL:final 行。 */
/* v2.95 perfbench: `gui perfbench <static|mouse|drag>` diagnostic fixture. */
extern void mouse_inject_abs(int x, int y);

static void gui_probe_perfbench(const char *mode) {
    const char *m = mode && *mode ? mode : "static";
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    block *win = 0; block *bar = 0;
    if (strcmp_probe(m, "drag") == 0) {
        gui_term_open();
        layout_run();
        gui_frame();
        win = btable_get(gui_term_root(0));
        bar = win && win->first_child ? btable_get(win->first_child->id) : 0;
    }

    /* 先跑一帧冷帧把初始损伤/玻璃重算消化掉，再复位计时环，后续只统计稳态帧。 */
    gui_idle_step();
    task_sleep_ticks(1);
    gui_perf_set("reset");
    s_idle_frame_tick = timer_ticks - 3;
    uint32_t t0 = timer_ticks;
    int pressed = 0, released = 0;
    int px = 0, py = 0;
    while (timer_ticks - t0 < 120u) {
        uint32_t el = timer_ticks - t0;
        if (strcmp_probe(m, "mouse") == 0) {
            int seg = (el / 4) % 4;
            int k = (int)(el % 4);
            int mx, my;
            if (seg == 0)      { mx = 120 + k * 50; my = 120; }
            else if (seg == 1) { mx = 320; my = 120 + k * 50; }
            else if (seg == 2) { mx = 320 - k * 50; my = 320; }
            else               { mx = 120; my = 320 - k * 50; }
            mouse_inject_abs(mx, my);
        } else if (strcmp_probe(m, "drag") == 0 && win && bar) {
            if (el == 6 && !pressed) {
                px = bar->x + 24; py = bar->y + bar->h / 2;
                gui_inject_press(px, py);
                pressed = 1;
            } else if (pressed && !released && el < 46) {
                int k = (int)(el - 6);
                gui_inject_move(px + k * 5, py + k * 3);
            } else if (pressed && !released && el == 46) {
                gui_inject_release();
                released = 1;
            }
        }
        gui_idle_step();
        task_sleep_ticks(1);
    }

    gui_perf_set("");
    surf_report();
    ser_write("PERFBENCH: mode="); ser_write(m);
    ser_write(" ticks="); ser_dec(timer_ticks - t0);
    ser_write(" frames="); ser_dec(stat_frames());
    ser_write(" dmg_rects="); ser_dec(stat_damage_rects());
    ser_write(" dmg_area="); ser_dec(stat_damage_area());
    ser_write("\n");
    gui_end();
}

void gui_probe_glab(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GL:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    fr.role_bg = ROLE_NONE; fr.bg = 0x202020;
    block_id Fid = b_free(0, &fr);

    int stripe_w = disp_w() / 8;
    block_id stripes[8];
    for (int i = 0; i < 8; i++) {
        blk_spec ss = spec_panel(LAYER_WORK, stripe_w, disp_h(), 0);
        ss.role_bg = ROLE_NONE;
        ss.anchor = ANC_L | ANC_T;
        ss.px_x = i * stripe_w; ss.px_y = 0;
        ss.bg = (i & 1) ? 0xFFFFFFu : 0x000000u;
        stripes[i] = b_rect(Fid, &ss);
    }
    layout_run();

    /* 预热帧：先把下层条纹提交进影子/前台，避免首帧影子仍是文本控制台底色。 */
    gui_force_next_frame(); gui_frame();

    blk_spec fb = spec_panel(LAYER_WORK, 180, 140, 1);
    fb.role_bg = ROLE_NONE; fb.bg = 0x808080u;
    fb.anchor = ANC_L | ANC_T; fb.px_x = 260; fb.px_y = 120;
    block_id Bid = b_free(0, &fb);
    block *ob = btable_get(Bid);
    if (ob) gui_set_pos(ob, 260, 120);

    layout_run(); gui_force_next_frame(); gui_frame();

    int cx = ob ? ob->w / 2 : 90;
    int cy = ob ? ob->h / 2 : 70;
    uint32_t s0 = glass_probe_capture(cx, cy);
    uint32_t b0 = glass_probe_blur(cx, cy);
    uint32_t f0 = gfx24_getpx(ob->x + cx, ob->y + cy);
    uint32_t hl_l0 = gfx24_getpx(ob->x + 2, ob->y + cy);
    uint32_t hl_r0 = gfx24_getpx(ob->x + ob->w - 3, ob->y + cy);
    int keep_c = glass_probe_keep(ob->x + cx, ob->y + cy);
    uint32_t gw = 0, gh = 0; glass_probe_size(&gw, &gh);

    /* F2：背景条纹统一改中灰，重画一帧。 */
    for (int i = 0; i < 8; i++) {
        block *s = btable_get(stripes[i]);
        if (s) s->st.bg = 0x404040u;
    }
    gui_mark_dirty(gui_root_block()->id);
    layout_run(); gui_force_next_frame(); gui_frame();

    uint32_t s1 = glass_probe_capture(cx, cy);
    uint32_t b1 = glass_probe_blur(cx, cy);
    uint32_t f1 = gfx24_getpx(ob->x + cx, ob->y + cy);
    uint32_t hl_l1 = gfx24_getpx(ob->x + 2, ob->y + cy);
    uint32_t hl_r1 = gfx24_getpx(ob->x + ob->w - 3, ob->y + cy);

    int l0 = glab_lum(s0), l1 = glab_lum(s1);
    int lumdiff = l0 >= l1 ? l0 - l1 : l1 - l0;

    ser_write("GL:scope root="); ser_dec(Bid);
    ser_write(" w="); ser_dec(ob ? ob->w : 0);
    ser_write(" h="); ser_dec(ob ? ob->h : 0);
    ser_write(" keep_center="); ser_dec(keep_c);
    ser_write(" cap="); ser_dec(gw); ser_write("x"); ser_dec(gh); ser_write("\n");

    ser_write("GL:sample x="); ser_dec(cx); ser_write(" y="); ser_dec(cy);
    ser_write(" c0="); glab_hex(s0); ser_write(" c1="); glab_hex(s1);
    ser_write(" lum0="); ser_dec(l0); ser_write(" lum1="); ser_dec(l1);
    ser_write(" diff="); ser_dec(lumdiff); ser_write("\n");

    ser_write("GL:blur x="); ser_dec(cx); ser_write(" y="); ser_dec(cy);
    ser_write(" raw0="); glab_hex(s0); ser_write(" blur0="); glab_hex(b0);
    ser_write(" raw1="); glab_hex(s1); ser_write(" blur1="); glab_hex(b1); ser_write("\n");

    ser_write("GL:hl side=l bg=striped c="); glab_hex(hl_l0);
    ser_write(" bg=flat c="); glab_hex(hl_l1); ser_write("\n");
    ser_write("GL:hl side=r bg=striped c="); glab_hex(hl_r0);
    ser_write(" bg=flat c="); glab_hex(hl_r1); ser_write("\n");

    ser_write("GL:final x="); ser_dec(cx); ser_write(" y="); ser_dec(cy);
    ser_write(" f0="); glab_hex(f0); ser_write(" f1="); glab_hex(f1); ser_write("\n");

    /* 会话留活供宿主 screendump，不回退文本模式。 */
}

/* 作用域取证：开一个终端窗，逐块打角色 / 保留区命中，供 §8 口径核对。 */
static void glab_scope_walk(block *b, int depth) {
    if (!b) return;
    ser_write("GL:scope id="); ser_dec(b->id);
    ser_write(" kind="); ser_dec((uint32_t)b->kind);
    ser_write(" role="); ser_write(glab_role_name(b->st.role_bg));
    ser_write(" x="); ser_dec(b->x); ser_write(" y="); ser_dec(b->y);
    ser_write(" w="); ser_dec(b->w); ser_write(" h="); ser_dec(b->h);
    ser_write(" keep="); ser_dec(glass_probe_keep(b->x + b->w / 2, b->y + b->h / 2));
    ser_write(" depth="); ser_dec(depth); ser_write("\n");
    for (block *c = b->first_child; c; c = c->next_sibling)
        glab_scope_walk(c, depth + 1);
}

void gui_probe_glscope(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GL:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_term_open();
    layout_run(); gui_force_next_frame(); gui_frame();
    block *root = btable_get(gui_term_root(0));
    ser_write("GL:scope term_root="); ser_dec(root ? root->id : 0); ser_write("\n");
    if (root) glab_scope_walk(root, 0);
    /* 会话留活，不回退文本模式。 */
}

/* 白底窗 A/B 判采样（render-1211 第二轮）：下层白底窗 W 压在玻璃窗 B 正下方，
 * 帧1 W 在下方；帧2 W 移开。同一局部坐标读 g_a 原始采样 / g_c 模糊 / 最终帧缓冲，
 * 并打高光公式输入项（背景亮度项 / 点积项 / band / 填充基色）。只读夹具，不改算法。 */
void gui_probe_glwhite(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GL:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    /* 下层白底窗 W：200x260 纯白，右缘压在 B 矩形内部，使 B 内出现白/深对比边缘，
     * 供 blur 边缘采样（纯色平填面上盒式模糊恒等于原值，验不了管线）。 */
    blk_spec fw = spec_panel(LAYER_WORK, 200, 260, 0);
    fw.role_bg = ROLE_NONE; fw.bg = 0xFFFFFFu;
    fw.anchor = ANC_L | ANC_T; fw.px_x = 180; fw.px_y = 80;
    block_id Wid = b_free(0, &fw);
    block *ow = btable_get(Wid);
    if (ow) gui_set_pos(ow, 180, 80);

    /* 预热帧：先把 W 提交进影子/前台，避免首帧影子仍是文本控制台底色。 */
    layout_run(); gui_force_next_frame(); gui_frame();

    /* 玻璃窗 B：180x140 中灰，压在 W 上。 */
    blk_spec fb = spec_panel(LAYER_WORK, 180, 140, 1);
    fb.role_bg = ROLE_NONE; fb.bg = 0x808080u;
    fb.anchor = ANC_L | ANC_T; fb.px_x = 260; fb.px_y = 120;
    block_id Bid = b_free(0, &fb);
    block *ob = btable_get(Bid);
    if (ob) gui_set_pos(ob, 260, 120);

    layout_run(); gui_force_next_frame(); gui_frame();

    int cx = ob ? ob->w / 2 : 90;
    int cy = ob ? ob->h / 2 : 70;
    /* 探针显式锁定目标窗 B 的槽（按 block id）；未命中不拿后捕获窗兜底。 */
    glass_probe_target(Bid);
    ser_write("GL:tgt id="); ser_dec(Bid);
    ser_write(" w_id="); ser_dec(Wid);
    ser_write(" matched="); ser_dec(glass_probe_target_matched() ? 1 : 0);
    ser_write("\n");
    uint32_t s0 = glass_probe_capture(cx, cy);
    uint32_t b0 = glass_probe_blur(cx, cy);
    /* 对比边缘采样：W 右缘落进 B 矩形内，取边缘带内一点验 blur 是否把邻域平均进来。 */
    int ex = (ob && ow) ? (ow->x + ow->w - ob->x) : cx;
    if (ex < 4) ex = 4;
    if (ob && ex > (int)ob->w - 4) ex = ob->w - 4;
    uint32_t se0 = glass_probe_capture(ex, cy);
    uint32_t be0 = glass_probe_blur(ex, cy);
    uint32_t f0 = gfx24_getpx(ob->x + cx, ob->y + cy);
    uint32_t hl_l0 = gfx24_getpx(ob->x + 2, ob->y + cy);
    uint32_t hl_r0 = gfx24_getpx(ob->x + ob->w - 3, ob->y + cy);
    int keep_c = glass_probe_keep(ob->x + cx, ob->y + cy);
    uint32_t gw = 0, gh = 0; glass_probe_size(&gw, &gh);
    uint32_t bg0 = 0, base0 = 0; int dot0 = 0, band0 = 0;
    glass_probe_hl_in(&bg0, &dot0, &band0, &base0);

    /* 帧2：把 W 移开 B 下方，重画一帧。 */
    if (ow) gui_set_pos(ow, 900, 600);
    gui_mark_dirty(gui_root_block()->id);
    layout_run(); gui_force_next_frame(); gui_frame();

    uint32_t s1 = glass_probe_capture(cx, cy);
    uint32_t b1 = glass_probe_blur(cx, cy);
    uint32_t f1 = gfx24_getpx(ob->x + cx, ob->y + cy);
    uint32_t bg1 = 0, base1 = 0; int dot1 = 0, band1 = 0;
    glass_probe_hl_in(&bg1, &dot1, &band1, &base1);

    int l0 = glab_lum(s0), l1 = glab_lum(s1);
    int lumdiff = l0 >= l1 ? l0 - l1 : l1 - l0;

    ser_write("GL:scope root="); ser_dec(Bid);
    ser_write(" w="); ser_dec(ob ? ob->w : 0);
    ser_write(" h="); ser_dec(ob ? ob->h : 0);
    ser_write(" keep_center="); ser_dec(keep_c);
    ser_write(" cap="); ser_dec(gw); ser_write("x"); ser_dec(gh); ser_write("\n");

    ser_write("GL:sample x="); ser_dec(cx); ser_write(" y="); ser_dec(cy);
    ser_write(" c0="); glab_hex(s0); ser_write(" c1="); glab_hex(s1);
    ser_write(" lum0="); ser_dec(l0); ser_write(" lum1="); ser_dec(l1);
    ser_write(" diff="); ser_dec(lumdiff); ser_write("\n");

    ser_write("GL:blur x="); ser_dec(cx); ser_write(" y="); ser_dec(cy);
    ser_write(" raw0="); glab_hex(s0); ser_write(" blur0="); glab_hex(b0);
    ser_write(" raw1="); glab_hex(s1); ser_write(" blur1="); glab_hex(b1); ser_write("\n");

    ser_write("GL:blur-edge x="); ser_dec(ex); ser_write(" y="); ser_dec(cy);
    ser_write(" raw="); glab_hex(se0); ser_write(" blur="); glab_hex(be0);
    ser_write(" diff="); ser_dec(glab_lum(se0) >= glab_lum(be0) ?
                                glab_lum(se0) - glab_lum(be0) :
                                glab_lum(be0) - glab_lum(se0)); ser_write("\n");

    ser_write("GL:hl-in bg="); glab_hex(bg0);
    ser_write(" ndotl="); ser_dec(dot0);
    ser_write(" band="); ser_dec(band0);
    ser_write(" base="); glab_hex(base0); ser_write("\n");
    ser_write("GL:hl-in2 bg="); glab_hex(bg1);
    ser_write(" ndotl="); ser_dec(dot1);
    ser_write(" band="); ser_dec(band1);
    ser_write(" base="); glab_hex(base1); ser_write("\n");

    ser_write("GL:hl side=l bg=white c="); glab_hex(hl_l0);
    ser_write(" side=r bg=white c="); glab_hex(hl_r0); ser_write("\n");

    ser_write("GL:final x="); ser_dec(cx); ser_write(" y="); ser_dec(cy);
    ser_write(" f0="); glab_hex(f0); ser_write(" f1="); glab_hex(f1); ser_write("\n");
    /* 会话留活，不回退文本模式。 */
}

static void geom_walk(block *b) {
    ser_write("GUI:geom id="); ser_dec(b->id);
    ser_write(" kind="); ser_dec((uint32_t)b->kind);
    ser_write(" x="); ser_dec((uint32_t)b->x);
    ser_write(" y="); ser_dec((uint32_t)b->y);
    ser_write(" w="); ser_dec((uint32_t)b->w);
    ser_write(" h="); ser_dec((uint32_t)b->h);
    ser_write(" layer="); ser_dec(b->layer);
    ser_write(" z="); ser_dec((uint32_t)b->z);
    ser_write("\n");
    for (block *c = b->first_child; c; c = c->next_sibling)
        geom_walk(c);
}

void gui_probe_geom(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    geom_walk(gui_root_block());
    gui_end();
}

static int bounds_walk(block *b, int *bad) {
    int ok = 1;
    for (block *c = b->first_child; c; c = c->next_sibling) {
        int px = b->x, py = b->y, pw = b->w, ph = b->h;
        if (!c->bleed) {
            px += b->pad_l; py += b->pad_t;
            pw -= b->pad_l + b->pad_r; ph -= b->pad_t + b->pad_b;
        }
        int inside = c->x >= px && c->y >= py &&
                     c->x + c->w <= px + pw && c->y + c->h <= py + ph;
        if (!inside) {
            *bad = 1;
            ser_write("GUI:bounds id="); ser_dec(c->id);
            ser_write(" parent="); ser_dec(b->id);
            ser_write(" child=("); ser_dec(c->x); ser_write(","); ser_dec(c->y);
            ser_write(","); ser_dec(c->w); ser_write(","); ser_dec(c->h);
            ser_write(") parent=("); ser_dec(px); ser_write(","); ser_dec(py);
            ser_write(","); ser_dec(pw); ser_write(","); ser_dec(ph);
            ser_write(")\n");
        }
        ok &= inside;
        ok &= bounds_walk(c, bad);
    }
    return ok;
}

void gui_probe_bounds(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    int bad = 0;
    block *root = gui_root_block();
    int root_ok = root->x >= 0 && root->y >= 0 &&
                  root->x + root->w <= disp_w() && root->y + root->h <= disp_h();
    if (!root_ok) bad = 1;
    bounds_walk(root, &bad);
    ser_write("GUI:bounds result="); ser_dec(bad ? 0 : 1); ser_write("\n");
    gui_end();
}

/* A7.6 BOUND_LOOSE 自检：自建 loose 块分别拖向左上 / 右下出屏，回读夹紧坐标。
 * 断言：顶部标题条(24px)在屏内、水平至少留 6px；左上拖后块左缘为负（确实部分出屏），
 * 证明不是整窗夹紧。BOUND_SCREEN/PARENT 路径不在本探针覆盖内。 */
static void gui_probe_loose(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    blk_spec sp = spec_panel(LAYER_WORK, 96, 52, 0);
    sp.drag_mode = DRAG_FULL;
    sp.drag_bounds = BOUND_LOOSE;
    block_id id = b_column(0, &sp);
    block *b = btable_get(id);
    if (b) { b->x = 300; b->y = 200; b->pos_x = 300; b->pos_y = 200; b->moved = 1; }
    layout_run();

    int w = b->w, h = b->h, th = h < 24 ? h : 24;
    /* 左上出屏 */
    gui_inject_press(b->x + w / 2, b->y + h / 2);
    gui_inject_move(-300, -300);
    gui_inject_release();
    layout_run();   /* setter 只标脏；泵一帧让 layout 把 pos 落成绝对几何再回读。 */
    int lx = b->x, ly = b->y;
    /* 复位到中央，再拖右下出屏（避免上一步把按压点带出屏外导致二次命中失败）。 */
    b->x = 300; b->y = 200; b->pos_x = 300; b->pos_y = 200;
    gui_inject_press(b->x + w / 2, b->y + h / 2);
    gui_inject_move(disp_w() + 300, disp_h() + 300);
    gui_inject_release();
    layout_run();
    int rx = b->x, ry = b->y;

    int top_in  = (ly >= 0) && (ly + th <= disp_h());
    int bot_in  = (ry >= 0) && (ry + th <= disp_h());
    int left_vis  = lx >= -(w - 6) && lx <= disp_w() - 6;
    int right_vis = rx >= -(w - 6) && rx <= disp_w() - 6;
    int partial = lx < 0;   /* 左缘出屏 = 块确实部分在屏外 */
    int ok = top_in && bot_in && left_vis && right_vis && partial;

    ser_write("GUI:loose w="); ser_dec(w); ser_write(" h="); ser_dec(h);
    ser_write(" lx="); ser_dec(lx); ser_write(" ly="); ser_dec(ly);
    ser_write(" rx="); ser_dec(rx); ser_write(" ry="); ser_dec(ry);
    ser_write(" partial="); ser_dec(partial);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* P1-1 hover/选中态自检：hover 落在条目子树 -> 单击选中 -> 点空白取消。
 * 命中/打开契约走既有 leaf；本探针只读 desk_sel 与 gui_hover_target() 做断言。 */
static void gui_probe_hsel(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    if (desk_n <= 0) { ser_write("GUI:hsel items=0 result=0\n"); gui_end(); return; }
    block *b0 = btable_get(desk_item_blk[0]);
    int cx = b0->x + b0->w / 2, cy = b0->y + b0->h / 2;

    gui_inject_hover(cx, cy);
    block *hov = gui_hover_target();
    int hov_in = hov && desk_in_subtree(hov, b0);

    gui_inject_press(cx, cy); gui_inject_release();
    int sel1 = desk_sel;

    gui_inject_press(40, 40); gui_inject_release();
    int sel2 = desk_sel;

    int ok = hov_in && sel1 == 0 && sel2 < 0;
    ser_write("GUI:hsel hov_in="); ser_dec((uint32_t)hov_in);
    ser_write(" sel1="); ser_dec((uint32_t)sel1);
    ser_write(" sel2="); ser_dec((uint32_t)sel2);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* ---- R4 裁剪审计（只读探针） -------------------------------------------- */
/* 遍历块表：列出 visible 但 w/h<=0 的塌陷块，以及未声明允许溢出（非
 * OVF_VISIBLE / moved / bleed / 高层浮层）却越出父内容框的子块。
 * 规则口径与 layout.c clamp_child 完全一致；探针只读数，不改几何。 */
static int audit_zero_n, audit_over_n;
static void audit_walk(block *b) {
    for (block *c = b->first_child; c; c = c->next_sibling) {
        if (c->visible && (c->w <= 0 || c->h <= 0)) {
            audit_zero_n++;
            ser_write("GUI:audit-zero id="); ser_dec(c->id);
            ser_write(" parent="); ser_dec(b->id);
            ser_write(" kind="); ser_dec((uint32_t)c->kind);
            ser_write(" w="); ser_dec((int32_t)c->w);
            ser_write(" h="); ser_dec((int32_t)c->h);
            { int mw = (c->kind == BLK_TEXT) ?
                txt_measure_w(c->text, c->font_size,
                              c->st.scale ? c->st.scale : 1, c->font_tabular) : -1;
              ser_write(" measw="); ser_dec(mw < 0 ? 0 : (uint32_t)mw); }
            ser_write(" txt="); ser_write(c->text ? c->text : "(null)");
            ser_write("\n");
        }
        /* 父级 OVF_SCROLL 视口：子块按设计可越出可见框（滚动由内核滚动条
         * 承担），不计入未声明溢出。 */
        int declared = (c->overflow == OVF_VISIBLE || c->moved || c->bleed ||
                        c->layer > b->layer || b->overflow == OVF_SCROLL);
        if (!declared) {
            int px = b->x, py = b->y, pw = b->w, ph = b->h;
            if (!c->bleed) {
                px += b->pad_l; py += b->pad_t;
                pw -= b->pad_l + b->pad_r;
                ph -= b->pad_t + b->pad_b;
            }
            int inside = c->x >= px && c->y >= py &&
                         c->x + c->w <= px + pw && c->y + c->h <= py + ph;
            if (!inside) {
                audit_over_n++;
                ser_write("GUI:audit-over id="); ser_dec(c->id);
                ser_write(" parent="); ser_dec(b->id);
                ser_write(" child=("); ser_dec((int32_t)c->x);
                ser_write(","); ser_dec((int32_t)c->y);
                ser_write(","); ser_dec((int32_t)c->w);
                ser_write(","); ser_dec((int32_t)c->h);
                ser_write(") parent=("); ser_dec(px); ser_write(","); ser_dec(py);
                ser_write(","); ser_dec(pw); ser_write(","); ser_dec(ph);
                ser_write(")\n");
            }
        }
        audit_walk(c);
    }
}

static void gui_probe_audit(const char *comp) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:audit comp=none zero=0 overflow=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    if (!strcmp_probe(comp, "notepad")) gui_notepad_open(0);
    else if (!strcmp_probe(comp, "canvas")) gui_canvas_demo();
    else if (!strcmp_probe(comp, "files")) gui_filemgr_open(0);
    else if (!strcmp_probe(comp, "images")) gui_images_open(0);
    else if (!strcmp_probe(comp, "browser")) gui_browser_probe_sample();
    else if (!strcmp_probe(comp, "settings")) gui_settings_open();
    else if (!strcmp_probe(comp, "term")) gui_term_open();

    layout_run();
    gui_frame();
    audit_zero_n = 0; audit_over_n = 0;
    audit_walk(gui_root_block());
    ser_write("GUI:audit comp="); ser_write(comp ? comp : "none");
    ser_write(" zero="); ser_dec((uint32_t)audit_zero_n);
    ser_write(" overflow="); ser_dec((uint32_t)audit_over_n);
    ser_write("\n");
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

void gui_probe_home(void) {
    gui_begin();
    gui_demo_build();
    gui_frame();                 /* 首帧全量合成，打点 GUI:frame first=1 */
    uint32_t us = stat_last_frame_us();
    ser_write("GUI:home frame_us="); ser_dec(us);
    ser_write(" result="); ser_dec(us <= 8000u ? 1 : 0); ser_write("\n");
    gui_end();
}

/* B12 自检：先开窗，再在 kernel 侧走 lang_set + gui_lang_sync（与 cmd_lang 同一条
 * 同步钩子），逐方向提交恰好一帧，stat_frames 差分 ≤1；两方向各转储一遍块文本，
 * 供主机侧做残留 token 双向断言。CE 窗口不在本自检覆盖范围内（见 gui_lang_sync
 * 边界注释）。 */
static void b12_dump_walk(block *b, const char *tag) {
    if (!b) return;
    if (b->text && *b->text) {
        ser_write("B12:"); ser_write(tag);
        ser_write(" id="); ser_dec(b->id);
        ser_write(" text="); ser_write(b->text); ser_write("\n");
    }
    for (block *c = b->first_child; c; c = c->next_sibling)
        b12_dump_walk(c, tag);
}

static void gui_probe_b12(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    gui_frame();

    gui_term_open();
    gui_filemgr_open("/");
    gui_settings_open();
    layout_run();
    gui_frame();

    uint32_t f0 = stat_frames();
    lang_set(LANG_ZH);
    gui_lang_sync();
    gui_frame();
    uint32_t f1 = stat_frames();
    b12_dump_walk(gui_root_block(), "zh");

    lang_set(LANG_EN);
    gui_lang_sync();
    gui_frame();
    uint32_t f2 = stat_frames();
    b12_dump_walk(gui_root_block(), "en");

    uint32_t dzh = f1 - f0, den = f2 - f1;
    ser_write("B12:frames zh="); ser_dec(dzh);
    ser_write(" en="); ser_dec(den);
    ser_write(" double_commit="); ser_dec(stat_double_commit());
    int ok = dzh <= 1 && den <= 1;
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

void gui_probe_menu(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    gui_menu_open();
    layout_run();
    int overlay = 0;
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (b && b->layer == LAYER_OVERLAY) overlay++;
    }
    int items = 0;
    block_id menu_ids[32];
    items = menu_collect(menu_ids, 32);

    /* 触发 Launch demo 条目：命中首个可启动应用行（PIN 或非电源类 ACTION），
     * 点击后关闭菜单。两栏骨架下根首子是左窄栏，且重启/关机按钮也注册为
     * ACTION，故跳过电源动作，避免探针误触发重启。 */
    block *mr = btable_get(menu_root);
    block *launch = 0;
    if (mr) {
        int li = -1;
        for (int i = 0; i < menu_row_n; i++) {
            int k = menu_row_kind[i], a = menu_row_arg[i];
            if (k == MENU_ROW_PIN) { li = i; break; }
            if (k == MENU_ROW_ACTION && a != ACT_REBOOT && a != ACT_SHUTDOWN) {
                li = i; break;
            }
        }
        if (li >= 0) launch = btable_get(menu_row_ids[li]);
    }
    if (launch && launch->on_click) launch->on_click(launch->id, 0, 0);
    layout_run();
    int work_after = 0;
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (b && b->layer == LAYER_WORK && b->focusable) work_after++;
    }

    ser_write("GUI:menu open="); ser_dec(menu_open);
    ser_write(" items="); ser_dec(items);
    ser_write(" overlay="); ser_dec(overlay);
    ser_write(" launched="); ser_dec(work_after);
    ser_write(" result="); ser_dec((overlay > 0 && work_after == 2) ? 1 : 0);
    ser_write("\n");

    gui_menu_close();
    gui_end();
}

/* 菜单条目点击探针：开菜单 → 命中 Notepad 行（复用真实按下/命中路径）→
 * 断言记事本被激活；菜单随点击关闭后下一帧损伤面积必须 >0（旧菜单像素
 * 被底层重画掉，不留残影）。 */
void gui_probe_menuclick(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    int active_before = gui_notepad_active();
    gui_menu_open();
    layout_run();

    /* Notepad 条目：按身份找（ACTION 行 + ACT_NOTEPAD），不依赖首行行序。 */
    int nrow = menu_row_find(MENU_ROW_ACTION, ACT_NOTEPAD);
    block *row = nrow >= 0 ? btable_get(menu_row_ids[nrow]) : 0;

    int pressed = 0;
    if (row) {
        int cx = row->x + row->w / 2;
        int cy = row->y + row->h / 2;
        gui_inject_press(cx, cy);
        gui_inject_release();
        pressed = 1;
    }
    int active = gui_notepad_active();

    gui_frame();   /* 关菜单后一帧：损伤面积 > 0 才说明旧菜单区域被重画。 */
    uint32_t area = stat_damage_area();
    /* 稳态（菜单已关）块计数基线：第二轮开菜单 → 点 z>0 行 → 关菜单后，
     * 示例块不得被回收，稳态 live 必须与本轮前相同。 */
    uint32_t live_before = stat_blocks_live();

    /* 带目标块 id 的行（MENU_ROW_RAISE，遗留示例块 focusable）走 focus_raise：摘挂 + z
     * 递增后块必须仍挂在根树上（防摘树重挂丢失）、仍可见、仍可命中。菜单关闭会
     * 释放菜单行，全局块表计数会回落，故这里沿父链验证目标块仍挂到根，不比全局计数。 */
    int raise_pressed = 0, raise_live = 0, raise_visible = 0, raise_hit = 0;
    gui_menu_open();
    layout_run();
    int srow_idx = -1;
    for (int i = 0; i < menu_row_n; i++)
        if (menu_row_kind[i] == MENU_ROW_RAISE) { srow_idx = i; break; }
    block *srow = srow_idx >= 0 ? btable_get(menu_row_ids[srow_idx]) : 0;
    if (srow) {
        int cx = srow->x + srow->w / 2;
        int cy = srow->y + srow->h / 2;
        gui_inject_press(cx, cy);
        gui_inject_release();
        raise_pressed = 1;
        block *sample = btable_get((block_id)menu_row_arg[srow_idx]);
        if (sample) {
            block *up = sample;
            while (up->parent) up = up->parent;
            raise_live = (up == gui_root_block()) ? 1 : 0;
            raise_visible = sample->visible ? 1 : 0;
            int hx = sample->x + sample->w / 2;
            int hy = sample->y + sample->h / 2;
            raise_hit = gui_hit_test(hx, hy) != 0 ? 1 : 0;
        }
    }
    gui_frame();
    uint32_t live_after = stat_blocks_live();
    int raise_ok = raise_pressed && raise_live && raise_visible && raise_hit;

    /* 注：菜单开关会释放/重建菜单行，全局 live 前后不可直接相等比较；
     * 示例块存活以 raise_live/raise_visible/raise_hit 为准，live 前后值仅作遥测。 */
    int ok = pressed && active_before == 0 && active == 1 && area > 0 && raise_ok;
    ser_write("GUI:menuclick pressed="); ser_dec(pressed);
    ser_write(" active="); ser_dec(active);
    ser_write(" damage_area="); ser_dec(area);
    ser_write(" raise_live="); ser_dec(raise_live);
    ser_write(" raise_visible="); ser_dec(raise_visible);
    ser_write(" raise_hit="); ser_dec(raise_hit);
    ser_write(" live_before="); ser_dec(live_before);
    ser_write(" live_after="); ser_dec(live_after);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* A7.3 最近邻缩放 + 逆映射探针：320×240 源铺满 640×480 块，四角采样 = 源四角；
 * 四角/中心逆映射误差 0；回打合成帧耗时（µs）。 */
static void gui_probe_scaled(void) {
    gui_begin();
    con_request_mode(CON_MODE_VBE24, 0);
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec cs = spec_panel(LAYER_WORK, 640, 480, 0);
    block_id cid = b_canvas(0, &cs, 320, 240);
    block *cb = btable_get(cid);
    if (cb) { cb->req_w = 640; cb->req_h = 480; cb->fit = FIT_FILL; }

    /* 源四角 + 中心，互不相同的纯色。 */
    cv_pixel(cid,   0,   0, 0xFF0000u);   /* TL 红 */
    cv_pixel(cid, 319,   0, 0x00FF00u);   /* TR 绿 */
    cv_pixel(cid,   0, 239, 0x0000FFu);   /* BL 蓝 */
    cv_pixel(cid, 319, 239, 0xFFFF00u);   /* BR 黄 */
    cv_pixel(cid, 160, 120, 0xFFFFFFu);   /* 中心 白 */

    layout_run();
    gui_mark_dirty(cid);
    gui_frame();
    uint32_t us = stat_last_frame_us();

    int bx = cb ? cb->x : 0, by = cb ? cb->y : 0;
    int bw = cb ? cb->w : 0, bh = cb ? cb->h : 0;
    int fitv = cb ? cb->fit : -1;
    int tl = gfx24_getpx(bx, by) == 0xFF0000u;
    int tr = gfx24_getpx(bx + bw - 1, by) == 0x00FF00u;
    int bl = gfx24_getpx(bx, by + bh - 1) == 0x0000FFu;
    int br = gfx24_getpx(bx + bw - 1, by + bh - 1) == 0xFFFF00u;

    int sx, sy;
    int inv = 1;
    gui_fit_inv_map(cb, 0, 0, &sx, &sy); inv &= (sx == 0   && sy == 0);
    gui_fit_inv_map(cb, bw - 1, bh - 1, &sx, &sy); inv &= (sx == 319 && sy == 239);
    gui_fit_inv_map(cb, bw / 2, bh / 2, &sx, &sy); inv &= (sx == 160 && sy == 120);

    int ok = tl && tr && bl && br && inv && us <= 8000u;
    ser_write("GUI:scaled x="); ser_dec(bx);
    ser_write(" y="); ser_dec(by);
    ser_write(" w="); ser_dec(bw);
    ser_write(" h="); ser_dec(bh);
    ser_write(" fit="); ser_dec(fitv);
    ser_write(" tl="); ser_dec(tl);
    ser_write(" tr="); ser_dec(tr);
    ser_write(" bl="); ser_dec(bl);
    ser_write(" br="); ser_dec(br);
    ser_write(" inv="); ser_dec(inv);
    ser_write(" frame_us="); ser_dec(us);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* A7.2 松开命中触发探针：正常点按（press+release 同点）必须触发；按下后移出
 * 再在块外松手不得触发。 */
static void gui_probe_clickup(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    /* 正常点按：press + release 同点 -> Notepad 激活，菜单关闭。 */
    gui_menu_open();
    layout_run();
    int nrow1 = menu_row_find(MENU_ROW_ACTION, ACT_NOTEPAD);
    block *row = nrow1 >= 0 ? btable_get(menu_row_ids[nrow1]) : 0;
    int fired_normal = 0, closed_normal = 0;
    if (row) {
        gui_inject_press(row->x + row->w / 2, row->y + row->h / 2);
        gui_inject_release();
        fired_normal = gui_notepad_active();
        closed_normal = !gui_menu_is_open();
    }

    /* 按下后移出菜单外再松手：armed 重算命中落在块外，不得触发。先关掉上一例
     * 留下的记事本，避免读到陈旧激活态。 */
    gui_notepad_close();
    gui_menu_open();
    layout_run();
    int nrow2 = menu_row_find(MENU_ROW_ACTION, ACT_NOTEPAD);
    block *row2 = nrow2 >= 0 ? btable_get(menu_row_ids[nrow2]) : 0;
    int fired_out = 0;
    if (row2) {
        int cx = row2->x + row2->w / 2, cy = row2->y + row2->h / 2;
        gui_inject_press(cx, cy);
        gui_inject_move(400, 300);
        gui_inject_release_at(400, 300);
        fired_out = gui_notepad_active();
    }

    int ok = fired_normal == 1 && closed_normal && fired_out == 0;
    ser_write("GUI:clickup normal="); ser_dec(fired_normal);
    ser_write(" closed="); ser_dec(closed_normal);
    ser_write(" out="); ser_dec(fired_out);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* v2.93 CDE 借鉴收尾探针：Tab/Shift+Tab 焦点链 + 控件内拖动不误触 click +
 * 顶层窗口纯位移复用有效 surface（次数由 stat_surf_reuse 观测）。 */
static int g_probe_cde_clicks;
static void probe_cde_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    g_probe_cde_clicks++;
}

static void gui_probe_cde(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    g_probe_cde_clicks = 0;

    blk_spec ws = spec_panel(LAYER_WORK, 300, 180, 1);
    ws.drag_mode = DRAG_FULL;
    block_id W = b_stack(0, &ws);
    blk_spec bs = spec_panel(LAYER_WORK, 260, 28, 1);
    bs.on_click = probe_cde_click;
    block_id B1 = b_button(W, &bs, "One");
    block_id B2 = b_button(W, &bs, "Two");
    block_id B3 = b_button(W, &bs, "Three");
    layout_run();
    gui_force_next_frame();
    gui_frame();

    block *w = btable_get(W), *b1 = btable_get(B1);
    int f1 = gui_tab_focus_root(W, 0) && gui_focus_id() == B1;
    int f2 = gui_tab_focus_root(W, 0) && gui_focus_id() == B2;
    int f3 = gui_tab_focus_root(W, 0) && gui_focus_id() == B3;
    int f4 = gui_tab_focus_root(W, 0) && gui_focus_id() == B1;
    int f5 = gui_tab_focus_root(W, 1) && gui_focus_id() == B3;

    /* 控件内按下后移动 20px（仍在按钮矩形内）再松开：必须按拖动取消 click。 */
    int c0 = g_probe_cde_clicks;
    gui_inject_press(b1->x + 10, b1->y + 10);
    gui_inject_move(b1->x + 30, b1->y + 10);
    gui_inject_release_at(b1->x + 30, b1->y + 10);
    int no_click = g_probe_cde_clicks == c0;
    gui_inject_press(b1->x + 10, b1->y + 10);
    gui_inject_release();
    int yes_click = g_probe_cde_clicks == c0 + 1;

    layout_run(); gui_force_next_frame(); gui_frame();   /* 消化 click 带来的焦点/按钮脏位 */
    uint32_t reuse0 = stat_surf_reuse();
    int x0 = w->x, y0 = w->y;
    int px = w->x + 24, py = w->y + w->h - 16;   /* 按钮下方的窗口空白区 */
    gui_inject_press(px, py);
    gui_inject_move(px + 64, py + 36);
    gui_inject_release_at(px + 64, py + 36);
    gui_force_next_frame();
    gui_frame();
    int moved = (w->x != x0 || w->y != y0);
    uint32_t reuse = stat_surf_reuse() - reuse0;

    /* Tab 统一入口在菜单打开时走菜单条目循环，而不是切窗口焦点。 */
    gui_menu_open(); layout_run();
    int m0 = menu_sel;
    int mt = gui_tab_step(0);
    int menu_tab = mt && menu_sel != m0;
    gui_menu_close();

    int ok = f1 && f2 && f3 && f4 && f5 && no_click && yes_click && moved &&
             reuse >= 1 && menu_tab;
    ser_write("GUI:cde tab="); ser_dec(f1 + f2 + f3 + f4 + f5);
    ser_write(" drag_cancel="); ser_dec(no_click);
    ser_write(" click="); ser_dec(yes_click);
    ser_write(" moved="); ser_dec(moved);
    ser_write(" surf_reuse="); ser_dec((int)reuse);
    ser_write(" menu_tab="); ser_dec(menu_tab);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* D 轮交互自检：点外部关闭 / Esc 关闭 / 方向键移动选中 / 回车执行选中项。 */
void gui_probe_menu_itest(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    /* D5a 点菜单外部（桌面底色块）关闭，不下发命中。 */
    gui_menu_open();
    layout_run();
    gui_inject_press(400, 300);
    gui_inject_release();
    int outside_closed = !gui_menu_is_open();

    /* D5b Esc 经菜单键盘钩子关闭。 */
    gui_menu_open();
    layout_run();
    menu_key(27, 0);
    int esc_closed = !gui_menu_is_open();

    /* D6a 方向键下移：选中索引必须由 0 变 1。 */
    gui_menu_open();
    layout_run();
    int sel_before = menu_sel;
    menu_key(KB_DOWN, 0);
    int sel_after = menu_sel;

    /* D6b 回车执行：定位 Notepad 行（首行索引 0）后回车，记事本激活且菜单关闭。 */
    int np_idx = menu_row_n > 0 ? 0 : -1;
    if (np_idx >= 0) { menu_sel = np_idx; menu_paint_sel(); }
    menu_key(10, 0);
    int enter_notepad = gui_notepad_active();
    int enter_closed  = !gui_menu_is_open();

    ser_write("GUI:itest outside_closed="); ser_dec(outside_closed);
    ser_write(" esc_closed="); ser_dec(esc_closed);
    ser_write(" sel_before="); ser_dec(sel_before);
    ser_write(" sel_after="); ser_dec(sel_after);
    ser_write(" enter_notepad="); ser_dec(enter_notepad);
    ser_write(" enter_closed="); ser_dec(enter_closed);
    ser_write("\n");
    gui_end();
}

/* guibatch-1204 T-11：菜单外部点击关闭三目标（桌面空白 / 任务栏 / 其它窗口）
 * + 菜单内部按下不误关。注入 press/release 走真实 on_press/on_release 路径。 */
static void gui_probe_batch_menu(void) {
    con_set_gui_mode(1);
    con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE);
    gui_begin();
    layout_run();

    /* 先开一个下层窗口作为「点其它窗口」目标。 */
    gui_notepad_open(0);
    layout_run(); gui_frame();
    block *np = btable_get(gui_notepad_root());

    int out_desktop = 0, out_taskbar = 0, out_window = 0, inside_kept = 0;

    /* A 桌面空白：右上，避开菜单（左下）、记事本、任务栏。 */
    gui_menu_open(); layout_run();
    { int ax = disp_w() - 60, ay = 100;
      gui_inject_press(ax, ay); gui_inject_release();
      out_desktop = !gui_menu_is_open(); }

    /* B 任务栏中段（Start 在最左，时钟在最右，中段留空）。 */
    gui_menu_open(); layout_run();
    { int bx = disp_w() / 2, by = disp_h() - taskbar_h / 2;
      gui_inject_press(bx, by); gui_inject_release();
      out_taskbar = !gui_menu_is_open(); }

    /* C 其它窗口：记事本主体中心。 */
    gui_menu_open(); layout_run();
    { int cx = np ? np->x + np->w / 2 : 200;
      int cy = np ? np->y + np->h / 2 : 200;
      gui_inject_press(cx, cy); gui_inject_release();
      out_window = !gui_menu_is_open(); }

    /* D 菜单内部：按下不松开，外部关闭路径不得把菜单 dismiss。 */
    gui_menu_open(); layout_run();
    { int ridx = menu_row_find(MENU_ROW_ACTION, ACT_NOTEPAD);
      block *row = ridx >= 0 ? btable_get(menu_row_ids[ridx]) : 0;
      if (row) {
          gui_inject_press(row->x + row->w / 2, row->y + row->h / 2);
          inside_kept = gui_menu_is_open();
          gui_inject_release();
      } }

    ser_write("BATCH:menu desktop="); ser_dec(out_desktop);
    ser_write(" taskbar="); ser_dec(out_taskbar);
    ser_write(" window="); ser_dec(out_window);
    ser_write(" inside_kept="); ser_dec(inside_kept);
    ser_write(" result=");
    ser_dec((out_desktop && out_taskbar && out_window && inside_kept) ? 1u : 0u);
    ser_write("\n");

    gui_notepad_close();
    gui_end();
}

void gui_probe_presence(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    uint32_t base = stat_blocks_live();

    blk_spec s = spec_panel(LAYER_WORK, 40, 30, 1);
    block_id q = b_stack(0, &s);
    layout_run();
    uint32_t added = stat_blocks_live();

    extern volatile uint32_t timer_ticks;
    b_remove(q);
    gui_frame();                 /* leaving 第一帧：句柄仍在块表 */
    block *qb = btable_get(q);
    uint32_t leaving = qb ? 1 : 0;
    uint32_t live_leaving = stat_blocks_live();
    timer_ticks++;               /* 跨过帧节拍，避免第二帧被同 tick 去重 */
    gui_frame();                 /* 下一帧回收，句柄归还空闲链 */
    uint32_t live_after = stat_blocks_live();
    uint32_t leaked = stat_blocks_leaked();

    ser_write("GUI:presence base="); ser_dec(base);
    ser_write(" added="); ser_dec(added);
    ser_write(" leaving="); ser_dec(leaving);
    ser_write(" live_leaving="); ser_dec(live_leaving);
    ser_write(" live_after="); ser_dec(live_after);
    ser_write(" leaked="); ser_dec(leaked);
    ser_write(" result=");
    ser_dec((live_after == base && leaked == 0 && leaving == 1) ? 1 : 0);
    ser_write("\n");
    gui_end();
}

/* diff 路径两阶段销毁：第二轮描述里删掉一个块，应先进入 leaving 帧
 * （句柄仍在块表、live 暂不回落），再过一帧才由 presence_sweep 回收。 */
void gui_probe_diff(void) {
    static blk_desc d_full[2], d_trim[1];
    static blk_spec sp_root, sp_child;

    gui_begin();
    gui_root_block()->w = disp_w();
    gui_root_block()->h = disp_h();

    memset(&sp_root, 0, sizeof(sp_root));
    sp_root.req_w = 200; sp_root.req_h = 120;
    sp_root.layer = LAYER_WORK; sp_root.visible = 1; sp_root.scale = 1;
    sp_root.fg = gui_active_style()->fg; sp_root.bg = gui_active_style()->bg;
    memset(&sp_child, 0, sizeof(sp_child));
    sp_child.req_w = 60; sp_child.req_h = 40;
    sp_child.layer = LAYER_WORK; sp_child.visible = 1; sp_child.scale = 1;
    sp_child.fg = gui_active_style()->fg; sp_child.bg = gui_active_style()->bg;

    d_full[0].id = 1; d_full[0].kind = BLK_STACK; d_full[0].parent = 0;
    d_full[0].spec = &sp_root; d_full[0].text = 0; d_full[0].pix = 0;
    d_full[1].id = 2; d_full[1].kind = BLK_RECT; d_full[1].parent = 1;
    d_full[1].spec = &sp_child; d_full[1].text = 0; d_full[1].pix = 0;
    gui_commit_desc(d_full, 2);
    layout_run();
    gui_frame();
    uint32_t base = stat_blocks_live();

    /* 第二轮描述只留根：id 2 本轮 unseen，应走 leaving 两阶段。 */
    d_trim[0] = d_full[0];
    gui_commit_desc(d_trim, 1);
    layout_run();
    timer_ticks++;               /* 跨帧节拍，避免本帧被同 tick 去重 */
    gui_frame();                 /* leaving 第一帧：句柄仍在块表 */
    block *gone = btable_get(2);
    uint32_t leaving = (gone && gone->leaving) ? 1 : 0;
    uint32_t live_leaving = stat_blocks_live();

    timer_ticks++;               /* 再跨一拍，第二帧由 sweep 回收 */
    gui_frame();
    uint32_t live_after = stat_blocks_live();
    uint32_t leaked = stat_blocks_leaked();

    ser_write("GUI:diff base="); ser_dec(base);
    ser_write(" leaving="); ser_dec(leaving);
    ser_write(" live_leaving="); ser_dec(live_leaving);
    ser_write(" live_after="); ser_dec(live_after);
    ser_write(" leaked="); ser_dec(leaked);
    int ok = leaving == 1 && live_leaving == base &&
             live_after == base - 1 && leaked == 0;
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

void gui_probe_theme(void) {
    gui_begin();
    gui_demo_build();
    layout_run();

    gui_theme_set(TOK_DARK);
    const struct style *sd = gui_active_style();
    gui_theme_set(TOK_LIGHT);
    const struct style *sl = gui_active_style();
    gui_theme_set(TOK_HIGH_CONTRAST);
    const struct style *sh = gui_active_style();

    int ok = sd->bg != sl->bg && sl->fg != sh->fg && sd->accent != sh->accent;
    ser_write("GUI:theme dark_bg="); ser_hash(sd->bg);
    ser_write(" light_bg="); ser_hash(sl->bg);
    ser_write(" hc_bg="); ser_hash(sh->bg);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

void gui_probe_reset(void) {
    gui_begin();
    gui_demo_build();
    layout_run();
    uint32_t nodes = tree_count_nodes();
    uint32_t h = gui_tree_hash();
    uint32_t live = stat_blocks_live();

    gui_reset();
    gui_demo_build();
    layout_run();
    uint32_t nodes2 = tree_count_nodes();
    uint32_t h2 = gui_tree_hash();
    uint32_t live2 = stat_blocks_live();
    uint32_t orphan = live2 > nodes2 ? live2 - nodes2 : 0;

    int ok = nodes == nodes2 && h == h2 && orphan == 0 && live == live2;
    (void)live;
    ser_write("GUI:reset nodes="); ser_dec(nodes2);
    ser_write(" hash="); ser_hash(h2);
    ser_write(" orphan="); ser_dec(orphan);
    ser_write(" match="); ser_dec(h == h2 ? 1 : 0);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

static int gesture_clicked;
static void probe_click_consume(block_id id, int32_t lx, int32_t ly) {
    gesture_clicked = 1;   /* 模拟应用块消费点击 */
}

void gui_probe_gesture(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec s = spec_panel(LAYER_WORK, 120, 80, 1);
    s.focusable = 1;
    block_id A = b_stack(0, &s);
    block *pa = btable_get(A);
    pa->on_click = probe_click_consume;
    layout_run();
    int x0 = pa->x, y0 = pa->y;

    /* 标题栏拖拽：即便块挂了消费型 on_click，系统拖拽手势仍必须生效。 */
    gui_inject_press(10, 10);
    gui_inject_move(90, 70);
    gui_inject_release();
    int drag_moved = (pa->x != x0 || pa->y != y0);

    /* 任务栏属于系统层：点击仍命中任务栏，不被应用块消费拦截。 */
    blk_spec tb = spec_panel(LAYER_CHROME, disp_w(), 32, 0);
    block_id tb_id = b_row(0, &tb);
    layout_run();
    block *tbar = btable_get(tb_id);
    block_id tb_hit = gui_hit_test(tbar->x + 10, tbar->y + 16);

    int ok = drag_moved && tb_hit == tb_id && gesture_clicked == 1;
    ser_write("GUI:gesture clicked="); ser_dec(gesture_clicked);
    ser_write(" drag_moved="); ser_dec(drag_moved);
    ser_write(" taskbar_hit="); ser_dec(tb_hit);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

void gui_probe_resize(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec col = spec_panel(LAYER_WORK, 120, 80, 1);
    block_id A = b_column(0, &col);
    blk_spec leaf = spec_panel(LAYER_CONTENT, 60, 40, 0);
    block_id B = b_rect(A, &leaf);
    blk_spec cs = spec_panel(LAYER_WORK, 60, 40, 1);
    block_id C = b_stack(0, &cs);
    layout_run();

    block *pa = btable_get(A);
    block *pc = btable_get(C);
    int c0x = pc->x, c0y = pc->y;
    int aw0 = pa->w, ah0 = pa->h;

    /* 右下角 resize 手柄：按压角落拖放，改 req_w/req_h，只重排该子树。 */
    int hx = pa->x + pa->w - 6, hy = pa->y + pa->h - 6;
    gui_inject_press(hx, hy);
    gui_inject_move(pa->x + aw0 + 40, pa->y + ah0 + 30);
    gui_inject_release();
    layout_run();

    int grew = pa->w > aw0 && pa->h > ah0;
    int sibling_same = pc->x == c0x && pc->y == c0y;
    block *pb = btable_get(B);
    int leaf_inside = pb->x >= pa->x && pb->y >= pa->y &&
                      pb->x + pb->w <= pa->x + pa->w &&
                      pb->y + pb->h <= pa->y + pa->h;
    int ok = grew && sibling_same && leaf_inside;
    ser_write("GUI:resize w="); ser_dec(pa->w);
    ser_write(" h="); ser_dec(pa->h);
    ser_write(" sibling_same="); ser_dec(sibling_same);
    ser_write(" leaf_inside="); ser_dec(leaf_inside);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* ---- v2 自由布局 / 溢出 / 交互探针 -------------------------------------- */

#define FREE_CHK(blk, ex, ey, ew, eh) \
    ((blk)->x == (ex) && (blk)->y == (ey) && \
     (blk)->w == (ew) && (blk)->h == (eh))

static void gui_probe_free(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec fr = spec_panel(LAYER_CONTENT, disp_w(), disp_h(), 0);
    block_id Fr = b_free(0, &fr);

    /* A：左上锚点 + 像素偏移 20,20，120×80。 */
    blk_spec a = spec_panel(LAYER_CONTENT, 120, 80, 1);
    a.anchor = ANC_L | ANC_T; a.px_x = 20; a.px_y = 20;
    block_id A = b_free(Fr, &a);

    /* B：右上锚点，宽 25% 父框（200），高 80。 */
    blk_spec b = spec_panel(LAYER_CONTENT, 0, 80, 1);
    b.anchor = ANC_R | ANC_T; b.pct_w = 250;
    block_id B = b_free(Fr, &b);

    /* C：水平 + 垂直居中，100×60。 */
    blk_spec c = spec_panel(LAYER_CONTENT, 100, 60, 1);
    c.anchor = ANC_HCENTER | ANC_VCENTER;
    block_id C = b_free(Fr, &c);

    /* D：百分比定位 50%,50%，尺寸 30%×30%（240×180）。 */
    blk_spec d = spec_panel(LAYER_CONTENT, 0, 0, 1);
    d.pct_x = 500; d.pct_y = 500; d.pct_w = 300; d.pct_h = 300;
    block_id D = b_free(Fr, &d);

    /* E：min/max clamp：req 400 被 max_w=120 收到 120，底边锚定。 */
    blk_spec e = spec_panel(LAYER_CONTENT, 400, 60, 1);
    e.max_w = 120; e.anchor = ANC_L | ANC_B;
    block_id E = b_free(Fr, &e);

    layout_run();
    block *pa = btable_get(A), *pb = btable_get(B), *pc = btable_get(C);
    block *pd = btable_get(D), *pe = btable_get(E);

    int ok = FREE_CHK(pa, 20, 20, 120, 80) &&
             FREE_CHK(pb, 600, 0, 200, 80) &&
             FREE_CHK(pc, 350, 270, 100, 60) &&
             FREE_CHK(pd, 400, 300, 240, 180) &&
             FREE_CHK(pe, 0, 540, 120, 60);

    ser_write("GUI:free A=("); ser_dec(pa->x); ser_write(","); ser_dec(pa->y);
    ser_write(","); ser_dec(pa->w); ser_write(","); ser_dec(pa->h); ser_write(")");
    ser_write(" B=("); ser_dec(pb->x); ser_write(","); ser_dec(pb->y);
    ser_write(","); ser_dec(pb->w); ser_write(","); ser_dec(pb->h); ser_write(")");
    ser_write(" C=("); ser_dec(pc->x); ser_write(","); ser_dec(pc->y);
    ser_write(","); ser_dec(pc->w); ser_write(","); ser_dec(pc->h); ser_write(")");
    ser_write(" D=("); ser_dec(pd->x); ser_write(","); ser_dec(pd->y);
    ser_write(","); ser_dec(pd->w); ser_write(","); ser_dec(pd->h); ser_write(")");
    ser_write(" E=("); ser_dec(pe->x); ser_write(","); ser_dec(pe->y);
    ser_write(","); ser_dec(pe->w); ser_write(","); ser_dec(pe->h); ser_write(")");
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

static void gui_probe_cvdirty(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    uint32_t bgc = gui_active_style()->bg;
    uint32_t acc = gui_active_style()->accent;
    uint8_t ar = (uint8_t)((acc >> 16) & 0xFFu);
    uint8_t ag = (uint8_t)((acc >> 8) & 0xFFu);
    uint8_t ab = (uint8_t)(acc & 0xFFu);

    block_id cid = b_canvas(0, 0, 64, 48);
    block *b = btable_get(cid);
    cv_fill_rect(cid, 0, 0, 64, 48, bgc);
    cv_dirty(cid, 10, 10, 20, 20);
    cv_fill_rect(cid, 10, 10, 20, 20, acc);
    gui_frame();

    /* 子矩形外不得出现强调色像素；子矩形内必须是强调色。 */
    int outside_bad = 0, inside_miss = 0;
    uint8_t *buf = b->buf;
    for (int y = 0; y < 48; y++) {
        for (int x = 0; x < 64; x++) {
            uint8_t *p = buf + (y * 64 + x) * 3;
            int blue = (p[0] == ar && p[1] == ag && p[2] == ab);
            int inside = x >= 10 && x < 30 && y >= 10 && y < 30;
            if (!inside && blue) outside_bad++;
            if (inside && !blue) inside_miss++;
        }
    }
    int ok = outside_bad == 0 && inside_miss == 0;
    ser_write("GUI:cvdirty outside_bad="); ser_dec(outside_bad);
    ser_write(" inside_miss="); ser_dec(inside_miss);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* ---- v2.83 guibatch-1204：05 标题拖拽 / 09 八向缩放 探针（局部新增） ---- */

static int g1204_btn_clicks;
static void g1204_btn_cb(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly; g1204_btn_clicks++;
}

static void g1204_dump(const char *tag, block *b) {
    if (!b) { ser_write(tag); ser_write(" id=0\n"); return; }
    ser_write(tag);
    ser_write(" id="); ser_dec(b->id);
    ser_write(" k="); ser_dec(b->kind);
    ser_write(" x="); ser_dec(b->x);
    ser_write(" y="); ser_dec(b->y);
    ser_write(" w="); ser_dec(b->w);
    ser_write(" h="); ser_dec(b->h);
    ser_write(" foc="); ser_dec(b->focusable);
    ser_write(" drag="); ser_dec(b->drag_mode);
    ser_write(" rdir="); ser_dec(b->resize_dir);
    ser_write(" click="); ser_dec(b->on_click ? 1 : 0);
    ser_write(" mv="); ser_dec(b->moved);
    ser_write("\n");
}

/* T-2026-12-04-09：标题栏拖动窗口跟手；标题栏按钮点击不受影响；屏内约束。 */
static void gui_probe_g1204_drag(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec rs = spec_panel(LAYER_WORK, 320, 200, 1);
    rs.focusable = 1; rs.drag_mode = DRAG_TITLE; rs.drag_bounds = BOUND_SCREEN;
    block_id W = b_column(0, &rs);
    block *rw = btable_get(W);

    blk_spec bs = spec_panel(LAYER_WORK, 320, 24, 0);
    bs.role_bg = ROLE_BAR;
    block_id BAR = b_row(W, &bs);
    block *rb = btable_get(BAR);

    blk_spec ts = spec_panel(LAYER_WORK, 120, 16, 0);
    block_id TX = b_text(BAR, &ts, "TITLE");
    block *rt = btable_get(TX);

    blk_spec gs = spec_panel(LAYER_WORK, 40, 24, 0);
    block_id GRP = b_row(BAR, &gs);
    blk_spec bn = spec_panel(LAYER_WORK, 20, 20, 1);
    bn.on_click = g1204_btn_cb;
    block_id BTN = b_button(GRP, &bn, "x");
    block *rb2 = btable_get(BTN);

    layout_run(); gui_frame();

    int px = rt->x + 8, py = rt->y + rt->h / 2;
    block_id tid = 0; uint8_t rdir = 0;
    int mode = gui_interaction_at(px, py, &tid, &rdir);

    g1204_dump("G1204:W ", rw);
    g1204_dump("G1204:BAR ", rb);
    g1204_dump("G1204:TX ", rt);
    g1204_dump("G1204:BTN ", rb2);
    ser_write("G1204:drag hitmode="); ser_dec(mode);
    ser_write(" tid="); ser_dec(tid);
    ser_write(" rdir="); ser_dec(rdir); ser_write("\n");

    int ox = rw->x, oy = rw->y;
    gui_inject_press(px, py);
    gui_inject_move(px + 40, py + 30);
    gui_inject_release();
    layout_run(); gui_frame();
    int dx = rw->x - ox, dy = rw->y - oy;

    g1204_btn_clicks = 0;
    gui_inject_press(rb2->x + rb2->w / 2, rb2->y + rb2->h / 2);
    gui_inject_release();
    layout_run(); gui_frame();
    int btn_ok = g1204_btn_clicks == 1;

    gui_inject_press(rw->x + 20, rw->y + 12);
    gui_inject_move(-300, -300);
    gui_inject_release();
    layout_run(); gui_frame();
    int clamp_ok = rw->x >= 0 && rw->y >= 0;

    int moved_ok = dx == 40 && dy == 30;
    ser_write("G1204:drag dx="); ser_dec(dx);
    ser_write(" dy="); ser_dec(dy);
    ser_write(" moved="); ser_dec(moved_ok ? 1 : 0);
    ser_write(" btn="); ser_dec(btn_ok ? 1 : 0);
    ser_write(" clamp="); ser_dec(clamp_ok ? 1 : 0);
    ser_write(" result="); ser_dec((moved_ok && btn_ok && clamp_ok) ? 1 : 0);
    ser_write("\n");
    gui_end();
}

/* T-2026-12-04-13：八向缩放（左/右/上/下 + 四角），最小尺寸 + 屏内约束。 */
static void gui_probe_g1204_resize8(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec ps = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id P = b_free(0, &ps);
    blk_spec rs = spec_panel(LAYER_WORK, 100, 80, 1);
    rs.resize_dir = RESIZE_L | RESIZE_R | RESIZE_T | RESIZE_B;
    rs.resize_min_w = 40; rs.resize_min_h = 40;
    rs.resize_max_w = 200; rs.resize_max_h = 200;
    rs.drag_bounds = BOUND_SCREEN;
    block_id R = b_rect(P, &rs);
    block *pr = btable_get(R);
    pr->x = 200; pr->y = 150; pr->moved = 1;
    layout_run();

    struct { const char *name; uint8_t want; int gx, gy, dx, dy; } dirs[8] = {
        {"L",  RESIZE_L,           3, 40, -30,   0},
        {"R",  RESIZE_R,          -3, 40,  40,   0},
        {"T",  RESIZE_T,          40,  3,   0, -20},
        {"B",  RESIZE_B,          40, -3,   0,  30},
        {"TL", RESIZE_L|RESIZE_T,  3,  3, -30, -20},
        {"TR", RESIZE_R|RESIZE_T, -3,  3,  40, -20},
        {"BL", RESIZE_L|RESIZE_B,  3, -3, -30,  30},
        {"BR", RESIZE_R|RESIZE_B, -3, -3,  40,  30},
    };
    int all_ok = 1;
    for (int i = 0; i < 8; i++) {
        gui_set_geom(pr, 100, 80);
        gui_set_pos(pr, 200, 150);
        layout_run();
        int gx = pr->x + (dirs[i].gx < 0 ? pr->w + dirs[i].gx : dirs[i].gx);
        int gy = pr->y + (dirs[i].gy < 0 ? pr->h + dirs[i].gy : dirs[i].gy);
        block_id tid = 0; uint8_t rdir = 0;
        int mode = gui_interaction_at(gx, gy, &tid, &rdir);
        gui_inject_press(gx, gy);
        gui_inject_move(gx + dirs[i].dx, gy + dirs[i].dy);
        gui_inject_release();
        layout_run();
        int l = dirs[i].want;
        /* 边缘跟随光标绝对坐标：按抓取点 + 拖动向量推算新四边，消除抓取边距口径差。 */
        int nl0 = (l & RESIZE_L) ? gx + dirs[i].dx : 200;
        int nr0 = (l & RESIZE_R) ? gx + dirs[i].dx : 300;
        int nt0 = (l & RESIZE_T) ? gy + dirs[i].dy : 150;
        int nb0 = (l & RESIZE_B) ? gy + dirs[i].dy : 230;
        int ew = nr0 - nl0, eh = nb0 - nt0;
        int ex = nl0, ey = nt0;
        int res_ok = (mode == GUI_IT_RESIZE) && (rdir == dirs[i].want);
        int geom_ok = pr->w == ew && pr->h == eh && pr->x == ex && pr->y == ey;
        int ok = res_ok && geom_ok;
        if (!ok) all_ok = 0;
        ser_write("G1204:rs "); ser_write(dirs[i].name);
        ser_write(" mode="); ser_dec(mode);
        ser_write(" rdir="); ser_dec(rdir);
        ser_write(" x="); ser_dec(pr->x);
        ser_write(" y="); ser_dec(pr->y);
        ser_write(" w="); ser_dec(pr->w);
        ser_write(" h="); ser_dec(pr->h);
        ser_write(" ew="); ser_dec(ew);
        ser_write(" eh="); ser_dec(eh);
        ser_write(" ex="); ser_dec(ex);
        ser_write(" ey="); ser_dec(ey);
        ser_write(" ok="); ser_dec(ok ? 1 : 0);
        ser_write("\n");
    }

    gui_set_geom(pr, 100, 80); gui_set_pos(pr, 200, 150); layout_run();
    gui_inject_press(pr->x + pr->w - 3, pr->y + pr->h - 3);
    gui_inject_move(pr->x + 5, pr->y + 5);
    gui_inject_release(); layout_run();
    int min_ok = pr->w >= 40 && pr->h >= 40;

    gui_set_geom(pr, 100, 80); gui_set_pos(pr, 200, 150); layout_run();
    gui_inject_press(pr->x + 3, pr->y + pr->h / 2);
    gui_inject_move(-300, pr->y + pr->h / 2);
    gui_inject_release(); layout_run();
    int clamp_ok = pr->x >= 0 && pr->y >= 0;

    ser_write("G1204:rs min="); ser_dec(min_ok ? 1 : 0);
    ser_write(" clamp="); ser_dec(clamp_ok ? 1 : 0);
    ser_write(" result="); ser_dec((all_ok && min_ok && clamp_ok) ? 1 : 0);
    ser_write("\n");
    gui_end();
}

static void gui_idle_loop(void);

/* T-12 缩放残影：缩放时损伤必须覆盖「旧 ∪ 新」；旧边缘像素被背景补齐。
 * 本轮拆成两次独立运行：`g1204ghost-shrink` 只做大→小，`g1204ghost-grow`
 * 只做小→大，宿主在各自相位结束后单独截屏（两段背靠背时宿主插不进中间帧）。
 * 探针内部 damage/边缘读数仅作辅助，闭环判据以宿主整帧像素扫描为准。 */

/* 共享搭建：桌面底 P + 可缩放面板 R，落位 (200,150) 120×90 并提交首帧。
 * 位置走 gui_set_pos（写 pos_x/pos_y + moved），不直接戳绝对 x/y：直接写
 * x/y 而 pos 留 0 时，layout 对 moved 块按 pos 落位到 (0,0)，首帧面板落在
 * 原点，后续挪位旧框不进损伤即左上角残影（上一轮脚手架根因）。 */
static block *g1204ghost_build(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("G1204:ghost mode=fail\n");
        con_set_gui_mode(0);
        return 0;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec ps = spec_panel(LAYER_BG, disp_w(), disp_h(), 0);
    block_id P = b_free(0, &ps);
    blk_spec rs = spec_panel(LAYER_WORK, 120, 90, 1);
    rs.resize_dir = RESIZE_R | RESIZE_B;
    rs.drag_bounds = BOUND_SCREEN;
    block_id R = b_rect(P, &rs);
    block *pr = btable_get(R);
    gui_set_pos(pr, 200, 150);
    layout_run(); gui_frame();
    return pr;
}

/* 损伤覆盖辅助读数：旧框 O、新框 N 是否被任一损伤矩形完整包住。 */
static int g1204ghost_covers(struct gui_dmg_rect *dr, int dn,
                             int ox, int oy, int ow, int oh) {
    for (int i = 0; i < dn; i++) {
        if (dr[i].x <= ox && dr[i].y <= oy &&
            dr[i].x + dr[i].w >= ox + ow && dr[i].y + dr[i].h >= oy + oh)
            return 1;
    }
    return 0;
}

static void gui_probe_g1204_ghost_shrink(void) {
    block *pr = g1204ghost_build();
    if (!pr) return;

    uint32_t bg = gfx24_getpx(8, 8);

    /* ---- 缩小：BR 角向内拖到 70×50；旧右/下缘落在新包围盒之外。 ---- */
    int ox = pr->x, oy = pr->y, ow = pr->w, oh = pr->h;
    gui_force_next_frame();
    gui_inject_press(ox + ow - 3, oy + oh - 3);
    gui_inject_move(ox + 70, oy + 50);
    gui_inject_release();
    layout_run(); gui_frame();

    struct gui_dmg_rect dr[16]; int dn = 0;
    gui_damage_export(&dn, dr, 16);
    int cover_old = g1204ghost_covers(dr, dn, ox, oy, ow, oh);
    int cover_new = g1204ghost_covers(dr, dn, pr->x, pr->y, pr->w, pr->h);

    uint32_t px_r = gfx24_getpx(ox + ow - 1, oy + oh / 2);
    uint32_t px_b = gfx24_getpx(ox + ow / 2, oy + oh - 1);
    int oldedge_clean = (px_r == bg) && (px_b == bg);

    ser_write("G1204:ghost shrink old="); ser_dec(cover_old);
    ser_write(" new="); ser_dec(cover_new);
    ser_write(" clean="); ser_dec(oldedge_clean);
    ser_write(" rects="); ser_dec(dn);
    ser_write(" bg="); ser_dec((int)bg);
    ser_write(" pxr="); ser_dec((int)px_r);
    ser_write(" pxb="); ser_dec((int)px_b);
    ser_write(" nx="); ser_dec(pr->x);
    ser_write(" ny="); ser_dec(pr->y);
    ser_write(" nw="); ser_dec(pr->w);
    ser_write(" nh="); ser_dec(pr->h);
    ser_write(" result="); ser_dec((cover_old && cover_new && oldedge_clean) ? 1 : 0);
    ser_write("\n");

    /* 留活进 idle 循环，post-resize 帧供宿主 screendump；Esc 退出。 */
    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

static void gui_probe_g1204_ghost_grow(void) {
    block *pr = g1204ghost_build();
    if (!pr) return;

    /* ---- 放大：BR 角向外拖到 160×120。 ---- */
    int gx = pr->x, gy = pr->y, gw = pr->w, gh = pr->h;
    gui_force_next_frame();
    gui_inject_press(gx + gw - 3, gy + gh - 3);
    gui_inject_move(gx + 160, gy + 120);
    gui_inject_release();
    layout_run(); gui_frame();

    struct gui_dmg_rect dr[16]; int dn = 0;
    gui_damage_export(&dn, dr, 16);
    int cover_old2 = g1204ghost_covers(dr, dn, gx, gy, gw, gh);
    int cover_new2 = g1204ghost_covers(dr, dn, pr->x, pr->y, pr->w, pr->h);

    ser_write("G1204:ghost grow old="); ser_dec(cover_old2);
    ser_write(" new="); ser_dec(cover_new2);
    ser_write(" rects="); ser_dec(dn);
    ser_write(" w="); ser_dec(pr->w);
    ser_write(" h="); ser_dec(pr->h);
    ser_write(" result="); ser_dec((cover_old2 && cover_new2) ? 1 : 0);
    ser_write("\n");

    /* 留活进 idle 循环，post-resize 帧供宿主 screendump；Esc 退出。 */
    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

/* T-09 真实记事本窗口：标题栏命中归属 + 拖动跟手（不做最小化/全屏循环）。 */
static void gui_probe_g1204_np(void) {
    gui_begin();
    gui_notepad_open("/notes.txt");
    gui_force_next_frame();
    layout_run(); gui_frame();

    const inst_rec_t *a = inst_active();
    block *w = a ? btable_get(a->root) : 0;
    if (!w) { ser_write("G1204:np no-window\n"); gui_end(); return; }
    block *bar = w->first_child ? btable_get(w->first_child->id) : 0;

    g1204_dump("G1204:np W ", w);
    if (bar) g1204_dump("G1204:np BAR ", bar);
    for (block *c = bar ? bar->first_child : 0; c; c = c->next_sibling)
        g1204_dump("G1204:np child ", c);
    for (block *c = w->first_child; c; c = c->next_sibling)
        if (c != bar) g1204_dump("G1204:np wchild ", c);

    int gx = bar ? bar->x + 24 : 0;
    int gy = bar ? bar->y + bar->h / 2 : 0;
    block_id tid = 0; uint8_t rdir = 0;
    int mode = gui_interaction_at(gx, gy, &tid, &rdir);

    int ox = w->x, oy = w->y;
    gui_inject_press(gx, gy);
    gui_inject_move(gx + 40, gy + 30);
    gui_inject_release();
    gui_force_next_frame(); layout_run(); gui_frame();

    int dx = w->x - ox, dy = w->y - oy;
    ser_write("G1204:np hitmode="); ser_dec(mode);
    ser_write(" tid="); ser_dec(tid);
    ser_write(" rdir="); ser_dec(rdir);
    ser_write(" dx="); ser_dec(dx);
    ser_write(" dy="); ser_dec(dy);
    ser_write(" moved="); ser_dec(w->moved ? 1 : 0);
    ser_write(" result="); ser_dec((mode == GUI_IT_MOVE && dx == 40 && dy == 30) ? 1 : 0);
    ser_write("\n");
    gui_notepad_close();
    gui_end();
}

/* T-09 真实终端窗口：标题栏命中归属 + 拖动跟手（终端根块曾漏声明 DRAG_TITLE）。 */
static void gui_probe_g1204_term(void) {
    gui_begin();
    gui_term_open();
    gui_force_next_frame();
    layout_run(); gui_frame();

    block *w = btable_get(gui_term_root(0));
    if (!w) { ser_write("G1204:term no-window\n"); gui_end(); return; }
    block *bar = w->first_child ? btable_get(w->first_child->id) : 0;

    g1204_dump("G1204:term W ", w);
    if (bar) g1204_dump("G1204:term BAR ", bar);

    int gx = bar ? bar->x + 24 : 0;
    int gy = bar ? bar->y + bar->h / 2 : 0;
    block_id tid = 0; uint8_t rdir = 0;
    int mode = gui_interaction_at(gx, gy, &tid, &rdir);

    int ox = w->x, oy = w->y;
    gui_inject_press(gx, gy);
    gui_inject_move(gx + 40, gy + 30);
    gui_inject_release();
    gui_force_next_frame(); layout_run(); gui_frame();

    int dx = w->x - ox, dy = w->y - oy;
    int drag_ok = (mode == GUI_IT_MOVE && dx == 40 && dy == 30);
    ser_write("G1204:term hitmode="); ser_dec(mode);
    ser_write(" tid="); ser_dec(tid);
    ser_write(" rdir="); ser_dec(rdir);
    ser_write(" dx="); ser_dec(dx);
    ser_write(" dy="); ser_dec(dy);
    ser_write(" moved="); ser_dec(w->moved ? 1 : 0);

    /* 关闭按钮：取标题栏最右可点击子块，点击须命中按钮本身（不被标题拖动吞掉），点后实例关闭。
     * 三色圆点挂在标题条下的圆点组行内（gui_tbar_dots 先建组 b_row，再建 min/full/close），
     * 命中遍历要下钻一层，否则组行本身无 on_click、探针取不到关闭钮。 */
    block *btn = 0;
    for (block *c = bar ? bar->first_child : 0; c; c = c->next_sibling) {
        if (c->on_click) btn = c;
        for (block *d = c->first_child; d; d = d->next_sibling)
            if (d->on_click) btn = d;
    }
    int btn_ok = 0, btn_closed = 0;
    if (btn) {
        int bx = btn->x + btn->w / 2, by = btn->y + btn->h / 2;
        block_id btid = 0; uint8_t brd = 0;
        int bmode = gui_interaction_at(bx, by, &btid, &brd);
        gui_inject_press(bx, by);
        gui_inject_release();
        gui_force_next_frame(); layout_run(); gui_frame();
        /* 可点击子块优先：命中不得进 MOVE；点击沿链派发，实例关闭即证明按钮生效。 */
        btn_ok = (bmode != GUI_IT_MOVE);
        btn_closed = (gui_term_root(0) == 0);
        ser_write(" btnmode="); ser_dec(bmode);
        ser_write(" closed="); ser_dec(btn_closed ? 1 : 0);
    }
    ser_write(" result="); ser_dec((drag_ok && btn_ok && btn_closed) ? 1 : 0);
    ser_write("\n");
    gui_end();
}

static void gui_probe_interact(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    blk_spec par = spec_panel(LAYER_WORK, 300, 200, 1);
    block_id P = b_free(0, &par);
    block *pp = btable_get(P);
    pp->x = 50; pp->y = 50; pp->moved = 1;

    /* 8 方向可缩放块：min 40，max 200。 */
    blk_spec r = spec_panel(LAYER_WORK, 100, 80, 1);
    r.resize_dir = RESIZE_L | RESIZE_R | RESIZE_T | RESIZE_B;
    r.resize_min_w = 40; r.resize_min_h = 40;
    r.resize_max_w = 200; r.resize_max_h = 200;
    block_id R = b_rect(P, &r);
    block *pr = btable_get(R);

    /* 父框约束拖拽块（右下角，避开可缩放块 R）。 */
    blk_spec g = spec_panel(LAYER_WORK, 60, 60, 1);
    g.drag_bounds = BOUND_PARENT; g.drag_mode = DRAG_FULL;
    g.anchor = ANC_R | ANC_B;
    block_id G = b_rect(P, &g);
    block *pg = btable_get(G);

    layout_run();

    /* 同构断言：解析归属与真实 mousedown/move/up 走同一 resolve_interaction。 */
    block_id ract = 0, gact = 0; uint8_t rdir = 0, gdir = 0;
    int rm = gui_interaction_at(pr->x + pr->w - 3, pr->y + pr->h / 2, &ract, &rdir);
    int gm = gui_interaction_at(pg->x + 10, pg->y + 10, &gact, &gdir);
    int resolve_r = (rm == GUI_IT_RESIZE && ract == R && (rdir & RESIZE_R));
    int resolve_g = (gm == GUI_IT_MOVE && gact == G);

    int w0 = pr->w;

    /* 右边缘 +50。 */
    gui_inject_press(pr->x + pr->w - 3, pr->y + pr->h / 2);
    gui_inject_move(pr->x + pr->w + 50, pr->y + pr->h / 2);
    gui_inject_release();
    int grew_r = pr->w > w0;

    /* 左边缘左移 30：宽增大、原点左移。 */
    int lw = pr->w, lx = pr->x;
    gui_inject_press(pr->x + 3, pr->y + pr->h / 2);
    gui_inject_move(pr->x - 30, pr->y + pr->h / 2);
    gui_inject_release();
    int grew_l = pr->w > lw && pr->x < lx;

    /* 下边缘 +30。 */
    int bh = pr->h;
    gui_inject_press(pr->x + pr->w / 2, pr->y + pr->h - 3);
    gui_inject_move(pr->x + pr->w / 2, pr->y + pr->h + 30);
    gui_inject_release();
    int grew_b = pr->h > bh;

    /* 上边缘上移 20：高增大、原点上移。 */
    int th = pr->h, ty = pr->y;
    gui_inject_press(pr->x + pr->w / 2, pr->y + 3);
    gui_inject_move(pr->x + pr->w / 2, pr->y - 20);
    gui_inject_release();
    int grew_t = pr->h > th && pr->y < ty;

    /* min clamp：右下拖到极小，宽高不得低于 40。 */
    gui_inject_press(pr->x + pr->w - 3, pr->y + pr->h - 3);
    gui_inject_move(pr->x + 5, pr->y + 5);
    gui_inject_release();
    int min_ok = pr->w >= 40 && pr->h >= 40;

    /* max clamp：右边缘继续拉宽，宽不得超过 200。 */
    gui_inject_press(pr->x + pr->w - 3, pr->y + pr->h / 2);
    gui_inject_move(pr->x + 400, pr->y + pr->h / 2);
    gui_inject_release();
    int max_ok = pr->w <= 200;

    /* 父框约束拖拽：拖向父框外，必须夹回父框内。 */
    gui_inject_press(pg->x + 10, pg->y + 10);
    gui_inject_move(pp->x - 60, pp->y - 60);
    gui_inject_release();
    int clamped = pg->x >= pp->x && pg->y >= pp->y &&
                  pg->x + pg->w <= pp->x + pp->w &&
                  pg->y + pg->h <= pp->y + pp->h;

    /* 偏移跨帧保持：再跑一轮布局，位置不得被重置。 */
    int gx = pg->x, gy = pg->y;
    layout_run();
    int persist = pg->x == gx && pg->y == gy;

    uint32_t measured = stat_layout_nodes();
    uint32_t total = tree_count_nodes();
    int ok = grew_r && grew_l && grew_b && grew_t && min_ok && max_ok &&
             clamped && persist && measured <= total && resolve_r && resolve_g;

    ser_write("GUI:interact grew_r="); ser_dec(grew_r);
    ser_write(" grew_l="); ser_dec(grew_l);
    ser_write(" grew_b="); ser_dec(grew_b);
    ser_write(" grew_t="); ser_dec(grew_t);
    ser_write(" min_ok="); ser_dec(min_ok);
    ser_write(" max_ok="); ser_dec(max_ok);
    ser_write(" clamped="); ser_dec(clamped);
    ser_write(" persist="); ser_dec(persist);
    ser_write(" resolve_r="); ser_dec(resolve_r);
    ser_write(" resolve_g="); ser_dec(resolve_g);
    ser_write(" measured="); ser_dec(measured);
    ser_write(" total="); ser_dec(total);
    ser_write(" result="); ser_dec(ok ? 1 : 0); ser_write("\n");
    gui_end();
}

/* ---- 组件层自检探针 ------------------------------------------------------ */

static void gui_probe_note(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_notepad_open("/notes.txt");
    gui_frame();
    ser_write("GUI:note lines="); ser_dec(gui_notepad_lines());
    ser_write(" col="); ser_dec(gui_notepad_col());
    ser_write(" dirty="); ser_dec(gui_notepad_dirty());
    ser_write(" full="); ser_dec(gui_notepad_full());
    ser_write(" result="); ser_dec(gui_notepad_active() ? 1 : 0);
    ser_write("\n");
    gui_end();
}

/* 终端滚动自检：灌 >屏 输出；mid=1 滚轮上翻到中段留屏，mid=0 贴底跟随。
 * 串口打印 SCROLL:term top/total，供回归与截图核验。 */
static void gui_probe_term_scroll(int mid) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();

    gui_term_open();
    for (int i = 0; i < 30; i++) gui_term_run(0, "echo scroll-line");
    block *tb = btable_get(gui_term_root(0));
    int tcx = tb ? tb->x + tb->w / 2 : 0, tcy = tb ? tb->y + tb->h / 2 : 0;
    gui_frame();
    ser_write("SCROLL:term seed total="); ser_dec(gui_term_lines(0));
    ser_write(" follow="); ser_dec(gui_term_follow(0)); ser_write("\n");
    if (mid) {
        gui_inject_wheel(tcx, tcy, -1);
        gui_inject_wheel(tcx, tcy, -1);
        gui_frame();
        ser_write("SCROLL:term up top="); ser_dec(gui_term_scroll_top(0));
        ser_write(" total="); ser_dec(gui_term_lines(0));
        ser_write(" follow="); ser_dec(gui_term_follow(0)); ser_write("\n");
    } else {
        gui_frame();
        ser_write("SCROLL:term bottom top="); ser_dec(gui_term_scroll_top(0));
        ser_write(" total="); ser_dec(gui_term_lines(0));
        ser_write(" follow="); ser_dec(gui_term_follow(0)); ser_write("\n");
    }
    gui_end();
}

/* 记事本滚动自检：灌 60 行，滚轮上翻到中段留屏；串口 SCROLL:note top/total。 */
static void gui_probe_note_scroll(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();

    gui_notepad_open("/notes.txt");
    for (int i = 0; i < 59; i++) { gui_inject_key(10); gui_inject_key('x'); }
    block *nb = btable_get(gui_notepad_root());
    int ncx = nb ? nb->x + nb->w / 2 : 0, ncy = nb ? nb->y + nb->h / 2 : 0;
    gui_frame();
    ser_write("SCROLL:note seed total="); ser_dec(gui_notepad_lines()); ser_write("\n");
    gui_inject_wheel(ncx, ncy, -1);
    gui_inject_wheel(ncx, ncy, -1);
    gui_frame();
    ser_write("SCROLL:note up top="); ser_dec(gui_notepad_scroll_top());
    ser_write(" total="); ser_dec(gui_notepad_lines()); ser_write("\n");
    gui_end();
}

/* P3b 滚动残影取证：由 gui_shell_cmd 主流程在 con_request_mode(VBE24) + gui_begin +
 * demo_build 之后调用（会话已在图形模式，不在此函数内 gui_begin）。灌 30 行编号
 * echo；bottom 贴底跟随，up 滚轮上翻两格；逐逻辑行 dump 文本与块矩形，打开
 * damage 串口转储；会话留活进 gui_idle_loop，供 host screendump 比对。 */
static void scroll_residue_dump(const char *tag) {
    int top = gui_term_scroll_top(0);
    int total = gui_term_lines(0);
    block *tb = btable_get(gui_term_root(0));
    ser_write("SCROLL:residue "); ser_write(tag);
    ser_write(" top="); ser_dec(top);
    ser_write(" total="); ser_dec(total);
    ser_write(" follow="); ser_dec(gui_term_follow(0));
    if (tb) {
        ser_write(" rect x="); ser_dec(tb->x);
        ser_write(" y="); ser_dec(tb->y);
        ser_write(" w="); ser_dec(tb->w);
        ser_write(" h="); ser_dec(tb->h);
    }
    ser_write("\n");
    for (int idx = 0; idx < total; idx++) {
        ser_write("SCROLL:residue line="); ser_dec(idx);
        ser_write(" text="); ser_write(gui_term_line(0, idx));
        ser_write("\n");
    }
}

static void scroll_residue_run(const char *mode) {
    gui_term_open();
    /* 编号行种子 L01..L30：各行字形/文本可区分，供逐行残影比对。 */
    static const char *seed30[30] = {
        "echo L01", "echo L02", "echo L03", "echo L04", "echo L05",
        "echo L06", "echo L07", "echo L08", "echo L09", "echo L10",
        "echo L11", "echo L12", "echo L13", "echo L14", "echo L15",
        "echo L16", "echo L17", "echo L18", "echo L19", "echo L20",
        "echo L21", "echo L22", "echo L23", "echo L24", "echo L25",
        "echo L26", "echo L27", "echo L28", "echo L29", "echo L30"
    };
    for (int i = 0; i < 30; i++) gui_term_run(0, seed30[i]);
    block *tb = btable_get(gui_term_root(0));
    int tcx = tb ? tb->x + tb->w / 2 : 0, tcy = tb ? tb->y + tb->h / 2 : 0;
    gui_probe_dmg_dump(1);
    gui_probe_order_dump(1);   /* P3-b2c 判别 2：DRAW_ORDER 带 snap 字段，查 body 是否入链 */
    gui_force_next_frame();
    layout_run(); gui_frame();
    scroll_residue_dump("bottom");

    if (!strcmp_probe(mode, "up")) {
        gui_inject_wheel(tcx, tcy, -1);
        gui_inject_wheel(tcx, tcy, -1);
        gui_force_next_frame();
        layout_run(); gui_frame();
        scroll_residue_dump("up");
    }
}

static void gui_probe_cv(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_canvas_demo();
    gui_frame();
    ser_write("GUI:canvas w="); ser_dec(gui_canvas_w());
    ser_write(" h="); ser_dec(gui_canvas_h());
    ser_write(" active="); ser_dec(gui_canvas_active());
    ser_write(" result="); ser_dec(gui_canvas_active() ? 1 : 0);
    ser_write("\n");
    gui_end();
}

static void gui_probe_fm(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_filemgr_open("/");
    gui_frame();
    ser_write("GUI:fm entries="); ser_dec(gui_filemgr_count());
    ser_write(" active="); ser_dec(gui_filemgr_is_open());
    ser_write(" result="); ser_dec(gui_filemgr_is_open() ? 1 : 0);
    ser_write("\n");
    gui_end();
}

static void gui_probe_img(const char *path) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    const char *p = (path && *path) ? path : "/samples/desktop.bmp";
    gui_images_open(p);
    gui_frame();
    ser_write("GUI:img file="); ser_write(gui_images_name());
    ser_write(" w="); ser_dec(gui_images_w());
    ser_write(" h="); ser_dec(gui_images_h());
    ser_write(" ok="); ser_dec(gui_images_ok());
    ser_write(" result="); ser_dec(gui_images_ok() ? 1 : 0);
    ser_write(" reason="); ser_write(gui_images_reason());
    ser_write("\n");
    gui_end();
}

static void gui_probe_br(void) {
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_browser_probe_sample();
    gui_frame();
    ser_write("GUI:br bytes="); ser_dec(gui_browser_bytes());
    ser_write(" nodes="); ser_dec(gui_browser_nodes());
    ser_write(" blocks="); ser_dec(gui_browser_blocks());
    ser_write(" active="); ser_dec(gui_browser_active());
    ser_write(" result="); ser_dec(gui_browser_active() ? 1 : 0);
    ser_write("\n");
    gui_end();
}

/* C2 浏览器取证探针族：edit 地址栏编辑 / hist 后退前进 / error 错误页 /
 * two 双实例历史独立。串口打点见 BROWSER:open/nav/hist 与 BR:* 行。 */
static void gui_probe_brcase(const char *mode) {
    int tail = !strcmp_probe(mode, "tail") || !strcmp_probe(mode, "animshot");
    /* tail/animshot 取证需留在 VBE24 GUI 帧里供主机截屏（同 mw 探针口径）；
     * 其余 brcase 为串口探针，跑完经 gui_end 退回控制台。 */
    if (tail) {
        con_set_gui_mode(1);
        if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
            ser_write("BR:tail result=0 reason=mode\n");
            con_set_gui_mode(0);
            return;
        }
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    if (!strcmp_probe(mode, "edit")) {
        gui_browser_probe_sample();
        gui_br_type(0, "example.com/x");
        const char *a = gui_br_addr(0);
        ser_write("BR:edit addr="); ser_write(a);
        ser_write(" len="); ser_dec(tb_xlen(a));
        ser_write(" active="); ser_dec(gui_browser_active());
        ser_write("\n");
    } else if (!strcmp_probe(mode, "hist")) {
        gui_browser_probe_sample();
        gui_br_type(0, "sample://page2");
        gui_br_submit(0);
        ser_write("BR:hist after-nav len="); ser_dec(gui_br_hist_len(0));
        ser_write(" url="); ser_write(gui_br_url(0)); ser_write("\n");
        gui_br_back(0);
        ser_write("BR:back url="); ser_write(gui_br_url(0));
        ser_write(" hist="); ser_dec(gui_br_hist_len(0)); ser_write("\n");
        gui_br_fwd(0);
        ser_write("BR:fwd url="); ser_write(gui_br_url(0));
        ser_write(" hist="); ser_dec(gui_br_hist_len(0)); ser_write("\n");
    } else if (!strcmp_probe(mode, "error")) {
        gui_browser_probe_sample();
        gui_br_type(0, "http://127.0.0.1:9/nope");
        gui_br_submit(0);
        ser_write("BR:error active="); ser_dec(gui_browser_active());
        ser_write(" url="); ser_write(gui_br_url(0));
        ser_write(" hist="); ser_dec(gui_br_hist_len(0));
        ser_write("\n");
    } else if (!strcmp_probe(mode, "two")) {
        gui_browser_probe_sample();
        gui_br_open_sample("sample://page2");
        for (int i = 0; i < 2; i++) {
            ser_write("BROWSER:inst idx="); ser_dec((uint32_t)i);
            ser_write(" url="); ser_write(gui_br_url(i));
            ser_write(" hist="); ser_dec(gui_br_hist_len(i));
            ser_write(" active="); ser_dec(tb_is_active(gui_br_inst_id(i)) ? 1 : 0);
            ser_write("\n");
        }
    } else if (!strcmp_probe(mode, "anim") || !strcmp_probe(mode, "animshot")) {
        /* browser-gap-1211：rAF 演示页。anim 走 24 步短探针；animshot 走 400 步
         * （≈8s）保持动画在屏，供主机两次 screendump 比对位移/缩放。每帧后睡
         * 2 tick 让 PIT 节拍推进，回调随提交帧执行。 */
        gui_browser_probe_anim();
        int steps = !strcmp_probe(mode, "animshot") ? 400 : 24;
        for (int i = 0; i < steps; i++) {
            gui_frame();
            task_sleep_ticks(2);
        }
        uint32_t fr = 0, dr = 0;
        int ax = 0, ay = 0, aw = 0, ah = 0;
        const char *cnt = "";
        gui_browser_anim_stats(0, &fr, &dr, &ax, &ay, &aw, &ah, &cnt);
        ser_write("BR:anim frames="); ser_dec(fr);
        ser_write(" drops="); ser_dec(dr);
        ser_write(" box="); ser_dec((uint32_t)ax); ser_write(","); ser_dec((uint32_t)ay);
        ser_write(","); ser_dec((uint32_t)aw); ser_write(","); ser_dec((uint32_t)ah);
        ser_write(" counter="); ser_write(cnt ? cnt : "");
        ser_write("\n");
    } else if (!strcmp_probe(mode, "tail")) {
        /* 夹具，非运行期路径：长文本 -> 短文本帧差，核验旧长文本尾部零残留。 */
        gui_browser_probe_sample();
        gui_br_type(0, "wwwwwwwwwwwwwwwwwwwwwwwwwwwwwwww");
        gui_frame();
        block *abL = btable_get(gui_br_addr_blk(0));
        if (abL && abL->parent) {
            block *pr = abL->parent;
            ser_write("BR:tail-long len="); ser_dec(tb_xlen(gui_br_addr(0)));
            ser_write(" ab="); ser_dec(abL->x); ser_write(","); ser_dec(abL->y);
            ser_write(","); ser_dec(abL->w); ser_write(","); ser_dec(abL->h);
            ser_write(" bar="); ser_dec(pr->x); ser_write(","); ser_dec(pr->y);
            ser_write(","); ser_dec(pr->w); ser_write(","); ser_dec(pr->h);
            ser_write("\n");
        }
        gui_br_type(0, "ab");
        gui_frame();
        block *abS = btable_get(gui_br_addr_blk(0));
        if (abS) {
            ser_write("BR:tail-short len="); ser_dec(tb_xlen(gui_br_addr(0)));
            ser_write(" ab="); ser_dec(abS->x); ser_write(","); ser_dec(abS->y);
            ser_write(","); ser_dec(abS->w); ser_write(","); ser_dec(abS->h);
            ser_write("\n");
        }
    } else if (!strcmp_probe(mode, "bm")) {
        /* v298-browser：书签增删/列出 + 浏览记录环表取证（内存有界）。 */
        gui_browser_probe_sample();
        gui_br_bm_add(0, gui_br_url(0));
        gui_br_bm_add(0, "http://example.com/bookmark-one");
        gui_br_bm_add(0, "http://example.com/bookmark-two");
        gui_br_bm_add(0, "http://example.com/bookmark-one");   /* 重复：应被去重 */
        int bmn = gui_br_bm_count(0);
        ser_write("BR:bm count="); ser_dec(bmn); ser_write("\n");
        for (int i = 0; i < bmn; i++) {
            ser_write("BR:bm["); ser_dec((uint32_t)i);
            ser_write("]="); ser_write(gui_br_bm_get(0, i)); ser_write("\n");
        }
        gui_br_bm_del(0, "http://example.com/bookmark-one");
        ser_write("BR:bm after-del count="); ser_dec(gui_br_bm_count(0)); ser_write("\n");
        /* 书签可见列出面板（模式 1）。 */
        gui_br_list_open(0, 1);
        ser_write("BR:bm-list mode="); ser_dec(gui_br_list_mode(0));
        ser_write(" n="); ser_dec(gui_br_bm_count(0)); ser_write("\n");
        /* 浏览记录流水：初始 sample + 两次导航（最近在前）。 */
        gui_br_type(0, "sample://page2"); gui_br_submit(0);
        gui_br_type(0, "sample://local"); gui_br_submit(0);
        int h2 = gui_br_hist2_count(0);
        ser_write("BR:hist2 count="); ser_dec(h2); ser_write("\n");
        for (int i = 0; i < h2; i++) {
            ser_write("BR:hist2["); ser_dec((uint32_t)i);
            ser_write("]="); ser_write(gui_br_hist2_get(0, i)); ser_write("\n");
        }
        /* 历史可见列出面板（模式 2）。 */
        gui_br_list_open(0, 2);
        ser_write("BR:hist2-list mode="); ser_dec(gui_br_list_mode(0));
        ser_write(" n="); ser_dec(gui_br_hist2_count(0)); ser_write("\n");
    }
    layout_run();
    gui_frame();
    if (!tail) gui_end();
}

/* ---- style 档位探针（app / calm） --------------------------------------- */

static int style_contains(const char *s, const char *needle) {
    if (!s || !needle) return 0;
    for (; *s; s++) {
        const char *a = s, *b = needle;
        while (*b && *a == *b) { a++; b++; }
        if (!*b) return 1;
    }
    return 0;
}

static uint32_t probe_read_px(int x, int y) {
    volatile uint8_t *fb = gfx24_lfb_ptr();
    if (!fb || x < 0 || y < 0 || x >= disp_w() || y >= disp_h()) return 0;
    uint32_t pitch = gfx24_pitch();
    uint8_t stride = gfx24_stride();
    const uint8_t *p = fb + (uint32_t)y * pitch + (uint32_t)x * stride;
    return ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[0];
}

static block *probe_find_taskbar(void) {
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (b && b->layer == LAYER_CHROME && b->bleed) return b;
    }
    return 0;
}

static block *probe_find_panel_body(void) {
    /* 选面积最小的非标题带 WORK 块：避开含标题行的面板根，落到面板体。 */
    block *best = 0; int best_area = (1 << 30);
    for (uint32_t id = 1; id <= btable_capacity(); id++) {
        block *b = btable_get(id);
        if (!b || b->layer != LAYER_WORK) continue;
        if (b->st.role_bg == ROLE_BAR) continue;
        if (b->w < 40 || b->h < 24) continue;
        int area = b->w * b->h;
        if (area < best_area) { best = b; best_area = area; }
    }
    return best;
}

static void gui_probe_style(const char *mode) {
    int want_calm = mode && style_contains(mode, "calm");
    /* 像素读数必须在 gfx24 后端上：探针在文本控制台里直跑时 LFB 为空，
     * 读数恒 0；先进入 VBE24，收尾再强制回文本控制台。 */
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        con_set_gui_mode(0);
        ser_write("GUI:style mode="); ser_write(want_calm ? "calm" : "app");
        ser_write(" file=0 taskbar=0 panel_corner=0 residue=0 result=0\n");
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    gui_style_set(want_calm);
    layout_run();
    gui_frame();

    char buf[64]; buf[0] = 0;
    fs_read_text("/etc/style", buf, sizeof(buf) - 1);
    int file_ok = want_calm ? style_contains(buf, "calm")
                            : style_contains(buf, "app");

    const struct style *tok = gui_active_style();
    block *tb = probe_find_taskbar();
    int tb_ok = 0;
    if (tb) {
        uint32_t px = probe_read_px(tb->x + 4, tb->y + 4);
        tb_ok = (px == tok->bar);   /* full-bleed 任务栏满铺（取内行，避开边缘描边） */
    }

    block *panel = probe_find_panel_body();
    int corner_cut = 0;
    if (panel && want_calm) {
        uint32_t outer = probe_read_px(panel->x, panel->y);
        /* calm 外角被超椭圆裁成背景色；app 不圆角，外角不判背景。 */
        corner_cut = (outer == tok->bg);
    }

    /* 连切两次回到目标档位：内填不得残留上一档形状。 */
    gui_style_set(!want_calm);
    layout_run(); gui_frame();
    gui_style_set(want_calm);
    layout_run(); gui_frame();
    int residue = 1;
    if (panel) {
        /* 取面板体中点，避开圆角切口与边缘描边，校验内填未残留上一档。 */
        uint32_t inner = probe_read_px(panel->x + panel->w / 2, panel->y + panel->h / 2);
        residue = (inner == tok->panel);
    }

    int result = file_ok && tb_ok && residue &&
                 (!want_calm || corner_cut);
    ser_write("GUI:style mode="); ser_write(want_calm ? "calm" : "app");
    ser_write(" file="); ser_dec(file_ok);
    ser_write(" taskbar="); ser_dec(tb_ok);
    ser_write(" panel_corner="); ser_dec(corner_cut);
    ser_write(" residue="); ser_dec(residue);
    ser_write(" result="); ser_dec(result);
    ser_write("\n");
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

static void gui_probe_term(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:term count=0 result=0\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    gui_term_open();
    gui_term_run(0, "cd /");
    gui_term_run(0, "ls");
    gui_term_run(0, "help");
    gui_term_run(0, "cat /etc/lang");
    gui_term_open();
    gui_term_run(1, "mkdir /work");
    gui_term_run(1, "cd /work");
    gui_term_run(1, "ls");

    int n = gui_term_count();
    const char *c0 = gui_term_cwd(0);
    const char *c1 = gui_term_cwd(1);
    const char *l0 = gui_term_last_line(0);
    const char *l1 = gui_term_last_line(1);
    int two = n >= 2;
    int cwd_diff = strcmp_probe(c0, c1) != 0;
    int line_diff = strcmp_probe(l0, l1) != 0;

    /* shell_exec 复用证据：help 首行标题命中命令清单；cat /etc/lang 有回显。 */
    int help_ok = 0, lang_ok = 0;
    for (int k = 0; k < gui_term_lines(0); k++) {
        const char *ln = gui_term_line(0, k);
        if (style_contains(ln, "command")) help_ok = 1;
        if (style_contains(ln, "lang") || style_contains(ln, "cat")) lang_ok = 1;
    }
    int result = two && cwd_diff && line_diff && help_ok && lang_ok;

    ser_write("GUI:term count="); ser_dec(n);
    ser_write(" cwd0="); ser_write(c0);
    ser_write(" cwd1="); ser_write(c1);
    ser_write(" iso="); ser_dec(cwd_diff && line_diff);
    ser_write(" help="); ser_dec(help_ok);
    ser_write(" lang="); ser_dec(lang_ok);
    ser_write(" result="); ser_dec(result);
    ser_write("\n");

    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

/* R5 桌面拖拽 + 持久化确定性探针：播种桌面后，内核注入一次拖拽把条目 0
 * 从兜底位拖到 (180,180)；松手落盘后从持久层读回比对。结果串行打印：
 *   GUI:r5desk n=.. before=(x,y) after=(x,y) saved=(x,y) moved=.. saved=.. reload=.. result=..
 * 探针保留 GUI 帧供 HMP screendump 取证。 */
static void gui_probe_r5desk(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:r5desk n=0 result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    if (desk_n < 1) {
        ser_write("GUI:r5desk n=0 result=0 reason=empty\n");
        return;
    }
    block *b = btable_get(desk_item_blk[0]);
    int bx0 = b->x, by0 = b->y;
    gui_inject_press(b->x + 20, b->y + 20);
    gui_inject_move(180, 180);
    gui_inject_release();
    layout_run();
    gui_frame();
    int bx1 = b->x, by1 = b->y;
    int moved = (bx1 != bx0 || by1 != by0);

    desk_layout_load();   /* 从持久层重新读回，核验落盘内容 */
    int sx = -1, sy = -1, saved = desk_save_lookup(desk_names[0], &sx, &sy);
    int reload = saved && sx == bx1 && sy == by1;
    int result = moved && saved && reload;

    ser_write("GUI:r5desk n="); ser_dec((uint32_t)desk_n);
    ser_write(" before=("); ser_dec((uint32_t)bx0); ser_write(","); ser_dec((uint32_t)by0);
    ser_write(") after=("); ser_dec((uint32_t)bx1); ser_write(","); ser_dec((uint32_t)by1);
    ser_write(") saved=("); ser_dec((uint32_t)sx); ser_write(","); ser_dec((uint32_t)sy);
    ser_write(") moved="); ser_dec((uint32_t)moved);
    ser_write(" saved="); ser_dec((uint32_t)saved);
    ser_write(" reload="); ser_dec((uint32_t)reload);
    ser_write(" result="); ser_dec((uint32_t)result);
    ser_write("\n");
}

/* R5 双击探针：桌面找到首个 .ce/.exe 条目，内核注入两次快速按下/松开，
 * 触发 on_dblclick；串行回打 `GUI:desk dbl run=...`。保留帧供截图。 */
static void gui_probe_r5dbl(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:r5dbl result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    int idx = -1;
    for (int i = 0; i < desk_n; i++) {
        if (desk_ext_is(desk_names[i], "ce") || desk_ext_is(desk_names[i], "exe")) {
            idx = i; break;
        }
    }
    if (idx < 0) {
        ser_write("GUI:r5dbl result=0 reason=no-ce\n");
        return;
    }
    block *b = btable_get(desk_item_blk[idx]);
    int cx = b->x + 20, cy = b->y + 20;
    gui_inject_press(cx, cy); gui_inject_release();
    gui_inject_press(cx, cy); gui_inject_release();
    layout_run();
    gui_frame();
    ser_write("GUI:r5dbl idx="); ser_dec((uint32_t)idx);
    ser_write(" name="); ser_write(desk_names[idx]);
    ser_write("\n");
}

/* P1b 半出屏取证探针：`gui offscreen before|after`。
 * 复用真实记事本实例（gui_notepad_open），经 gui_inject_press/move/release
 * 真实拖拽路径把窗口拖到 x=-120；保留帧供 HMP screendump。
 * before：窗口在 x>=0；after：左缘出屏，并回读命中探针——被裁左段未命中，
 * 屏内右段仍命中本窗。drag_mode/drag_bounds 为本探针注入，非生产范式。 */
static void gui_probe_offscreen(const char *mode) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:offscreen result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_notepad_open(0);
    block *pr = btable_get(gui_notepad_root());
    if (!pr) {
        ser_write("GUI:offscreen result=0 reason=root\n");
        return;
    }
    pr->drag_mode = DRAG_TITLE;       /* 探针注入：真实实例放开标题拖拽 */
    pr->drag_bounds = BOUND_LOOSE;
    gui_frame();

    if (!strcmp_probe(mode, "after")) {
        int x0 = pr->x, y0 = pr->y, w = pr->w, h = pr->h;
        int want_x = -120;
        int cx = x0 + w / 2, cy = y0 + 10;
        gui_inject_press(cx, cy);
        gui_inject_move(want_x + w / 2, y0 + 10);
        gui_inject_release();
        gui_frame();
        int ox = pr->x + 4, oy = pr->y + 10;
        int out_id = gui_hit_test(ox, oy);
        int in_id  = gui_hit_test(pr->x + w - 20, pr->y + 10);
        ser_write("GUI:offscreen after x="); ser_dec(pr->x);
        ser_write(" y="); ser_dec(pr->y);
        ser_write(" w="); ser_dec(pr->w);
        ser_write(" h="); ser_dec(pr->h);
        ser_write(" ox="); ser_dec(ox);
        ser_write(" oy="); ser_dec(oy);
        ser_write(" hit_out="); ser_dec(out_id);
        ser_write(" hit_in="); ser_dec(in_id);
        ser_write(" target="); ser_dec(pr->id);
        ser_write("\n");
    } else {
        ser_write("GUI:offscreen before x="); ser_dec(pr->x);
        ser_write(" y="); ser_dec(pr->y);
        ser_write(" w="); ser_dec(pr->w);
        ser_write(" h="); ser_dec(pr->h);
        ser_write("\n");
    }
}

/* P4-b registry 产品路径取证：term 开/聚焦/注销全流程在 registry 上的投影。
 * `gui rtest`：开 2 终端 -> 聚焦 idx1 -> R1 dump；关 idx1 -> R2 dump；关 idx0 -> R3 dump。 */
static void gui_probe_rtest(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("RTEST:result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    gui_term_open();
    gui_term_open();
    gui_term_focus(1);
    gui_probe_rlive();                 /* R1: n=2, active=第二条 */
    gui_term_close_inst(1);
    gui_probe_rlive();                 /* R2: n=1, active=剩余第一条 */
    gui_term_close_inst(0);
    gui_probe_rlive();                 /* R3: n=0, active=0 */
}

/* P4-c images 登记/注销取证：开图片 -> I1 dump(n=1,kind=5)；关图片 -> I2 dump(n=0)。 */
static void gui_probe_imtest(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("IMTEST:result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    gui_images_open(0);
    gui_probe_rlive();                 /* I1: n=1, kind=5 */
    gui_images_close();
    gui_probe_rlive();                 /* I2: n=0, active=0 */
}

/* 多窗口隔离取证探针：`gui mw <term|fm|focus|cap|close>`。各模式自建帧并保留
 * 供 screendump；串口打点见 REPORT.md。复用真实 open/focus/close 路径。 */
static void gui_probe_mw(const char *mode) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("MW:result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    if (!strcmp_probe(mode, "term")) {
        gui_term_open();
        gui_term_run(0, "mkdir /work");
        gui_term_run(0, "cd /work");
        gui_term_open();
        gui_term_run(1, "ls");
        gui_term_type(0, "hel");              /* A 行缓冲未提交 */
        gui_term_focus(1);                     /* 真实点击聚焦路径：切 hook + raise */
        gui_inject_key('x'); gui_inject_key('y');   /* 键入应落 B */
        const char *c0 = gui_term_cwd(0);
        const char *c1 = gui_term_cwd(1);
        const char *b0 = gui_term_line_buf(0);
        const char *b1 = gui_term_line_buf(1);
        int h0 = gui_term_hist_n(0);
        int h1 = gui_term_hist_n(1);
        int iso = (strcmp_probe(c0, "/work") == 0 && strcmp_probe(c1, "/") == 0 &&
                   strcmp_probe(b0, "hel") == 0 && strcmp_probe(b1, "xy") == 0);
        ser_write("MW:term cwd0="); ser_write(c0);
        ser_write(" cwd1="); ser_write(c1);
        ser_write(" buf0="); ser_write(b0);
        ser_write(" buf1="); ser_write(b1);
        ser_write(" hist0="); ser_dec(h0);
        ser_write(" hist1="); ser_dec(h1);
        ser_write(" iso="); ser_dec(iso); ser_write("\n");
    } else if (!strcmp_probe(mode, "fm")) {
        gui_filemgr_open("/etc");
        gui_filemgr_open("/");
        int n0 = gui_fm_count_inst(0);
        if (n0 > 4) gui_fm_select(0, 4);      /* A 选中第 5 行 */
        const char *c0 = gui_fm_cwd_inst(0);
        const char *c1 = gui_fm_cwd_inst(1);
        int n1 = gui_fm_count_inst(1);
        int s0 = gui_fm_sel_inst(0);
        int s1 = gui_fm_sel_inst(1);
        int iso = (strcmp_probe(c0, "/etc") == 0 && strcmp_probe(c1, "/") == 0 && s1 == 0);
        ser_write("MW:fm cwd0="); ser_write(c0);
        ser_write(" cwd1="); ser_write(c1);
        ser_write(" n0="); ser_dec(n0);
        ser_write(" n1="); ser_dec(n1);
        ser_write(" sel0="); ser_dec(s0);
        ser_write(" sel1="); ser_dec(s1);
        ser_write(" iso="); ser_dec(iso); ser_write("\n");
    } else if (!strcmp_probe(mode, "focus")) {
        gui_term_open();
        gui_term_open();
        gui_term_focus(1);                     /* B 置前 + 标题高亮 */
        /* P2b z 取证：转储两实例根块 id/layer/z；后开并被聚焦的 t1 z 应 > t0。 */
        block *z0 = btable_get(gui_term_root(0));
        block *z1 = btable_get(gui_term_root(1));
        ser_write("MW:focus active="); ser_dec(gui_term_active_idx());
        ser_write(" t0 id="); ser_dec(z0 ? z0->id : 0);
        ser_write(" layer="); ser_dec(z0 ? z0->layer : 0);
        ser_write(" z="); ser_dec(z0 ? (uint32_t)z0->z : 0);
        ser_write(" t1 id="); ser_dec(z1 ? z1->id : 0);
        ser_write(" layer="); ser_dec(z1 ? z1->layer : 0);
        ser_write(" z="); ser_dec(z1 ? (uint32_t)z1->z : 0);
        ser_write("\n");
    } else if (!strcmp_probe(mode, "ovl0") || !strcmp_probe(mode, "ovl")) {
        /* P2b 合成链表序翻转取证（路径二，非像素口径）：全屏 BLK_FREE 包装帧 F
         * 内挂两个异色纯 WORK 面板 A(8,8,300x220, PANEL) / B(140,64,300x220,
         * BAR)，各自挂树后显式 ui_z_front()。开 gui_probe_order_dump 开关，把
         * sort_paint() 输出的绘制顺序表打成 DRAW_ORDER 串口行。
         * ovl0 出 before 表（B 后开在上）；ovl 经 gui_raise_to_front 抬 A 后出
         * after 表。门禁按链表次序断言 A/B 相对次序翻转、其余块次序不动。 */
        gui_probe_order_dump(1);
        blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
        block_id F = b_free(0, &fr);

        blk_spec sa = spec_panel(LAYER_WORK, 300, 220, 0);
        sa.role_bg = ROLE_PANEL;
        block_id aid = b_rect(F, &sa);
        block *oa = btable_get(aid);
        oa->x = 8;  oa->y = 8;  oa->moved = 1;
        ui_z_front(oa);

        blk_spec sb = spec_panel(LAYER_WORK, 300, 220, 0);
        sb.role_bg = ROLE_BAR;
        block_id bid = b_rect(F, &sb);
        block *ob = btable_get(bid);
        ob->x = 140; ob->y = 64; ob->moved = 1;
        ui_z_front(ob);

        int raise = !strcmp_probe(mode, "ovl");
        gui_force_next_frame();          /* 拆掉同 tick 双提交门控，确保本帧过 sort_paint */
        layout_run();
        /* 夹具，非运行期路径：探针路径 mw ovl/open2 取证帧，手动 layout_run 清脏位后
         * 整树强制重绘供主机截屏比对；非运行期应用旁路。 */
        gui_mark_dirty(gui_root_block()->id);
        gui_frame();
        if (!raise) {
            ser_write("MW:ovl before Aid="); ser_dec(aid);
            ser_write(" Az="); ser_dec(oa ? (uint32_t)oa->z : 0);
            ser_write(" Ax="); ser_dec(oa ? (uint32_t)oa->x : 0);
            ser_write(" Ay="); ser_dec(oa ? (uint32_t)oa->y : 0);
            ser_write(" Aw="); ser_dec(oa ? (uint32_t)oa->w : 0);
            ser_write(" Ah="); ser_dec(oa ? (uint32_t)oa->h : 0);
            ser_write(" Bid="); ser_dec(bid);
            ser_write(" Bz="); ser_dec(ob ? (uint32_t)ob->z : 0);
            ser_write(" Bx="); ser_dec(ob ? (uint32_t)ob->x : 0);
            ser_write(" By="); ser_dec(ob ? (uint32_t)ob->y : 0);
            ser_write(" Bw="); ser_dec(ob ? (uint32_t)ob->w : 0);
            ser_write(" Bh="); ser_dec(ob ? (uint32_t)ob->h : 0);
            ser_write("\n");
        } else {
            gui_raise_to_front(aid);        /* 抬 A（真实置前路径） */
            gui_force_next_frame();
            layout_run(); gui_frame();
            oa = btable_get(aid);
            ob = btable_get(bid);
            ser_write("MW:ovl after Aid="); ser_dec(aid);
            ser_write(" Az="); ser_dec(oa ? (uint32_t)oa->z : 0);
            ser_write(" Bid="); ser_dec(bid);
            ser_write(" Bz="); ser_dec(ob ? (uint32_t)ob->z : 0);
            ser_write("\n");
        }
    } else if (!strcmp_probe(mode, "cap")) {
        gui_term_open(); gui_term_open(); gui_term_open(); gui_term_open();
        gui_term_open();                       /* 第 5 个：到上限，回提示行不崩 */
        ser_write("MW:cap count="); ser_dec(gui_term_count()); ser_write("\n");
    } else if (!strcmp_probe(mode, "close")) {
        /* P3a：显式打开 damage 只读导出转储（默认关）。两窗落定后先跑一帧
         * 安静帧（无新增脏标记，DMG rects=0），再关 idx0 跑关窗帧，导出集合
         * 覆盖被关窗口区域；帧序列与真实 open/close 路径一致，不改绘制逻辑。 */
        gui_probe_dmg_dump(1);
        gui_term_open();
        gui_term_open();
        tb_poll();                        /* 任务栏按钮随实例集合重建（同 idle 节拍） */
        gui_force_next_frame();
        layout_run(); gui_frame();
        gui_force_next_frame();
        layout_run(); gui_frame();
        gui_term_close_inst(0);                /* 只关被点实例 A */
        tb_poll();                        /* 关闭后按钮集合重建，slot 子树补标脏 */
        gui_force_next_frame();
        layout_run(); gui_frame();
        int n = gui_term_count();
        const char *c1 = gui_term_count() > 0 ? gui_term_cwd(1) : "-";
        ser_write("MW:close count="); ser_dec(n);
        ser_write(" cwd1="); ser_write(c1);
        ser_write(" active="); ser_dec(gui_term_active_idx()); ser_write("\n");
    } else if (!strcmp_probe(mode, "open2")) {
        /* P3a 正交对照取证：只开两个终端、不关，供测试截关窗前帧；摆放与
         * close 模式同构（级联 idx0/idx1）。同样打开 DMG 转储留证。 */
        gui_probe_dmg_dump(1);
        gui_term_open();
        gui_term_open();
        tb_poll();
        gui_force_next_frame();
        layout_run(); gui_frame();
        gui_force_next_frame();
        layout_run(); gui_frame();
        ser_write("MW:open2 count="); ser_dec(gui_term_count()); ser_write("\n");
    } else if (!strcmp_probe(mode, "ovlterm")) {
        /* 取证夹具（render-1211，非运行期路径）：两终端部分重叠，第二窗相对
         * 第一窗 +120,+80，供重叠截图复核两窗各自的背景折射 / 边缘高光。 */
        gui_term_open();
        gui_term_open();
        block *t0 = btable_get(gui_term_root(0));
        block *t1 = btable_get(gui_term_root(1));
        if (t0 && t1) {
            t1->x = t0->x + 120; t1->y = t0->y + 80; t1->moved = 1;
        }
        gui_force_next_frame();
        layout_run(); gui_frame();
        if (t0) { ser_write("MW:ovlterm A x="); ser_dec(t0->x);
            ser_write(" y="); ser_dec(t0->y);
            ser_write(" w="); ser_dec(t0->w);
            ser_write(" h="); ser_dec(t0->h); ser_write("\n"); }
        if (t1) { ser_write("MW:ovlterm B x="); ser_dec(t1->x);
            ser_write(" y="); ser_dec(t1->y);
            ser_write(" w="); ser_dec(t1->w);
            ser_write(" h="); ser_dec(t1->h); ser_write("\n"); }
    } else if (!strcmp_probe(mode, "occl")) {
        /* 取证夹具（render-1211，非运行期路径）：第二窗与第一窗完全同矩形
         * （完全重叠），后合成窗被遮挡跳过合成；帧末 surf_report() 打
         * RENDER: occl_win= 串口行。 */
        gui_term_open();
        gui_term_open();
        block *t0 = btable_get(gui_term_root(0));
        block *t1 = btable_get(gui_term_root(1));
        if (t0 && t1) {
            t1->x = t0->x; t1->y = t0->y; t1->moved = 1;
        }
        gui_force_next_frame();
        layout_run(); gui_frame();
        if (t0) { ser_write("MW:occl A x="); ser_dec(t0->x);
            ser_write(" y="); ser_dec(t0->y);
            ser_write(" w="); ser_dec(t0->w);
            ser_write(" h="); ser_dec(t0->h); ser_write("\n"); }
        if (t1) { ser_write("MW:occl B x="); ser_dec(t1->x);
            ser_write(" y="); ser_dec(t1->y);
            ser_write(" w="); ser_dec(t1->w);
            ser_write(" h="); ser_dec(t1->h); ser_write("\n"); }
        surf_report();
    } else if (!strcmp_probe(mode, "draghold")) {
        /* 取证夹具（render-1211，非运行期路径）：按住标题栏拖动一步后保持
         * 按下（不 release），供主机截"位移途中"帧。 */
        gui_term_open();
        block *w = btable_get(gui_term_root(0));
        block *bar = (w && w->first_child) ? btable_get(w->first_child->id) : 0;
        int px = bar ? bar->x + 24 : 20;
        int py = bar ? bar->y + bar->h / 2 : 20;
        gui_inject_press(px, py);
        gui_inject_move(px + 60, py + 40);
        gui_force_next_frame();
        layout_run(); gui_frame();
        if (w) { ser_write("MW:draghold x="); ser_dec(w->x);
            ser_write(" y="); ser_dec(w->y); ser_write("\n"); }
    } else if (!strcmp_probe(mode, "focusnp")) {
        gui_term_open();
        gui_term_type(0, "xx");
        const char *tb = gui_term_line_buf(0);
        gui_notepad_open(0);
        block *nb = btable_get(gui_notepad_root());
        if (nb) { gui_inject_press(nb->x + nb->w / 2, nb->y + nb->h / 2); gui_inject_release(); }
        gui_inject_key('a'); gui_inject_key('b'); gui_inject_key('c');
        int nlen = gui_notepad_len();
        const char *ntext = gui_notepad_text();
        block *tb2 = btable_get(gui_term_root(0));
        if (tb2) { gui_inject_press(tb2->x + 12, tb2->y + tb2->h / 2); gui_inject_release(); }
        const char *ta = gui_term_line_buf(0);
        int iso = (nlen == 3 && strcmp_probe(ntext, "abc") == 0 &&
                   strcmp_probe(tb, ta) == 0);
        ser_write("MW:focusnp tb_before="); ser_write(tb);
        ser_write(" np_len="); ser_dec(nlen);
        ser_write(" np_text="); ser_write(ntext);
        ser_write(" tb_after="); ser_write(ta);
        ser_write(" iso="); ser_dec(iso); ser_write("\n");
    } else if (!strcmp_probe(mode, "npclose")) {
        /* P4-c 关闭移交：开终端 + 记事本，关记事本后焦点跨 kind 回到在跑终端；
         * 注入 xy 应落进终端行缓冲（终端行数/缓冲增长），而非被清钩子吃掉。 */
        gui_term_open();
        gui_term_type(0, "aa");
        const char *tb0 = gui_term_line_buf(0);
        gui_notepad_open(0);
        gui_notepad_close();
        gui_inject_key('x'); gui_inject_key('y');
        const char *tb1 = gui_term_line_buf(0);
        int handoff = strcmp_probe(tb1, "aaxy") == 0;
        ser_write("MW:npclose t_before="); ser_write(tb0);
        ser_write(" t_after="); ser_write(tb1);
        ser_write(" handoff="); ser_dec(handoff); ser_write("\n");
    } else if (!strcmp_probe(mode, "fmclose")) {
        /* P4-c-2 关闭移交：开终端 + 文件管理器，关 FM 后焦点跨 kind 回到在跑终端；
         * 注入 xy 应落进终端行缓冲（缓冲增长），而非被清钩子吃掉。 */
        gui_term_open();
        gui_term_type(0, "aa");
        const char *tb0 = gui_term_line_buf(0);
        gui_filemgr_open("/");
        gui_filemgr_close();
        gui_inject_key('x'); gui_inject_key('y');
        const char *tb1 = gui_term_line_buf(0);
        int handoff = strcmp_probe(tb1, "aaxy") == 0;
        ser_write("MW:fmclose t_before="); ser_write(tb0);
        ser_write(" t_after="); ser_write(tb1);
        ser_write(" handoff="); ser_dec(handoff); ser_write("\n");
    } else if (!strcmp_probe(mode, "tb")) {
        /* C1：终端 + 文件管理器各一实例，任务栏各出一个按钮。 */
        gui_term_open();
        gui_filemgr_open("/");
        tb_poll();
        tb_dump();
    } else if (!strcmp_probe(mode, "tbactive")) {
        /* C1：两个终端实例，聚焦第二个，任务栏活动项高亮口径与窗口一致。 */
        gui_term_open();
        gui_term_open();
        gui_term_focus(1);
        tb_poll();
        tb_dump();
    } else if (!strcmp_probe(mode, "tbbr")) {
        /* P4-c-3：三组件各一实例 → 任务栏各恰一个按钮，无 kind=? */
        gui_term_open();
        gui_filemgr_open("/");
        gui_browser_open(0);
        tb_poll();
        tb_dump();
        int t = 0, f = 0, b = 0, unk = 0;
        for (int i = 0; i < tb_n; i++) {
            if (tb_ent[i].kind == TB_KIND_TERM) t++;
            if (tb_ent[i].kind == TB_KIND_FM) f++;
            if (tb_ent[i].kind == TB_KIND_BR) b++;
            if (tb_ent[i].kind == 0) unk++;
        }
        ser_write("TB:br t="); ser_dec((uint32_t)t);
        ser_write(" f="); ser_dec((uint32_t)f);
        ser_write(" b="); ser_dec((uint32_t)b);
        ser_write(" unknown="); ser_dec((uint32_t)unk);
        ser_write(" result=");
        ser_dec((t == 1 && f == 1 && b == 1 && unk == 0) ? 1 : 0);
        ser_write("\n");
    } else if (!strcmp_probe(mode, "brclose")) {
        /* P4-c-3：关浏览器后焦点跨 kind 移交回终端，注入键落进终端行缓冲。 */
        gui_term_open();
        gui_term_type(0, "aa");
        gui_browser_open(0);
        gui_browser_close();
        gui_inject_key('x'); gui_inject_key('y');
        const char *tb = gui_term_line_buf(0);
        int handoff = strcmp_probe(tb, "aaxy") == 0;
        ser_write("MW:brclose tb_after="); ser_write(tb);
        ser_write(" handoff="); ser_dec(handoff ? 1 : 0); ser_write("\n");
        gui_probe_rlive();   /* 绿态 n=1（只剩终端）；注掉 close 的 unregister 则 n=2 残留 */
    } else if (!strcmp_probe(mode, "tbdedup")) {
        /* P4-c-1 收尾：记事本只应有 1 个任务栏按钮、图片有 1 个且点击可聚焦，
         * 且不得出现 kind=? 的死按钮（tb_kind_from_reg 漏 kind 的症状）。 */
        gui_notepad_open(0);
        gui_images_open(0);
        tb_poll();
        tb_dump();
        int np = 0, im = 0, unk = 0;
        block_id imbtn = 0;
        for (int i = 0; i < tb_n; i++) {
            if (tb_ent[i].kind == TB_KIND_NP) np++;
            if (tb_ent[i].kind == TB_KIND_IM) { im++; imbtn = tb_ent[i].btn; }
            if (tb_ent[i].kind == 0) unk++;
        }
        if (imbtn) tb_btn_click(imbtn, 1, 1);
        const inst_rec_t *a = inst_active();
        int click_im = (a && a->kind == INST_KIND_IM);
        ser_write("TB:dedup np="); ser_dec((uint32_t)np);
        ser_write(" im="); ser_dec((uint32_t)im);
        ser_write(" unknown="); ser_dec((uint32_t)unk);
        ser_write(" click_im="); ser_dec(click_im ? 1 : 0);
        ser_write(" result=");
        ser_dec((np == 1 && im == 1 && unk == 0 && click_im) ? 1 : 0);
        ser_write("\n");
    } else if (!strcmp_probe(mode, "tbclose")) {
        /* C1：关掉终端实例后，其任务栏按钮立即移除。 */
        gui_term_open();
        gui_filemgr_open("/");
        gui_term_close_inst(0);
        tb_poll();
        tb_dump();
    }
    layout_run();
    gui_frame();
}

static void gui_probe_r5term(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:r5term result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();
    gui_term_open();
    layout_run();
    gui_frame();
    ser_write("GUI:r5term opened=1\n");
}

/* A7.1 菜单加速键探针：Alt+字母开菜单并直达；未匹配字母吞键不漂移；菜单打开
 * 时普通字母经钩子吞键、不漏进背后输入框。菜单保留在屏上供截图（下划线可见）。 */
static void gui_probe_menu_accel(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("GUI:menu-accel result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();

    /* Alt+N：菜单未开 -> 打开并直达 Notepad（标签 `&Notepad`，accel 'n'）。 */
    int opened = gui_menu_accel('n');
    layout_run();
    gui_frame();
    int sel_n = menu_sel;
    block *rn = (menu_sel >= 0 && menu_sel < menu_row_n)
                ? btable_get(menu_row_ids[menu_sel]) : 0;
    char an = rn ? (char)txt_accel_char(row_label(rn)) : 0;

    /* 未匹配字母 'z'：吞键，选中不得漂移。 */
    int swallowed_z = gui_menu_accel('z');
    int sel_z = menu_sel;

    /* 菜单打开态下普通字母（无 Alt）经菜单钩子：必须吞键，选中不漂移。 */
    int hook_x = menu_key('x', 0);
    int sel_x = menu_sel;

    ser_write("GUI:menu-accel opened="); ser_dec(opened);
    ser_write(" sel_n="); ser_dec(sel_n);
    ser_write(" accel="); ser_putc(an ? an : '-');
    ser_write(" swallow_z="); ser_dec(swallowed_z);
    ser_write(" sel_z="); ser_dec(sel_z);
    ser_write(" hook_x="); ser_dec(hook_x);
    ser_write(" sel_x="); ser_dec(sel_x);
    ser_write(" result=");
    ser_dec((menu_open && an == 'n' && sel_z == sel_n && sel_x == sel_n) ? 1 : 0);
    ser_write("\n");
}

/* ---- shell 主循环 ------------------------------------------------------- */

/* 生产节拍：PIT 100Hz，每 3 tick 提交一帧（≈33fps）。返回本步是否提交了帧；
 * 同 tick 内的重复提交仍由合成层去重（stat_double_commit）。 */
/* v2.80 hotfix: 上一轮 gui 留下的 chrome 静态句柄/菜单态必须清掉，
 * 否则第二次进桌面会拿着已销毁的 block_id（菜单仍"开着"、时钟块指空）。 */
void gui_chrome_reset(void) {
    menu_root = 0;
    menu_open = 0;
    clock_row = 0;
    clock_text_blk = 0;
    clock_last[0] = 0;
    tb_slot = 0;
    tb_n = 0;
    tb_sig = 0;
    s_idle_frame_tick = 0;
    gui_sak_reset();
}

/* T-2026-12-12-07 压力序列（宏保护，默认不编译）：桌面 idle 里连续驱动
 * 设置窗 开 → 拖角改尺寸 → 滚轮下/上 → 关，循环直到宿主超时断电。
 * 每步打 STS: 行 + 池水位；崩溃由 PANIC 行（含 win/EIP/CR2）+ CRASH:ring 留证。 */
#ifdef SETTINGS_STRESS
static uint32_t s_sts_hold, s_sts_phase, s_sts_round;

static void sts_log(const char *step) {
    ser_write("STS:round="); ser_dec(s_sts_round);
    ser_write(" step="); ser_write(step);
    ser_write(" pool="); ser_dec(surf_pool_bytes());
    ser_write(" af="); ser_dec(surf_alloc_fail());
    ser_write("\n");
}

static void sts_frame_tick(void) {
    if (s_sts_hold) { s_sts_hold--; return; }
    int rx = 0, ry = 0, rw = 0, rh = 0;
    switch (s_sts_phase) {
    case 0:
        if (!gui_settings_active()) gui_settings_open();
        layout_run(); gui_frame();
        sts_log("open");
        s_sts_hold = 20; s_sts_phase = 1;
        break;
    case 1:
        st_layout_rects(-1, &rx, &ry, &rw, &rh);
        gui_inject_press(rx + rw - 2, ry + rh - 2);
        /* 先缩小再滚：内容视口要真的溢出，内核滚动条才出现，
         * on_wheel 才会打到 st_view（否则 ST:path=scroll 走不到）。 */
        gui_inject_move(rx + rw - 160, ry + rh - 140);
        gui_inject_release();
        layout_run(); gui_frame();
        sts_log("shrink");
        s_sts_hold = 8; s_sts_phase = 2;
        break;
    case 2:
        st_layout_rects(-1, &rx, &ry, &rw, &rh);
        gui_inject_wheel(rx + 220 + (rw - 220) / 2, ry + 32 + (rh - 32) / 2, -6);
        layout_run(); gui_frame();
        sts_log("scroll-dn");
        s_sts_hold = 8; s_sts_phase = 3;
        break;
    case 3:
        st_layout_rects(-1, &rx, &ry, &rw, &rh);
        gui_inject_wheel(rx + 220 + (rw - 220) / 2, ry + 32 + (rh - 32) / 2, 6);
        layout_run(); gui_frame();
        sts_log("scroll-up");
        s_sts_hold = 8; s_sts_phase = 4;
        break;
    case 4:
        gui_settings_close();
        layout_run(); gui_frame();
        sts_log("close");
        s_sts_round++;
        s_sts_hold = 30; s_sts_phase = 0;
        break;
    }
}
#endif

/* v2.90：caret 相位翻转时给所有当前显示光标的控件打脏位（仅打脏，不改状态）。 */
void gui_caret_targets_mark(void) {
    if (menu_open && menu_search_text) gui_mark_dirty(menu_search_text);
    bu_login_caret_mark();   /* v2.91: login password field */
    ib_caret_mark();
    np_caret_mark();
    term_caret_mark();
    fm_caret_mark();
}

static int gui_idle_step(void) {
    gui_sak_poll();
    cua_pump();                        /* CLI CUA：取走命令行注入的键鼠命令 */
    agent_poll();                      /* v2.96：内置 computer-use bridge 串口轮询 */
    /* v2.92.4 交互节拍：泵事件之前采样待处理队列。键鼠排队期间帧门控缩到
     * 1 tick（指针/点击/拖拽更快上屏），静止时仍按 3 tick 节流，空闲 CPU
     * 占用与旧版一致，不靠砍主题/功能提帧。 */
    int input_pending = (mouse_queue_depth() > 0) || kb_key_pending();
    gui_pump_input();
    tb_poll();
    clock_refresh(0);
    uint32_t frame_gate = input_pending ? 1u : 3u;
    if (timer_ticks - s_idle_frame_tick < frame_gate)
        return 0;
    s_idle_frame_tick = timer_ticks;
    gui_frame();
#ifdef SETTINGS_REPRO
    rps_frame_tick();
#endif
#ifdef SETTINGS_STRESS
    sts_frame_tick();
#endif
    gui_cvchan_frame_tick();          /* v2.81: 单帧 present 配额按帧重置 */
    gui_canvas_frame_tick();          /* T-2026-12-05-05：演示画布每帧推进 */
    extern void decl_frame_tick(void);
    decl_frame_tick();                 /* P3: 单帧提交配额按帧重置 */
    return 1;
}

static void gui_idle_loop(void) {
    s_idle_frame_tick = timer_ticks - 3;   /* 进入桌面后首帧尽快提交 */
    while (!gui_should_exit()) {
        gui_idle_step();
        task_sleep_ticks(1);         /* 100Hz 节拍，帧由 3-tick 门控节流 */
    }
}

/* CLI CUA（cua.c）：把桌面单拍对外暴露一格，供命令行注入的服务循环复用。
 * 语义与 gui_idle_loop 里那一拍完全一致，不新增任何状态。 */
void gui_cua_step(void) { gui_idle_step(); }

/* v2.83 需求 8 探针：desk_default 形状档 + 智能吸附。
 * 面板贴左边缘（6px，落在 8px 阈值内）时该角必须降为方角；关掉吸附后同一位置
 * 不再贴边。默认（root 直属子块未声明 corner_radius）必须取 desk_default。 */
static void tbar_probe_dec(uint32_t v);


/* v2.83 用户报障探针（T-05/T-06/T-07/T-08）：一次跑完四条，串口打点。
 *  1) 桌面单击只选中、不开窗；双击才开；Enter 也开。
 *  2) 记事本超宽行不再越界：hover 关闭钮后 300 帧，缓冲摘要不变。
 *  3) Ctrl+S 保存：NP:save rc=0 且重开内容一致。
 *  4) 终端 UTF-8：输出中文行按宽字字节保留。 */
static uint32_t np_digest(void) {
    int n = gui_notepad_len();
    const char *t = gui_notepad_text();
    uint32_t h = 0x811C9DC5u;
    for (int i = 0; i < n; i++) { h ^= (uint32_t)(unsigned char)t[i]; h *= 16777619u; }
    return h;
}


/* v2.83 视觉证据探针：`gui v283shot np|term`，开窗后进 idle 循环等宿主截屏，
 * Esc 退出（idle 循环只看 exit_requested）。 */
static uint32_t np_digest(void);
static void gui_probe_v283shot(const char *what) {
    con_set_gui_mode(1);
    con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE);
    gui_begin();
    if (what && what[0] == 'l') {
        /* 模拟「鼠标移出窗口」：hover 目标清空 + 走 input.c 同一条标脏链。 */
        char txt2[200]; int m = 0;
        const char *z2 = "line one\nline two 中文\nline three\n";
        for (int i = 0; z2[i] && m < 190; i++) txt2[m++] = z2[i];
        txt2[m] = 0;
        fs_write_text("/hout.txt", txt2, m);
        gui_notepad_open("/hout.txt");
        layout_run(); gui_frame();
        uint32_t h0 = np_digest();
        ser_write("HOVEROUT:base="); ser_dec(h0);
        ser_write("\n");
        gui_inject_hover(0, 0);
        if (gui_notepad_root()) {
            block *r0 = btable_get(gui_notepad_root());
            if (r0) {
                gui_mark_dirty(r0->id);
                for (block *c = r0->first_child; c; c = c->next_sibling) gui_mark_dirty(c->id);
            }
        }
        layout_run(); gui_frame();
        uint32_t h1 = np_digest();
        ser_write("HOVEROUT:after="); ser_dec(h1);
        ser_write(" same="); ser_dec(h0 == h1 ? 1u : 0u);
        ser_write("\n");
    } else if (what && what[0] == 'v') {
        /* 真鼠标路径：开窗后进 idle，宿主用 HMP mouse_move 把指针移出窗口。 */
        char t3[220]; int m3 = 0;
        const char *z3 = "alpha beta gamma\nsecond line 中文\nthird line\n";
        for (int i = 0; z3[i] && m3 < 210; i++) t3[m3++] = z3[i];
        t3[m3] = 0;
        fs_write_text("/hlive.txt", t3, m3);
        gui_notepad_open("/hlive.txt");
        layout_run(); gui_frame();
        ser_write("HOVERLIVE:base="); ser_dec((uint32_t)np_digest()); ser_write("\n");
    } else if (what && what[0] == 'n') {
        char txt[300]; int n = 0;
        const char *zh = "中文宽字：记事本软换行与双宽步进，abcdefghijklmnopqrstuvwxyz0123456789 超宽行应整块换行不截断。";
        for (int i = 0; zh[i] && n < 290; i++) txt[n++] = zh[i];
        txt[n++] = '\n'; txt[n] = 0;
        fs_write_text("/npcjk.txt", txt, n);
        gui_notepad_open("/npcjk.txt");
        ser_write("SHOT:np open=1\n");
    } else {
        gui_term_open();
        gui_term_run(0, "echo 中文测试 ABC");
        ser_write("SHOT:term open=1\n");
    }
    layout_run();
    gui_frame();
    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}


/* v2.83 R16 P1 验收探针：一次会话开四个窗口并 idle，供宿主截屏
 * （1024×768 / 800×600 各留一张证据图；Esc 退出）。 */
static void gui_probe_quad(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("QUAD:mode fail\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    gui_notepad_open(0);
    gui_filemgr_open(0);
    gui_browser_probe_sample();
    gui_settings_open();
    layout_run();
    gui_frame();
    ser_write("QUAD:open n=4 w="); ser_dec((uint32_t)disp_w());
    ser_write(" h="); ser_dec((uint32_t)disp_h());
    ser_write("\n");
    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

/* v2.83 R15 探针：.lnk 桌面双击打开目标、链深 ≤4、非绝对路径报错。 */
static void gui_probe_lnk(void) {
    gui_begin();
    fs_write_text("/notes.txt", "lnk target body", 15);
    fs_mkdir("/Desktop");
    fs_write_text("/Desktop/t.lnk", "/notes.txt\n", 11);
    fs_write_text("/Desktop/bad.lnk", "relative/path\n", 14);
    build_desktop_icons(gui_root_block()->id);
    layout_run();
    gui_frame();

    int idx = -1;
    for (int i = 0; i < desk_n; i++)
        if (desk_names[i][0] == 't' && desk_names[i][1] == '.') idx = i;
    if (idx >= 0) {
        block *it = btable_get(desk_item_blk[idx]);
        if (it) {
            int cx = it->x + it->w / 2, cy = it->y + it->h / 2;
            gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);
            gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);
        }
    }
    ser_write("LNK:probe dbl_idx="); ser_dec((uint32_t)(idx + 1));
    ser_write(" np="); ser_dec((uint32_t)gui_notepad_active());
    ser_write(" path="); ser_write(gui_notepad_active() ? gui_notepad_path() : "-");
    ser_write("\n");
    gui_notepad_close();

    /* 链：5 层应当 too-deep，3 层应 ok */
    fs_write_text("/lnkend.txt", "end", 3);
    int nn = 5;
    for (int i = 0; i < nn; i++) {
        char lp[16], tg[16];
        int o = 0;
        lp[o++] = '/'; lp[o++] = 'l'; lp[o++] = (char)('0' + i);
        lp[o++] = '.'; lp[o++] = 'l'; lp[o++] = 'n'; lp[o++] = 'k'; lp[o] = 0;
        int t = 0;
        if (i + 1 < nn) {
            tg[t++] = '/'; tg[t++] = 'l'; tg[t++] = (char)('0' + i + 1);
            tg[t++] = '.'; tg[t++] = 'l'; tg[t++] = 'n'; tg[t++] = 'k'; tg[t] = 0;
        } else {
            const char *e2 = "/lnkend.txt";
            while (*e2) tg[t++] = *e2++;
            tg[t] = 0;
        }
        fs_write_text(lp, tg, (uint32_t)t);
    }
    char out2[FS_PATH_MAX]; int dep = 0;
    int rc2 = lnk_resolve("/l0.lnk", out2, sizeof(out2), &dep);
    ser_write("LNK:chain5 rc="); ser_write(lnk_err_name(rc2));
    ser_write(" depth="); ser_dec((uint32_t)dep); ser_write("\n");
    dep = 0;
    rc2 = lnk_resolve("/l2.lnk", out2, sizeof(out2), &dep);
    ser_write("LNK:chain3 rc="); ser_write(lnk_err_name(rc2));
    ser_write(" depth="); ser_dec((uint32_t)dep);
    if (rc2 == LNK_OK) { ser_write(" tgt="); ser_write(out2); }
    ser_write("\n");
    rc2 = lnk_target("/Desktop/bad.lnk", out2, sizeof(out2));
    ser_write("LNK:bad rc="); ser_write(lnk_err_name(rc2)); ser_write("\n");
    ser_write("LNK:done\n");
    gui_end();
}

static void gui_probe_v283bugs(void) {
    gui_begin();

    /* ---- T-06 桌面单击/双击 ---- */
    fs_mkdir("/Desktop");
    fs_write_text("/Desktop/click.txt", "click", 5);
    build_desktop_icons(gui_root_block()->id);
    layout_run();
    gui_frame();
    int opened_click = 0, opened_dbl = 0;
    if (desk_n > 0) {
        block *i0 = btable_get(desk_item_blk[0]);
        if (i0) {
            int cx = i0->x + i0->w / 2, cy = i0->y + i0->h / 2;
            gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);
            opened_click = gui_notepad_active();
            gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);
            gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);
            opened_dbl = gui_notepad_active();
        }
    }
    ser_write("BUG:desk n="); ser_dec((uint32_t)desk_n);
    ser_write(" click_open="); ser_dec((uint32_t)opened_click);
    ser_write(" dbl_open="); ser_dec((uint32_t)opened_dbl);
    ser_write(" sel="); ser_dec(desk_sel < 0 ? 0 : (uint32_t)(desk_sel + 1));
    ser_write("\n");
    gui_notepad_close();

    /* ---- T-07 超宽行栈溢出 + hover 重绘 ---- */
    {
        char big[420];
        int bi = 0;
        for (int i = 0; i < 60; i++) { big[bi++]='A'; big[bi++]='B'; big[bi++]='C'; big[bi++]='&'; big[bi++]='"'; }
        big[bi++] = '\n'; big[bi] = 0;
        fs_write_text("/npg.txt", big, bi);
    }
    gui_notepad_open("/npg.txt");
    uint32_t d0 = np_digest();
    if (gui_notepad_root()) {
        block *r0 = btable_get(gui_notepad_root());
        if (r0) gui_inject_hover(r0->x + r0->w - 20, r0->y + 8);
    }
    for (int i = 0; i < 300; i++) { layout_run(); gui_frame(); }
    uint32_t d1 = np_digest();
    ser_write("BUG:npg same="); ser_dec(d0 == d1 ? 1u : 0u);
    ser_write(" d0="); ser_dec(d0); ser_write(" d1="); ser_dec(d1);
    ser_write(" len="); ser_dec((uint32_t)gui_notepad_len());
    ser_write(" lines="); ser_dec((uint32_t)gui_notepad_lines());
    ser_write("\n");

    /* ---- T-08 Ctrl+S 保存 + 重开比对 ---- */
    gui_inject_key('a'); gui_inject_key('b'); gui_inject_key('c');
    int len_pre = gui_notepad_len();
    gui_inject_key(19);
    gui_notepad_close();
    gui_notepad_open("/npg.txt");
    ser_write("BUG:npsave prelen="); ser_dec((uint32_t)len_pre);
    ser_write(" reopen_len="); ser_dec((uint32_t)gui_notepad_len());
    ser_write(" same="); ser_dec((uint32_t)(len_pre == gui_notepad_len()));
    ser_write("\n");
    gui_notepad_close();

    /* ---- T-05 终端 UTF-8 ---- */
    gui_term_open();
    gui_term_run(0, "echo 中文测试 ABC");
    int tbytes = 0, twide = 0;
    for (int li = 0; li < gui_term_lines(0); li++) {
        const char *ln = gui_term_line(0, li);
        ser_write("TRLT:"); ser_dec((uint32_t)li); ser_write(" ");
        ser_write(ln ? ln : "(null)"); ser_write("\n");
        while (ln && *ln) {
            if ((unsigned char)ln[0] >= 0xE0) { twide++; ln += 3; }
            else { ln++; }
            tbytes++;
        }
    }
    ser_write("BUG:term lines="); ser_dec((uint32_t)gui_term_lines(0));
    ser_write(" wide="); ser_dec((uint32_t)twide);
    ser_write(" cells="); ser_dec((uint32_t)tbytes);
    ser_write("\n");
    gui_term_close_inst(0);

    /* ---- T-04 edit 在 GUI 会话里不再全屏接管 ---- */
    con_set_gui_mode(1);          /* 模拟 GUI 会话：con_gui_owned=1 才走降级分支 */
    gui_term_open();
    gui_term_run(0, "edit /npg.txt");
    int edit_hang = 0;
    if (gui_term_lines(0) > 0) {
        const char *last = gui_term_line(0, gui_term_lines(0) - 1);
        edit_hang = (last && last[0] == 0) ? 1 : 0;
    }
    ser_write("BUG:edit lines="); ser_dec((uint32_t)gui_term_lines(0));
    ser_write(" empty_last="); ser_dec((uint32_t)edit_hang); ser_write("\n");
    gui_term_close_inst(0);
    con_set_gui_mode(0);

    ser_write("BUG:done\n");
    gui_end();
}

/* ---- v2.83 批 guibatch-1204 取证探针（T-05/T-06/T-08，仅打点+留屏截屏） ---- */

/* 有界转储记事本内部模型：长度以 np_len 为准，文本按长度逐字节写出，
 * 不依赖末尾 NUL（避免把无 NUL 终止的编辑缓冲当 C 串越界读）。 */
static void npfix_dump(const char *tag) {
    int n = gui_notepad_len();
    const char *t = gui_notepad_text();
    ser_write("NPF:"); ser_write(tag);
    ser_write(" len="); ser_dec((uint32_t)n);
    ser_write(" lines="); ser_dec((uint32_t)gui_notepad_lines());
    ser_write(" row="); ser_dec((uint32_t)gui_notepad_row());
    ser_write(" col="); ser_dec((uint32_t)gui_notepad_col());
    ser_write(" pos="); ser_dec((uint32_t)gui_notepad_pos());
    ser_write(" dirty="); ser_dec((uint32_t)gui_notepad_dirty());
    ser_write(" active="); ser_dec((uint32_t)gui_notepad_active());
    ser_write(" dlg="); ser_dec((uint32_t)gui_notepad_dialog_open());
    ser_write(" full="); ser_dec((uint32_t)gui_notepad_full());
    ser_write(" digest="); ser_dec(np_digest());
    ser_write(" text=");
    for (int i = 0; i < n; i++) ser_putc((char)(unsigned char)t[i]);
    ser_write("\n");
}

/* T-05：多行文本在行首 / 行中 / 行尾按 Enter 后，全文必须仍在、光标行列正确。 */
static void gui_probe_np05(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("NPF:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    const char *seed = "alpha line\nbeta gamma\ndelta line";
    fs_write_text("/np05.txt", seed, decl_strlen(seed));
    gui_notepad_open("/np05.txt");
    layout_run(); gui_frame();
    npfix_dump("base");
    gui_inject_key(KB_HOME); gui_inject_key(10);
    layout_run(); gui_frame(); npfix_dump("enter-home");
    gui_inject_key(KB_RIGHT); gui_inject_key(KB_RIGHT); gui_inject_key(10);
    layout_run(); gui_frame(); npfix_dump("enter-mid");
    gui_inject_key(KB_END); gui_inject_key(10);
    layout_run(); gui_frame(); npfix_dump("enter-end");
    /* 保存 → 关闭 → 重开：内容必须一致（长度 + 摘要）。 */
    gui_inject_key(19);
    npfix_dump("saved");
    gui_notepad_close();
    gui_notepad_open("/np05.txt");
    npfix_dump("reopen");
    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0); con_force_text(); con_clear();
}

/* T-06：两轮 保存→关闭→重开→再改→再保存→重开；第二轮改动重开后必须可见；
 * 另走变长路径（追加到接近上限），full/保存 rc 不得静默失败。 */
static void gui_probe_np06(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("NPF:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    fs_write_text("/np06.txt", "AAAA", 4);
    gui_notepad_open("/np06.txt");
    gui_inject_key(19);                      /* Ctrl+S 第一轮 */
    npfix_dump("r1-save");
    gui_notepad_close();
    gui_notepad_open("/np06.txt");
    npfix_dump("r1-reopen");

    gui_inject_key(KB_END);                   /* 第二轮：行尾追加 6 个 B */
    for (int i = 0; i < 6; i++) gui_inject_key('B');
    gui_inject_key(19);                      /* Ctrl+S 第二轮（变长） */
    npfix_dump("r2-save");
    gui_notepad_close();
    gui_notepad_open("/np06.txt");
    npfix_dump("r2-reopen");

    /* 变长 / 上限路径：先灌 700 字符（跨 512B 簇），保存重开一致；
     * 再继续灌到 FS_DATA_MAX 边界，np_full 必须置位并有显式打点，不得静默丢字。 */
    fs_write_text("/np06g.txt", "seed", 4);
    gui_notepad_close();
    gui_notepad_open("/np06g.txt");
    gui_inject_key(KB_END);
    for (int i = 0; i < 700; i++) gui_inject_key('x');
    gui_inject_key(19);
    npfix_dump("grow-save");
    gui_notepad_close();
    gui_notepad_open("/np06g.txt");
    npfix_dump("grow-reopen");
    for (int i = 0; i < 4000; i++) gui_inject_key('x');
    npfix_dump("grow-full");

    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0); con_force_text(); con_clear();
}

/* T-06 并入：关闭三态弹窗——dirty 弹保存/不保存/取消；非 dirty 直关；
 * 取消保留窗口；保存落盘后关；不保存丢弃后关。R17 脏位守卫不被绕过。 */
static void gui_probe_np07(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("NPF:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    fs_write_text("/np07.txt", "seed", 4);
    gui_notepad_open("/np07.txt");
    gui_inject_key(KB_END); gui_inject_key('X');
    npfix_dump("dirty-before-close");

    gui_notepad_request_close();          /* dirty → 弹三态 */
    layout_run(); gui_frame();
    npfix_dump("dlg-open");              /* active=1 dirty=1 dlg=1 */

    gui_inject_key(27);                   /* Esc = 取消 */
    layout_run(); gui_frame();
    npfix_dump("after-cancel");          /* active=1 dirty=1 dlg=0 窗口仍在 */

    gui_notepad_request_close();
    layout_run(); gui_frame();
    npfix_dump("dlg-again");
    gui_inject_key(KB_RIGHT); gui_inject_key(10);  /* 不保存 */
    layout_run(); gui_frame();
    npfix_dump("after-nosave");          /* active=0 */

    gui_notepad_open("/np07.txt");
    gui_inject_key(KB_END); gui_inject_key('Y');
    gui_notepad_request_close();
    layout_run(); gui_frame();
    npfix_dump("dlg-save");
    gui_inject_key(10);                   /* 保存（sel=0） */
    layout_run(); gui_frame();
    npfix_dump("after-save-close");       /* active=0 */
    gui_notepad_open("/np07.txt");
    npfix_dump("reopen-after-save");     /* 内容含 Y */

    gui_notepad_request_close();         /* 非 dirty 直关 */
    layout_run(); gui_frame();
    npfix_dump("non-dirty-close");        /* active=0 dlg=0 */

    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0); con_force_text(); con_clear();
}

/* T-32：预览模式取证帧——桌面（角标 + 首次提示）+ 记事本保存被拒。
 * 不写盘：fs_write_text/fs_save 在预览态返回 -6，串口打 NP:save rc=-6，
 * 截屏上状态行应为"预览模式只读"。 */
static void gui_probe_preview_shot(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("PREVIEW:probe mode-fail\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();
    layout_run();
    gui_frame();
    {
        block *nb = btable_get(preview_note_id);
        if (nb) {
            ser_write("PREVIEW:notice rect=");
            ser_dec((unsigned)nb->x); ser_write(",");
            ser_dec((unsigned)nb->y); ser_write(",");
            ser_dec((unsigned)nb->w); ser_write(",");
            ser_dec((unsigned)nb->h);
            ser_write(" vis="); ser_dec(nb->visible ? 1u : 0u);
            ser_write("\n");
        }
    }
    ser_write("PREVIEW:probe desktop\n");

    gui_notepad_open("/preview-note.txt");
    static const char *msg = "hello preview";
    for (int i = 0; msg[i]; i++) gui_inject_key(msg[i]);
    gui_inject_key(19);              /* Ctrl+S：预览态必须被拒 */
    layout_run();
    gui_frame();
    ser_write("PREVIEW:probe np-save\n");

    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}

/* 分态留屏截图：dlg=dirty 弹窗；cancel=取消后窗口仍在；nosave=不保存关闭；
 * save=保存后关闭再开内容在；clean=非 dirty 直关。 */
static void gui_probe_np07_shot(const char *stage) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("NPF:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();

    if (!strcmp_probe(stage, "cancel")) {
        fs_write_text("/np07.txt", "seed", 4);
        gui_notepad_open("/np07.txt");
        gui_inject_key(KB_END); gui_inject_key('X');
        gui_notepad_request_close(); layout_run(); gui_frame();
        gui_inject_key(27); layout_run(); gui_frame();
    } else if (!strcmp_probe(stage, "nosave")) {
        fs_write_text("/np07.txt", "seed", 4);
        gui_notepad_open("/np07.txt");
        gui_inject_key(KB_END); gui_inject_key('X');
        gui_notepad_request_close(); layout_run(); gui_frame();
        gui_inject_key(KB_RIGHT); gui_inject_key(10); layout_run(); gui_frame();
    } else if (!strcmp_probe(stage, "save")) {
        fs_write_text("/np07.txt", "seed", 4);
        gui_notepad_open("/np07.txt");
        gui_inject_key(KB_END); gui_inject_key('Y');
        gui_notepad_request_close(); layout_run(); gui_frame();
        gui_inject_key(10); layout_run(); gui_frame();
        gui_notepad_open("/np07.txt"); layout_run(); gui_frame();
    } else if (!strcmp_probe(stage, "clean")) {
        fs_write_text("/np07.txt", "seed", 4);
        gui_notepad_open("/np07.txt");   /* 与磁盘一致，非 dirty */
        gui_notepad_request_close(); layout_run(); gui_frame();
    } else {  /* dlg：dirty 三态弹窗 */
        fs_write_text("/np07.txt", "seed", 4);
        gui_notepad_open("/np07.txt");
        gui_inject_key(KB_END); gui_inject_key('X');
        gui_notepad_request_close(); layout_run(); gui_frame();
    }
    npfix_dump(stage);

    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0); con_force_text(); con_clear();
}

/* T-08：Start 按钮图标号 + 桌面/条目图标索引转储，留桌面供截屏比对。
 * 种子一个 .png（image 图标 9）与一个 .txt（file 图标 3），校验映射不错位、
 * 不再被 &7 掩码截成 search/menu。 */
static void gui_probe_menu08(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("M08:mode fail\n"); con_set_gui_mode(0); return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    fs_write_text("/Desktop/shot.png", "\x89PNG", 4);
    fs_write_text("/Desktop/notes.txt", "x", 1);
    gui_demo_build();
    layout_run(); gui_frame();
    block *sb = btable_get(start_id);
    ser_write("M08:start icon="); ser_dec(sb ? (uint32_t)sb->icon : 0xFFFFFFFFu);
    ser_write("\n");
    for (int i = 0; i < menu_row_n; i++) {
        block *r = btable_get(menu_row_ids[i]);
        if (!r) continue;
        ser_write("M08:row="); ser_dec((uint32_t)i);
        for (block *c = r->first_child; c; c = c->next_sibling) {
            if (c->kind == BLK_ICON) { ser_write(" icon="); ser_dec((uint32_t)c->icon); }
            if (c->text && *c->text) { ser_write(" text="); ser_write(c->text); }
        }
        ser_write("\n");
    }
    gui_idle_loop();
    gui_end();
    con_set_gui_mode(0); con_force_text(); con_clear();
}

static void gui_probe_rounds(void) {
    ser_write("ROUND:mode="); tbar_probe_dec(gui_desk_shape_mode());
    ser_write(" on="); tbar_probe_dec(gui_desk_snap_on());
    ser_write(" px="); tbar_probe_dec((uint32_t)gui_desk_snap_px()); ser_write("\n");

    gui_begin();
    blk_spec p = spec_panel(LAYER_WORK, 120, 80, 0);
    block_id pid = b_column(gui_root_block()->id, &p);
    block *pb = btable_get(pid);
    gui_set_pos(pb, 6, 40);
    layout_run(); gui_frame();
    ser_write("ROUND:default radius="); tbar_probe_dec(pb->st.corner_radius);
    ser_write(" mode="); tbar_probe_dec(pb->st.corner_mode); ser_write("\n");
    ser_write("ROUND:snap tl="); tbar_probe_dec((uint32_t)(gui_corner_resolve(pb, 0) < 0 ? 1 : 0));
    ser_write(" tr="); tbar_probe_dec((uint32_t)(gui_corner_resolve(pb, 1) < 0 ? 1 : 0));
    ser_write(" bl="); tbar_probe_dec((uint32_t)(gui_corner_resolve(pb, 2) < 0 ? 1 : 0));
    ser_write(" br="); tbar_probe_dec((uint32_t)(gui_corner_resolve(pb, 3) < 0 ? 1 : 0));
    ser_write("\n");

    gui_desk_set_snap(0, 8);
    layout_run(); gui_frame();
    ser_write("ROUND:nosnap tl="); tbar_probe_dec((uint32_t)(gui_corner_resolve(pb, 0) < 0 ? 1 : 0));
    ser_write(" tr="); tbar_probe_dec((uint32_t)(gui_corner_resolve(pb, 1) < 0 ? 1 : 0));
    ser_write("\n");

    gui_desk_set_shape(0);   /* 直角档 */
    layout_run(); gui_frame();
    ser_write("ROUND:square mode="); tbar_probe_dec(gui_desk_shape_mode());
    ser_write(" ctlmode="); tbar_probe_dec(pb->st.corner_mode); ser_write("\n");
    gui_desk_set_shape(2);   /* 智能吸附档 */
    layout_run(); gui_frame();
    ser_write("ROUND:snapmode mode="); tbar_probe_dec(gui_desk_shape_mode());
    ser_write(" on="); tbar_probe_dec(gui_desk_snap_on()); ser_write("\n");
    gui_desk_set_shape(1);   /* 复位圆润 */
    b_remove(pid);
    gui_end();
    ser_write("ROUND:done\n");
}

/* v2.83 需求 7 探针：/Desktop 里放 txt/bmp/ppm/dir/未知 五类，重建桌面并
 * 输出每条目的图标索引（桌面与资源管理器共用 icon_for_entry）。 */
static void gui_probe_deskicons(void) {
    fs_mkdir("/Desktop");
    fs_write_text("/Desktop/a.txt", "x", 1);
    fs_write_text("/Desktop/b.bmp", "x", 1);
    fs_write_text("/Desktop/c.ppm", "x", 1);
    fs_write_text("/Desktop/e.zzz", "x", 1);
    fs_mkdir("/Desktop/dir1");
    gui_begin();
    build_desktop_icons(gui_root_block()->id);   /* T-03 待办：重建桌面才会输出 DESK:item */
    layout_run();
    gui_frame();
    gui_end();
    ser_write("DESKICONS:done\n");
}

/* v2.83 需求 7 探针：文件管理鼠标交互（单击/双击/滚轮/右键）。 */
static void gui_probe_fmmouse(void) {
    fs_mkdir("/Wtest");
    fs_mkdir("/Wtest/sub");
    for (int i = 0; i < 20; i++) {
        char p[32]; int m = 0;
        const char *pre = "/Wtest/f";
        while (pre[m]) { p[m] = pre[m]; m++; }
        if (i < 10) { p[m++] = (char)('0' + i); }
        else { p[m++] = '1'; p[m++] = (char)('0' + (i - 10)); }
        p[m++] = '.'; p[m++] = 't'; p[m++] = 'x'; p[m++] = 't'; p[m] = 0;
        fs_write_text(p, "y", 1);
    }
    gui_begin();
    gui_filemgr_open("/Wtest");
    gui_force_next_frame(); layout_run(); gui_frame();

    const inst_rec_t *a = inst_active();
    block *w = a ? btable_get(a->root) : 0;
    if (!w) { ser_write("FMMOUSE:no-window\n"); gui_end(); return; }
    block *list = 0;
    for (block *c = w->first_child; c; c = c->next_sibling)
        if (c->kind == BLK_COLUMN) list = c;
    if (!list || !list->first_child) { ser_write("FMMOUSE:no-list\n"); gui_end(); return; }
    block *row = list->first_child;

    int cx = row->x + row->w / 2, cy = row->y + row->h / 2;
    gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);
    ser_write("FMMOUSE:click row="); ser_dec((uint32_t)row->z); ser_write("\n");

    gui_inject_press(cx, cy); gui_inject_release_at(cx, cy);   /* 快速二击 */
    gui_force_next_frame(); layout_run(); gui_frame();

    gui_inject_wheel(list->x + list->w / 2, list->y + list->h / 2, 1);
    gui_force_next_frame(); layout_run(); gui_frame();

    gui_inject_rpress(cx, cy);
    gui_force_next_frame(); layout_run(); gui_frame();
    gui_filemgr_close();
    gui_end();
    ser_write("FMMOUSE:done\n");
}

/* v2.83 需求 1/2/3/4 探针：标题栏三钮、透明底、拖动、最小化/全屏与还原。
 * 只用公开注入入口（gui_inject_press/move/release），不改生产路径。 */
static void tbar_probe_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

static void tbar_probe_hex(uint32_t v) {
    for (int i = 20; i >= 0; i -= 4) {
        int d = (int)((v >> i) & 0xF);
        ser_putc((char)(d < 10 ? '0' + d : 'A' + d - 10));
    }
}

static void tbar_click(block *b) {
    if (!b) return;
    int cx = b->x + b->w / 2, cy = b->y + b->h / 2;
    gui_inject_press(cx, cy);
    gui_inject_release_at(cx, cy);
}

static void gui_probe_tbar(void) {
    /* 需求 6：开机后工作层根数必须为 0（不再自建 sample）。 */
    int roots = 0;
    for (block *c = gui_root_block()->first_child; c; c = c->next_sibling)
        if (c->layer == LAYER_WORK) roots++;
    ser_write("TBAR:roots n="); tbar_probe_dec((uint32_t)roots); ser_write("\n");

    gui_begin();
    gui_notepad_open("/notes.txt");
    gui_force_next_frame();
    layout_run(); gui_frame();

    const inst_rec_t *a = inst_active();
    block *w = a ? btable_get(a->root) : 0;
    if (!w) { ser_write("TBAR:probe no-window\n"); gui_end(); return; }
    block *bar = w->first_child ? btable_get(w->first_child->id) : 0;
    if (!bar) { ser_write("TBAR:probe no-bar\n"); gui_end(); return; }

    int cw = w->w - (w->pad_l + w->pad_r);
    ser_write("TBAR:probe root_w="); tbar_probe_dec((uint32_t)w->w);
    ser_write(" cw="); tbar_probe_dec((uint32_t)cw);
    ser_write(" bar_w="); tbar_probe_dec((uint32_t)bar->w);
    ser_write(" same="); tbar_probe_dec(bar->w == cw ? 1u : 0u);
    ser_write("\n");

    /* 钮组是 bar 的第二个子块，三个钮在组内紧凑排列。 */
    block *grp = 0;
    for (block *c = bar->first_child; c; c = c->next_sibling) grp = c;
    block *btn[3] = { 0, 0, 0 };
    int nb = 0;
    if (grp) for (block *c = grp->first_child; c && nb < 3; c = c->next_sibling)
        btn[nb++] = c;

    if (nb >= 3) {
        /* 需求 1：三个钮都声明 NO_FILL_COLOR 且无描边 = 不铺底，只剩字形。 */
        uint32_t bg = btn[2]->st.bg;
        ser_write("TBAR:btn bg="); tbar_probe_hex(bg);
        ser_write(" noborder="); tbar_probe_dec(btn[2]->st.border_w == 0 ? 1u : 0u);
        ser_write(" nofill="); tbar_probe_dec(bg == NO_FILL_COLOR ? 1u : 0u);
        ser_write("\n");
    }
    /* 需求 4：最小化 → 隐藏但实例保留、焦点让出；focus_set 即还原。 */
    if (nb >= 3) {
        tbar_click(btn[0]);
        gui_force_next_frame(); layout_run(); gui_frame();
        ser_write("TBAR:minstate vis="); tbar_probe_dec(w->visible);
        ser_write(" mined="); tbar_probe_dec(w->mined);
        ser_write(" active="); tbar_probe_dec(inst_active() ? 1u : 0u);
        ser_write("\n");
        gui_focus_set(a->inst_id);
        gui_force_next_frame(); layout_run(); gui_frame();
        ser_write("TBAR:minrestore vis="); tbar_probe_dec(w->visible);
        ser_write(" mined="); tbar_probe_dec(w->mined); ser_write("\n");
    }
    /* 需求 4 键盘入口：F10 最小化 / F11 全屏（走 gui_tbar_key）。 */
    if (nb >= 3) {
        gui_tbar_key(KB_F10); gui_force_next_frame(); layout_run(); gui_frame();
        ser_write("TBAR:key10 vis="); tbar_probe_dec(w->visible); ser_write("\n");
        gui_focus_set(a->inst_id);
        gui_force_next_frame(); layout_run(); gui_frame();
        ser_write("TBAR:key10restore vis="); tbar_probe_dec(w->visible); ser_write("\n");
    }
    /* 需求 4：全屏铺满工作区并记住还原几何。 */
    if (nb >= 3) {
        int aw = 0, ah = 0; gui_work_area(&aw, &ah);
        int ow = w->w, oh = w->h;
        tbar_click(btn[1]);
        gui_force_next_frame(); layout_run(); gui_frame();
        /* v2.91 需求9: 全屏/最大化后标题条必须随窗口宽度拉伸。量 root 内容宽 cw
         * 与 bar 实测宽 bar_w：相同即标题条已铺满；不一致即拉伸未生效（遗留缺陷）。 */
        int cw_full = w->w - (w->pad_l + w->pad_r);
        ser_write("TBAR:full w="); tbar_probe_dec((uint32_t)w->w);
        ser_write(" h="); tbar_probe_dec((uint32_t)w->h);
        ser_write(" cw="); tbar_probe_dec((uint32_t)cw_full);
        ser_write(" bar_w="); tbar_probe_dec((uint32_t)bar->w);
        ser_write(" stretch="); tbar_probe_dec(bar->w == cw_full ? 1u : 0u);
        ser_write(" want="); tbar_probe_dec((uint32_t)aw);
        ser_write(","); tbar_probe_dec((uint32_t)ah);
        ser_write(" maxed="); tbar_probe_dec(w->maxed); ser_write("\n");
        tbar_click(btn[1]);
        gui_force_next_frame(); layout_run(); gui_frame();
        ser_write("TBAR:fulloff w="); tbar_probe_dec((uint32_t)w->w);
        ser_write(" h="); tbar_probe_dec((uint32_t)w->h);
        ser_write(" back="); tbar_probe_dec(w->w == ow && w->h == oh ? 1u : 0u);
        ser_write(" maxed="); tbar_probe_dec(w->maxed); ser_write("\n");
    }
    /* 需求 3：拖标题带移动整窗；拖动过程中损伤必须覆盖「旧 ∪ 新」框。 */
    {
        int ox = w->x, oy = w->y, ow = w->w, oh = w->h;
        int gx = bar->x + 24, gy = bar->y + bar->h / 2;
        gui_inject_press(gx, gy);
        gui_inject_move(gx + 40, gy + 30);
        gui_force_next_frame(); layout_run(); gui_frame();
        struct gui_dmg_rect dr[16]; int dn = 0;
        gui_damage_export(&dn, dr, 16);
        int cover_old = 0, cover_new = 0;
        for (int i = 0; i < dn; i++) {
            if (dr[i].x <= ox && dr[i].y <= oy &&
                dr[i].x + dr[i].w >= ox + ow && dr[i].y + dr[i].h >= oy + oh)
                cover_old = 1;
            if (dr[i].x <= w->x && dr[i].y <= w->y &&
                dr[i].x + dr[i].w >= w->x + w->w && dr[i].y + dr[i].h >= w->y + w->h)
                cover_new = 1;
        }
        ser_write("TBAR:drag dx="); tbar_probe_dec((uint32_t)(w->x - ox));
        ser_write(" dy="); tbar_probe_dec((uint32_t)(w->y - oy));
        ser_write(" moved="); tbar_probe_dec(w->moved ? 1u : 0u);
        ser_write(" old="); tbar_probe_dec(cover_old);
        ser_write(" new="); tbar_probe_dec(cover_new);
        ser_write(" rects="); tbar_probe_dec((uint32_t)dn);
        ser_write("\n");
        gui_inject_release_at(gx + 40, gy + 30);
    }
    gui_notepad_close();
    gui_end();
    ser_write("TBAR:probe done\n");
}

/* guibatch-1204 T-07：calm 主题下窗口/标题栏顶部两角角解析档 + 角点像素矩阵。
 * app 主题整窗直角为设计；圆角口径只在 calm 生效，故取证固定切 calm。 */
static void gui_probe_batch_corner(void) {
    con_set_gui_mode(1);
    con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE);
    gui_style_set(1);
    gui_begin();
    gui_notepad_open("/notes.txt");
    layout_run(); gui_frame();

    block *r = btable_get(gui_notepad_root());
    block *bar = 0;
    if (r) for (block *c = r->first_child; c; c = c->next_sibling)
        if (c->kind == BLK_ROW) { bar = c; break; }
    if (!r || !bar) { ser_write("BATCH:corner no-win\n"); gui_end(); return; }

    ser_write("BATCH:corner root "); tbar_probe_dec(r->x); ser_write(",");
    tbar_probe_dec(r->y); ser_write(",");
    tbar_probe_dec(r->w); ser_write(","); tbar_probe_dec(r->h);
    ser_write(" bar "); tbar_probe_dec(bar->x); ser_write(",");
    tbar_probe_dec(bar->y); ser_write(",");
    tbar_probe_dec(bar->w); ser_write(","); tbar_probe_dec(bar->h);
    ser_write(" root_ri tl="); tbar_probe_dec(gui_corner_resolve(r, 0));
    ser_write(" tr="); tbar_probe_dec(gui_corner_resolve(r, 1));
    ser_write(" bar_ri tl="); tbar_probe_dec(gui_corner_resolve(bar, 0));
    ser_write(" tr="); tbar_probe_dec(gui_corner_resolve(bar, 1)); ser_write("\n");

    for (int side = 0; side < 2; side++) {
        ser_write("BATCH:corner "); ser_write(side ? "TR" : "TL");
        for (int dy = 0; dy < 6; dy++) {
            ser_write(" r"); tbar_probe_dec(dy); ser_write(":");
            for (int dx = 0; dx < 6; dx++) {
                int px = side ? r->x + r->w - 1 - dx : r->x + dx;
                int py = r->y + dy;
                tbar_probe_hex(gfx24_getpx(px, py)); ser_putc(' ');
            }
        }
        ser_write("\n");
    }
    gui_idle_loop();
}

/* guibatch-1204 T-10：关闭钮三态（idle/hover/pressed）采样 + 既有 W3 声明复核。
 * 三态在同一帧循环内注入，逐个取内部角点像素；最后留 idle 帧等宿主截屏。 */
static void gui_probe_batch_close(const char *state) {
    con_set_gui_mode(1);
    con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE);
    gui_begin();
    gui_notepad_open("/notes.txt");
    layout_run(); gui_frame();

    const inst_rec_t *a = inst_active();
    block *w = a ? btable_get(a->root) : 0;
    block *bar = w && w->first_child ? btable_get(w->first_child->id) : 0;
    block *grp = 0;
    if (bar) { for (block *c = bar->first_child; c; c = c->next_sibling) grp = c; }
    block *close = 0;
    if (grp) { for (block *c = grp->first_child; c; c = c->next_sibling) close = c; }
    if (!close) { ser_write("BATCH:close no-btn\n"); gui_end(); return; }

    const char *st = state && *state ? state : "idle";
    if (!strcmp_probe(st, "hover"))        gui_inject_hover_block(close->id);
    else if (!strcmp_probe(st, "pressed")) gui_inject_press_block(close->id);
    layout_run();
    gui_mark_dirty(gui_root_block()->id);
    gui_frame();

    int px = close->x + 3, py = close->y + close->h / 2;
    uint32_t c = gfx24_getpx(px, py);
    ser_write("BATCH:close state="); ser_write(st);
    ser_write(" rect "); tbar_probe_dec(close->x); ser_write(",");
    tbar_probe_dec(close->y); ser_write(",");
    tbar_probe_dec(close->w); ser_write(","); tbar_probe_dec(close->h);
    ser_write(" icon="); tbar_probe_dec(close->icon);
    ser_write(" nofill="); tbar_probe_dec(close->st.bg == NO_FILL_COLOR ? 1u : 0u);
    ser_write(" noborder="); tbar_probe_dec(close->st.border_w == 0 ? 1u : 0u);
    ser_write(" px="); tbar_probe_hex(c); ser_write("\n");
    gui_idle_loop();
}

static void gui_probe_zorder_dump(const char *tag);

/* BUG-B 编译期自测入口（宏保护，默认不编译）：不经 shell 注入，桌面 idle 帧里
 * 直接驱动 设置窗 开→等帧→关→重开，循环 SETTINGS_REPRO_ROUNDS 轮。
 * 崩溃由既有异常分发串口留下 #PF/#GP + EIP/CR2；渲染期 panic 先打标记再寄存器。 */
#ifdef SETTINGS_REPRO
#ifndef SETTINGS_REPRO_ROUNDS
#define SETTINGS_REPRO_ROUNDS 3
#endif
static int s_rps_round = 0;
static int s_rps_hold  = 0;
static int s_rps_phase = 0;   /* 0=等待首屏 1=open 2=close 3=reopen */
static int s_rps_done  = 0;

static void rps_log_step(const char *step) {
    block *rt = gui_root_block();
    int n = 0, z0 = -1, z1 = -1, z2 = -1;
    for (block *c = rt ? rt->first_child : 0; c; c = c->next_sibling) {
        if (c->layer < LAYER_WORK || !c->visible) continue;
        if (n == 0) z0 = c->z; else if (n == 1) z1 = c->z; else if (n == 2) z2 = c->z;
        n++;
    }
    ser_write("RPS:r="); ser_dec((uint32_t)s_rps_round);
    ser_write(" step="); ser_write(step);
    ser_write(" z="); ser_dec((uint32_t)z0); ser_write(",");
    ser_dec((uint32_t)z1); ser_write(","); ser_dec((uint32_t)z2);
    ser_write(" render=surf"); ser_dec(surf_surf_win());
    ser_write("/deg"); ser_dec(surf_deg_win());
    ser_write("/af"); ser_dec(surf_alloc_fail());
    ser_write("\n");
}

static void rps_frame_tick(void) {
    if (s_rps_done) return;
    if (s_rps_hold > 0) { s_rps_hold--; return; }
    switch (s_rps_phase) {
    case 0:
        s_rps_hold = 30;            /* 首屏稳定 30 帧再动手 */
        s_rps_phase = 1;
        break;
    case 1:
        s_rps_round++;
        gui_settings_open(); layout_run(); gui_frame();
        rps_log_step("open"); surf_report();
        s_rps_hold = 3; s_rps_phase = 2;
        break;
    case 2:
        gui_settings_close(); layout_run(); gui_frame();
        rps_log_step("close"); surf_report();
        s_rps_hold = 3; s_rps_phase = 3;
        break;
    case 3:
        gui_settings_open(); layout_run(); gui_frame();
        rps_log_step("reopen"); surf_report();
        if (s_rps_round >= SETTINGS_REPRO_ROUNDS) {
            ser_write("RPS:done rounds="); ser_dec((uint32_t)SETTINGS_REPRO_ROUNDS);
            ser_write("\n");
            s_rps_done = 1;
        } else {
            s_rps_hold = 3; s_rps_phase = 1;
        }
        break;
    }
}
#endif

/* BUG-B (T-2026-12-12-07) 临时脚本化复现驱动：设置窗 开→等帧→关→重开，循环 rounds。
 * 每步打 RPS: 行 + RENDER: 计数 + zorder 摘要；崩溃时由异常分发串口留下
 * 异常号/EIP/CR2/CR3。只读探针，不改排序/置 z 逻辑。 */
static void gui_probe_repro_settings(int rounds) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("RPS: result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();

    if (rounds < 1) rounds = 3;
    if (rounds > 10) rounds = 10;

    for (int k = 1; k <= rounds; k++) {
        /* 真实序列：先开记事本作背景窗，再从开始菜单点设置（走菜单动作链，
         * 非直调 gui_settings_open）。 */
        gui_notepad_open(0);
        layout_run(); gui_frame(); gui_frame();

        gui_menu_open();
        layout_run(); gui_frame();
        shell_focus_or_launch(ACT_SETTINGS);
        gui_menu_close();
        layout_run(); gui_frame(); gui_frame();
        ser_write("RPS:open k="); ser_dec((uint32_t)k); ser_write("\n");
        surf_report();
        gui_probe_zorder_dump("rps");

        gui_settings_close();
        gui_menu_close();
        layout_run(); gui_frame();
        ser_write("RPS:close k="); ser_dec((uint32_t)k); ser_write("\n");
        surf_report();

        gui_menu_open();
        shell_focus_or_launch(ACT_SETTINGS);
        gui_menu_close();
        layout_run(); gui_frame(); gui_frame();
        ser_write("RPS:reopen k="); ser_dec((uint32_t)k); ser_write("\n");
        surf_report();
        gui_probe_zorder_dump("rps");
    }
    gui_settings_close();
    gui_menu_close();
    gui_notepad_close();
    layout_run(); gui_frame();
    ser_write("RPS:done rounds="); ser_dec((uint32_t)rounds); ser_write("\n");
    gui_idle_loop();
}

/* BUG-A (T-2026-12-12-06) 只读 z 序转储：列出顶层工作窗，不改排序/不置 z。 */
static void gui_probe_zorder_dump(const char *tag) {
    block *rt = gui_root_block();
    const inst_rec_t *act = inst_active();
    int idx = 0;
    for (block *c = rt ? rt->first_child : 0; c; c = c->next_sibling) {
        if (c->layer < LAYER_WORK || !c->visible) continue;
        uint32_t iid = inst_id_of_root(c->id);
        int actf = (act && act->root == c->id) ? 1 : 0;
        ser_write("ZO:");
        if (tag) { ser_write(" tag="); ser_write(tag); }
        ser_write(" idx="); ser_dec((uint32_t)idx);
        ser_write(" id="); ser_dec((uint32_t)c->id);
        ser_write(" kind="); ser_dec((uint32_t)c->kind);
        ser_write(" act="); ser_dec((uint32_t)actf);
        ser_write(" inst="); ser_dec(iid);
        ser_write(" x="); ser_dec((uint32_t)c->x);
        ser_write(" y="); ser_dec((uint32_t)c->y);
        ser_write(" w="); ser_dec((uint32_t)c->w);
        ser_write(" h="); ser_dec((uint32_t)c->h);
        ser_write(" raised="); ser_dec((uint32_t)c->z);
        ser_write("\n");
        idx++;
    }
}

/* BUG-A 取证：记事本 + 任务管理器，TM 标题栏拖动 40px；拖前/拖后各转储 z 序。 */
static void gui_probe_zorder_drag(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("ZO: result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();

    gui_taskmgr_open(0);
    layout_run(); gui_frame();
    gui_notepad_open(0);
    layout_run(); gui_frame();

    int np[4] = {0, 0, 0, 0}; np_probe_root(np);
    int tm[4] = {0, 0, 0, 0}; tm_probe_rects(&tm[0], &tm[1], &tm[2], &tm[3]);

    gui_probe_zorder_dump("before");

    /* 按下 TM 标题栏 -> 拖 40px -> 松手（真实 on_press/move/release 路径）。 */
    int px = tm[0] + 24, py = tm[1] + 8;
    gui_inject_press(px, py);
    gui_inject_move(px + 40, py);
    gui_inject_release();
    layout_run(); gui_frame();

    gui_probe_zorder_dump("after");
    ser_write("ZO: np_rect="); ser_dec((uint32_t)np[0]); ser_write(",");
    ser_dec((uint32_t)np[1]); ser_write(","); ser_dec((uint32_t)np[2]);
    ser_write(","); ser_dec((uint32_t)np[3]);
    ser_write(" tm_rect="); ser_dec((uint32_t)tm[0]); ser_write(",");
    ser_dec((uint32_t)tm[1]); ser_write(","); ser_dec((uint32_t)tm[2]);
    ser_write(","); ser_dec((uint32_t)tm[3]); ser_write("\n");

    gui_idle_loop();
}

/* 2026-12-10 穿层回归（用户口径：image 在底层，点上面的 setting 却聚焦 image）。
 * 手工先开图片窗再开设置窗，把 active 压回图片（inst_set_active 不抬窗），
 * 然后在两窗相交区真实注入一次按下/抬起，断言：
 *   hit 属于设置窗（上层）、active 变成设置窗。 */
static void gui_probe_stackclick(void) {
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        ser_write("STK: result=0 reason=mode\n");
        con_set_gui_mode(0);
        return;
    }
    gui_begin();
    gui_root_block()->w = disp_w(); gui_root_block()->h = disp_h();
    gui_demo_build();

    gui_images_open(0);
    layout_run(); gui_frame();
    const inst_rec_t *ia = inst_active();
    uint32_t im_inst = ia ? ia->inst_id : 0;
    int im_kind = ia ? (int)ia->kind : 0;

    gui_settings_open();
    layout_run(); gui_frame();
    const inst_rec_t *sa = inst_active();
    int st_kind = sa ? (int)sa->kind : 0;

    int sx = 0, sy = 0, sw = 0, sh = 0;
    st_probe_rects(-1, &sx, &sy, &sw, &sh);

    /* 设置根块 = root 里矩形与 st_probe_rects 吻合的那块；另一个可见工作窗是图片。 */
    block *stb = 0, *imb = 0;
    block *rt = gui_root_block();
    for (block *c = rt->first_child; c; c = c->next_sibling) {
        if (c->layer != LAYER_WORK || !c->visible) continue;
        if (c->x == sx && c->y == sy) stb = c; else imb = c;
    }
    if (!stb || !imb) {
        ser_write("STK: result=0 reason=win-not-found\n");
        layout_run(); gui_frame(); gui_idle_loop();
        return;
    }
    int x0 = sx > imb->x ? sx : imb->x;
    int y0 = sy > imb->y ? sy : imb->y;
    int x1 = (sx + sw) < (imb->x + imb->w) ? (sx + sw) : (imb->x + imb->w);
    int y1 = (sy + sh) < (imb->y + imb->h) ? (sy + sh) : (imb->y + imb->h);
    int px = (x0 + x1) / 2, py = (y0 + y1) / 2;

    ser_write("STK:before st z="); ser_dec((uint32_t)stb->z);
    ser_write(" im z="); ser_dec((uint32_t)imb->z);
    ser_write(" point="); ser_dec((uint32_t)px); ser_write(","); ser_dec((uint32_t)py);
    ser_write(" st_rect="); ser_dec((uint32_t)sx); ser_write(",");
    ser_dec((uint32_t)sy); ser_write(","); ser_dec((uint32_t)sw); ser_write(",");
    ser_dec((uint32_t)sh); ser_write(" im_rect="); ser_dec((uint32_t)imb->x);
    ser_write(","); ser_dec((uint32_t)imb->y); ser_write(",");
    ser_dec((uint32_t)imb->w); ser_write(","); ser_dec((uint32_t)imb->h);
    ser_write("\n");

    /* 把 active 压回图片窗（不抬 z）：模拟"图片是当前活跃窗，设置在它上面刚开"。 */
    if (im_inst) inst_set_active(im_inst);

    block_id hit = gui_hit_test(px, py);
    int hit_is_st = 0;
    if (hit) {
        block *h = btable_get(hit);
        block *w = h;
        while (w && w->parent && w->parent->kind != BLK_ROOT) w = w->parent;
        hit_is_st = (w == stb);
    }
    gui_inject_press(px, py);
    gui_inject_release();
    const inst_rec_t *na = inst_active();
    int after_kind = na ? (int)na->kind : 0;

    ser_write("STK:hit="); ser_dec((uint32_t)hit);
    ser_write(" hit_is_settings="); ser_dec((uint32_t)(hit_is_st ? 1 : 0));
    ser_write(" active_kind="); ser_dec((uint32_t)after_kind);
    ser_write(" (im="); ser_dec((uint32_t)im_kind);
    ser_write(" st="); ser_dec((uint32_t)st_kind); ser_write(")");
    /* 判据用窗口根块 id 比对，不用 kind：设置与图片 kind 不同但都非 0，
     * 只比 kind 容易在"两边都没切"时假通过。 */
    int active_is_st = (na && na->root == stb->id) ? 1 : 0;
    ser_write(" active_root=st="); ser_dec((uint32_t)active_is_st);
    ser_write(" result=");
    ser_dec((hit_is_st && active_is_st && after_kind != im_kind) ? 1 : 0);
    ser_write("\n");

    gui_mark_dirty(gui_root_block()->id);
    layout_run(); gui_frame();
    gui_idle_loop();
}

/* I2: headless Settings panel probe -- registers with the instance table and
 * unregisters on close, so the serial log proves both directions. */
static void gui_probe_settings(void) {
    gui_begin();
    gui_settings_open();
    gui_frame();
    gui_settings_close();
    gui_end();
}

/* T-2026-12-06-17 判据：点一次黄点（左起第一颗）后
 *   - 串口只允许 1 行 "TBAR:min click"、0 行 "TBAR:min off"；
 *   - 同一帧与下一帧都要 vis=0 mined=1（H2：被 apply_spec 从 spec 复活则下一帧 vis=1）；
 *   - 再点一次 → 回到原 rect，窗口内容完好。 */
static void np_min_probe_run(void) {
    int r0[4]; np_probe_root(r0);
    /* 三键：最右圆右缘距窗边 8，圆 16、隙 4 → 最左圆心 = 右缘 - 8 - 8 - 40 */
    int cx = r0[0] + r0[2] - 8 - 8 - 40;
    int cy = r0[1] + 4 + 12;
    int v = 0, m = 0;
    np_probe_vis(&v, &m);
    ser_write("GUI:min before rect "); ser_dec(r0[0]); ser_write(","); ser_dec(r0[1]);
    ser_write(","); ser_dec(r0[2]); ser_write(","); ser_dec(r0[3]);
    ser_write(" vis="); ser_dec(v); ser_write(" mined="); ser_dec(m);
    ser_write(" dot="); ser_dec(cx); ser_write(","); ser_dec(cy); ser_write("\n");

    gui_inject_press(cx, cy); gui_inject_release();
    gui_presence_sweep();
    gui_frame();
    np_probe_vis(&v, &m);
    int a[4]; np_probe_root(a);
    ser_write("GUI:min f1 vis="); ser_dec(v); ser_write(" mined="); ser_dec(m);
    ser_write(" rect "); ser_dec(a[0]); ser_write(","); ser_dec(a[1]);
    ser_write(","); ser_dec(a[2]); ser_write(","); ser_dec(a[3]); ser_write("\n");

    gui_force_next_frame();
    gui_presence_sweep();
    gui_frame();
    gui_force_next_frame();
    gui_frame();
    np_probe_vis(&v, &m);
    int b[4]; np_probe_root(b);
    ser_write("GUI:min f2 vis="); ser_dec(v); ser_write(" mined="); ser_dec(m);
    ser_write(" rect "); ser_dec(b[0]); ser_write(","); ser_dec(b[1]);
    ser_write(","); ser_dec(b[2]); ser_write(","); ser_dec(b[3]); ser_write("\n");

    if (np_min_hold) { ser_write("GUI:min held vis=0\n"); gui_frame(); return; }
    gui_inject_press(cx, cy); gui_inject_release();
    gui_presence_sweep(); gui_frame();
    np_probe_vis(&v, &m);
    int c[4]; np_probe_root(c);
    ser_write("GUI:min restore vis="); ser_dec(v); ser_write(" mined="); ser_dec(m);
    ser_write(" rect "); ser_dec(c[0]); ser_write(","); ser_dec(c[1]);
    ser_write(","); ser_dec(c[2]); ser_write(","); ser_dec(c[3]);
    ser_write(" same=");
    ser_dec((c[0] == r0[0] && c[1] == r0[1] && c[2] == r0[2] && c[3] == r0[3]) ? 1 : 0);
    ser_write("\n");
    gui_force_next_frame();
    gui_frame();
}

/* T-2026-12-06-15 判据：连续 N 次「改内容 → 请求关闭 → 点 Save」。
 * 每轮断言：弹窗块不在块表（attached=0）、记事本已关（np_open=0）。
 * 旧实现会叠出孤儿弹窗（重复 request_close 各自建一个，后一个覆盖 dlg_root），
 * 这里会把残留弹窗矩形打出来。 */
static void np_save_loop_run(void) {
    int pass = 0, fail = 0, last_open = 0, last_att = 0;
    int dr[4] = {0, 0, 0, 0};
    for (int i = 0; i < np_loop; i++) {
        if (!np_probe_open()) { gui_notepad_open(0); layout_run(); gui_frame(); }
        int r[4]; np_probe_root(r);
        if (r[2] > 0) {
            gui_inject_press(r[0] + r[2] / 2, r[1] + r[3] / 2);
            gui_inject_key('x');
            gui_inject_release();
        }
        gui_frame();
        gui_notepad_request_close();
        if (np_double) gui_notepad_request_close();   /* 连发：旧实现会叠出孤儿弹窗 */
        gui_presence_sweep(); gui_presence_sweep();
        gui_frame();
        int sr[4]; np_dlg_save_rect(sr);
        if (sr[2] > 0) {
            gui_inject_press(sr[0] + sr[2] / 2, sr[1] + sr[3] / 2);
            gui_inject_release();
        }
        gui_presence_sweep(); gui_presence_sweep();
        gui_frame();
        np_dlg_probe(&last_open, &last_att, dr);
        int np_orphan = 0;   /* 桌面根直属 300x120 弹窗块（dlg_root 之外的孤儿） */
        for (block *c = gui_root_block()->first_child; c; c = c->next_sibling)
            if (c->kind == BLK_COLUMN && c->w == 300 && c->h == 120 && c->visible) np_orphan++;
        int still = np_probe_open();
        ser_write("GUI:np-save i="); ser_dec(i);
        ser_write(" save_rect="); ser_dec(sr[0]); ser_write(","); ser_dec(sr[1]);
        ser_write(","); ser_dec(sr[2]); ser_write(","); ser_dec(sr[3]);
        ser_write(" dlg_open="); ser_dec(last_open);
        ser_write(" attached="); ser_dec(last_att);
        ser_write(" np_open="); ser_dec(still);
        ser_write(" np_orphan="); ser_dec(np_orphan);
        ser_write("\n");
        if (!last_att && !still) pass++; else fail++;
        if (still) { gui_notepad_close(); gui_presence_sweep(); gui_presence_sweep(); }
    }
    ser_write("GUI:np-save result "); ser_dec(pass); ser_write("/"); ser_dec(np_loop);
    ser_write(" fail="); ser_dec(fail);
    ser_write(" dlg_last="); ser_dec(dr[0]); ser_write(","); ser_dec(dr[1]);
    ser_write(","); ser_dec(dr[2]); ser_write(","); ser_dec(dr[3]);
    ser_write("\n");
    if (np_probe_open()) gui_notepad_close();
    gui_frame();
}


/* 2026-12-09 UI-G2：资源管理器取证巡场。全部走真实手势注入（不直接改状态），
 * 串口逐步断言；供 1024/1280 两组全屏截图前的行为自证。 */
static void fm_probe_tour(void) {
    int x = 0, y = 0, w = 0, h = 0;
    /* 夹具：一个子目录 + 一个文本文件，保证"进目录/双击开文件"可判定 */
    fs_mkdir("/Wdemo");
    fs_mkdir("/Wdemo/sub");
    fs_entry_t *e = fs_create_file("/Wdemo/hello.txt");
    if (e) {
        e->data[0] = 'h'; e->data[1] = 'i'; e->data[2] = 0;
        e->size = 2;
        fs_save(e);
    }
    gui_filemgr_open("/Wdemo");
    gui_fm_probe_set(0, 0, 0, 1);
    gui_frame();

    /* 双击第一格（sub 目录）→ 进入 */
    gui_fm_probe_rect(0, 1, &x, &y, &w, &h);
    int cx = x + 8 + 48, cy = y + 8 + 48;
    gui_inject_press(cx, cy); gui_inject_release();
    gui_inject_press(cx, cy); gui_inject_release();
    gui_frame();
    ser_write("GUI:fm-tour step=enter cwd="); ser_write(gui_fm_cwd_inst(0)); ser_write("\n");

    /* Backspace 上一级 */
    gui_inject_key(8);
    gui_frame();
    ser_write("GUI:fm-tour step=back cwd="); ser_write(gui_fm_cwd_inst(0)); ser_write("\n");

    /* 双击第二格（hello.txt）→ 记事本；Esc 关记事本 */
    gui_fm_probe_rect(0, 1, &x, &y, &w, &h);
    cx = x + 8 + (96 + 8) + 48;
    gui_inject_press(cx, cy); gui_inject_release();
    gui_inject_press(cx, cy); gui_inject_release();
    gui_frame();
    ser_write("GUI:fm-tour step=openfile focused=");
    { const inst_rec_t *a = inst_active();
      ser_write(a && a->kind == INST_KIND_NP ? "notepad" :
                a && a->kind == INST_KIND_FM ? "files" : "other"); }
    ser_write("\n");
    gui_inject_key(27);
    gui_frame();

    /* 工具栏切列表视图（真实点击按钮） */
    gui_fm_probe_rect(0, 2, &x, &y, &w, &h);
    int vx2 = w - 8 - 160 - 8 - 40;      /* 第二个视图钮左沿 */
    gui_inject_press(x + vx2 + 20, y + 24);
    gui_inject_release();
    gui_frame();
    ser_write("GUI:fm-tour step=list view=");
    ser_write(gui_fm_probe_view(0) == 1 ? "list" : "icon"); ser_write("\n");

    /* 点表头"大小"列 → 按大小排序 */
    gui_fm_probe_rect(0, 1, &x, &y, &w, &h);
    int col1 = 8 + (w - 16) * 42 / 100;
    gui_inject_press(x + col1 + 8, y + 16);
    gui_inject_release();
    gui_frame();
    ser_write("GUI:fm-tour step=sort key=");
    ser_write(gui_fm_probe_sortkey(0) == 1 ? "size" :
              gui_fm_probe_sortkey(0) == 2 ? "time" : "name");
    ser_write(" asc="); ser_dec(gui_fm_probe_asc(0)); ser_write("\n");

    /* 滚轮（内容区中心） */
    gui_inject_wheel(x + w / 2, y + h / 2, 2);
    gui_frame();
    ser_write("GUI:fm-tour step=wheel\n");
}

/* 固定列表取证（由主帧构建流调用；仅证据脚本路径）。 */
static void pins_apply(const char *mode) {
    if (strcmp_probe(mode, "seed") == 0) {
        int seed[] = { ACT_NOTEPAD, ACT_FILES, ACT_BROWSER, ACT_SETTINGS };
        pin_n = 0;
        for (int i = 0; i < 4; i++) pin_list[pin_n++] = seed[i];
        pins_save(); tb_rebuild();
    } else if (strcmp_probe(mode, "clear") == 0) {
        pin_n = 0; pins_save(); tb_rebuild();
    }
    ser_write("GUI:pins n="); ser_dec(pin_n); ser_write(" ro="); ser_dec(pin_ro);
    ser_write(" list=");
    for (int i = 0; i < pin_n; i++) {
        ser_dec(pin_list[i]);
        ser_write(i == pin_n - 1 ? "\n" : " ");
    }
    if (!pin_n) ser_write("\n");
}

/* 内置应用图标 32px 拼图帧（由主帧构建流调用；仅证据脚本路径）。 */
static void gui_probe_app_icons(void) {
    blk_spec fr = spec_panel(LAYER_WORK, disp_w(), disp_h(), 0);
    block_id F = b_free(0, &fr);
    for (unsigned i = 0; i < SHELL_APP_N; i++) {
        const shell_app_t *a = &shell_apps[i];
        int col = i % 5, row = i / 5;
        int px = 24 + col * 150, py = 56 + row * 160;
        blk_spec tile = spec_panel(LAYER_WORK, 130, 130, 1);
        tile.anchor = ANC_L | ANC_T; tile.px_x = px; tile.px_y = py;
        b_rect(F, &tile);
        blk_spec ic = spec_panel(LAYER_WORK, 32, 32, 0);
        ic.anchor = ANC_L | ANC_T; ic.px_x = px + 49; ic.px_y = py + 24;
        ic.tint_role = 3;
        b_icon(F, &ic, a->icon);
        blk_spec t = spec_panel(LAYER_WORK, 120, 16, 0);
        t.anchor = ANC_L | ANC_T; t.px_x = px + 5; t.px_y = py + 72;
        b_text(F, &t, app_label(a));
    }
}

void gui_shell_cmd(const char *arg) {
    /* v2.92：探针主题覆盖只在本条 gui 命令内有效，防跨命令串档。 */
    gui_probe_skin_override = -1;
    gui_probe_light_override = -1;
    if (arg && *arg) {
        if (!strcmp_probe(arg, "idem"))  { gui_probe_idempotent(); return; }
        if (!strcmp_probe(arg, "b12"))    { gui_probe_b12(); return; }
        if (!strcmp_probe(arg, "leak")) { gui_probe_leak(); return; }
        if (!strcmp_probe(arg, "geom"))  { gui_probe_geom(); return; }
        if (!strcmp_probe(arg, "bounds")) { gui_probe_bounds(); return; }
        if (!strcmp_probe(arg, "loose"))  { gui_probe_loose(); return; }
        if (!strcmp_probe(arg, "hsel"))   { gui_probe_hsel(); return; }
        if (!strcmp_probe(arg, "dirty")) { gui_probe_dirty(); return; }
        if (!strcmp_probe(arg, "drag"))  { gui_probe_drag(); return; }
        if (!strcmp_probe(arg, "cur-probe")) { gui_probe_cursor_walk(); return; }
        if (!strcmp_probe(arg, "deny"))  { gui_probe_deny(); return; }
        if (!strcmp_probe(arg, "hit"))   { gui_probe_hit(); return; }
        if (!strcmp_probe(arg, "rate"))  { gui_probe_rate(); return; }
        if (!strcmp_probe(arg, "idle"))  { gui_probe_idle(); return; }
        if (!strcmp_probe(arg, "idle3")) { gui_probe_idle3(); return; }
        if (!strcmp_probe(arg, "glab"))  { gui_probe_glab(); return; }
        if (!strcmp_probe(arg, "glscope")) { gui_probe_glscope(); return; }
        if (!strcmp_probe(arg, "glwhite")) { gui_probe_glwhite(); return; }
        if (!strcmp_probe(arg, "home"))  { gui_probe_home(); return; }
        if (!strcmp_probe(arg, "setpanel")) { gui_probe_settings(); return; }
        if (!strcmp_probe(arg, "stackclick")) { gui_probe_stackclick(); return; }
        if (!strcmp_probe(arg, "zorder")) { gui_probe_zorder_dump(0); return; }
        if (!strcmp_probe(arg, "zorder-drag")) { gui_probe_zorder_drag(); return; }
        if (!strcmp_probe(arg, "repro-settings")) {
            int rounds = 3;
            const char *p = arg;
            while (*p && *p != ' ') p++;
            if (*p) { p++; while (*p == ' ') p++; rounds = 0;
                      while (*p >= '0' && *p <= '9') { rounds = rounds * 10 + (*p++ - '0'); } }
            gui_probe_repro_settings(rounds);
            return;
        }
        {
            char swa[32]; const char *sra = 0;
            split_word(arg, swa, sizeof(swa), &sra);
            if (!strcmp_probe(swa, "setpanel-accent")) {
                int ix = 0;
                if (sra) { while (*sra == ' ') sra++;
                           while (*sra >= '0' && *sra <= '9') { ix = ix * 10 + (*sra++ - '0'); } }
                gui_probe_settings_accent(ix);
                return;
            }
            if (!strcmp_probe(swa, "setpanel-mouse")) {
                int sp = 1, st = 0;
                if (sra) {
                    char pw[8], sw2[8]; const char *rest = 0, *rest2 = 0;
                    split_word(sra, pw, sizeof(pw), &rest);
                    sp = 0;
                    for (const char *p = pw; *p; p++) sp = sp * 10 + (*p - '0');
                    if (rest) { while (*rest == ' ') rest++;
                                split_word(rest, sw2, sizeof(sw2), &rest2);
                                st = sw2[0] == '1' ? 1 : 0; }
                }
                gui_probe_settings_mouse(sp, st);
                return;
            }
            if (!strcmp_probe(swa, "setpanel-ui")) {
                gui_probe_settings_ui();
                return;
            }
            if (!strcmp_probe(swa, "setpanel-b")) {
                int grp = 0, opt = 1;
                if (sra) {
                    char gw[8], ow[8]; const char *r1 = 0, *r2 = 0;
                    split_word(sra, gw, sizeof(gw), &r1);
                    grp = 0;
                    for (const char *p = gw; *p; p++) grp = grp * 10 + (*p - '0');
                    if (r1) { while (*r1 == ' ') r1++;
                              split_word(r1, ow, sizeof(ow), &r2);
                              opt = 0;
                              for (const char *p = ow; *p; p++) opt = opt * 10 + (*p - '0'); }
                }
                gui_probe_settings_b(grp, opt);
                return;
            }
            if (!strcmp_probe(swa, "setpanel-page")) {
                int pg = 0, exp = 0;
                if (sra) {
                    char pw[8], ew[8]; const char *r1 = 0, *r2 = 0;
                    split_word(sra, pw, sizeof(pw), &r1);
                    pg = 0;
                    for (const char *p = pw; *p; p++) pg = pg * 10 + (*p - '0');
                    if (r1) { while (*r1 == ' ') r1++;
                              split_word(r1, ew, sizeof(ew), &r2);
                              exp = ew[0] == '1' ? 1 : 0; }
                }
                gui_probe_settings_page(pg, exp);
                return;
            }
            if (!strcmp_probe(swa, "setpanel-search")) {
                gui_probe_settings_search(sra ? sra : "");
                return;
            }
            if (!strcmp_probe(swa, "setpanel-scroll")) {
                gui_probe_settings_scroll();
                return;
            }
        }
        if (!strcmp_probe(arg, "tbar")) { gui_probe_tbar(); return; }
        if (!strcmp_probe(arg, "deskicons")) { gui_probe_deskicons(); return; }
        if (!strcmp_probe(arg, "fmmouse")) { gui_probe_fmmouse(); return; }
        if (!strcmp_probe(arg, "rounds")) { gui_probe_rounds(); return; }
        if (!strcmp_probe(arg, "v283bugs")) { gui_probe_v283bugs(); return; }
        if (!strcmp_probe(arg, "np05"))  { gui_probe_np05(); return; }
        if (!strcmp_probe(arg, "np06"))  { gui_probe_np06(); return; }
        if (!strcmp_probe(arg, "np07"))  { gui_probe_np07(); return; }
        {
            char sw[16]; const char *sr = 0;
            split_word(arg, sw, sizeof(sw), &sr);
            if (!strcmp_probe(sw, "np07s")) { gui_probe_np07_shot(sr ? sr : "dlg"); return; }
        }
        if (!strcmp_probe(arg, "menu08")) { gui_probe_menu08(); return; }
        if (!strcmp_probe(arg, "previewshot")) { gui_probe_preview_shot(); return; }
        if (!strcmp_probe(arg, "lnkprobe")) { gui_probe_lnk(); return; }
        if (!strcmp_probe(arg, "quad")) { gui_probe_quad(); return; }
        {
            char sw[16]; const char *sr = 0;
            split_word(arg, sw, sizeof(sw), &sr);
            if (!strcmp_probe(sw, "v283shot")) { gui_probe_v283shot(sr ? sr : "np"); return; }
        }
        if (!strcmp_probe(arg, "menu"))  { gui_probe_menu(); return; }
        if (!strcmp_probe(arg, "menuclick")) { gui_probe_menuclick(); return; }
        if (!strcmp_probe(arg, "menu-itest")) { gui_probe_menu_itest(); return; }
        if (!strcmp_probe(arg, "batch-menu")) { gui_probe_batch_menu(); return; }
        if (!strcmp_probe(arg, "batch-corner")) { gui_probe_batch_corner(); return; }
        {
            char bc[16]; const char *bc2 = 0;
            split_word(arg, bc, sizeof(bc), &bc2);
            if (!strcmp_probe(bc, "batch-close")) {
                gui_probe_batch_close(bc2 ? bc2 : "idle"); return;
            }
        }
        if (!strcmp_probe(arg, "presence")) { gui_probe_presence(); return; }
        {
            char fw[16]; const char *fr = 0;
            split_word(arg, fw, sizeof(fw), &fr);
            if (!strcmp_probe(fw, "framelog")) {
                int on = fr && !strcmp_probe(fr, "on");
                gui_frame_log(on);
                ser_write("FRAME:log "); ser_write(on ? "on" : "off");
                ser_write("\n");
                return;
            }
        }
        {
            char pbw[16]; const char *pbr = 0;
            split_word(arg, pbw, sizeof(pbw), &pbr);
            if (!strcmp_probe(pbw, "perfbench")) { gui_probe_perfbench(pbr); return; }
        }
        if (!strcmp_probe(arg, "renderstat")) { surf_report(); glass_report(); return; }
        {
            char gw[16]; const char *gr = 0;
            split_word(arg, gw, sizeof(gw), &gr);
            if (!strcmp_probe(gw, "glass")) {
                glass_set(gr && !strcmp_probe(gr, "on"));
                glass_report();
                return;
            }
            if (!strcmp_probe(gw, "surf")) {
                surf_set(gr && !strcmp_probe(gr, "on"));
                surf_report();
                return;
            }
        }
        if (!strcmp_probe(arg, "diff"))   { gui_probe_diff(); return; }        if (!strcmp_probe(arg, "theme"))  { gui_probe_theme(); return; }
        if (!strcmp_probe(arg, "reset"))  { gui_probe_reset(); return; }
        if (!strcmp_probe(arg, "gesture")) { gui_probe_gesture(); return; }
        if (!strcmp_probe(arg, "resize"))  { gui_probe_resize(); return; }
        if (!strcmp_probe(arg, "note"))    { gui_probe_note(); return; }
        if (!strcmp_probe(arg, "scroll-term"))  { gui_probe_term_scroll(1); return; }
        if (!strcmp_probe(arg, "scroll-term-bottom")) { gui_probe_term_scroll(0); return; }
        if (!strcmp_probe(arg, "scroll-note"))  { gui_probe_note_scroll(); return; }
        if (!strcmp_probe(arg, "cv"))      { gui_probe_cv(); return; }
        if (!strcmp_probe(arg, "fm"))      { gui_probe_fm(); return; }
        {
            char ibw[16]; const char *irest = 0;
            split_word(arg, ibw, sizeof(ibw), &irest);
            if (!strcmp_probe(ibw, "img")) { gui_probe_img(irest); return; }
        }
        if (!strcmp_probe(arg, "br"))      { gui_probe_br(); return; }
        {
            char bw[16]; const char *br2 = 0;
            split_word(arg, bw, sizeof(bw), &br2);
            if (!strcmp_probe(bw, "brcase")) { gui_probe_brcase(br2 ? br2 : "edit"); return; }
        }
        if (!strcmp_probe(arg, "cvchan"))  { gui_cvchan_probe(); return; }
        if (!strcmp_probe(arg, "sak"))     { gui_sak_probe(); return; }
        if (!strcmp_probe(arg, "decl"))    { decl_self_test(); return; }
        if (!strcmp_probe(arg, "registry")) { registry_selftest(); return; }
        if (!strcmp_probe(arg, "rlive")) { gui_probe_rlive(); return; }
        if (!strcmp_probe(arg, "rtest"))  { gui_probe_rtest(); return; }
        if (!strcmp_probe(arg, "imtest")) { gui_probe_imtest(); return; }
        if (!strcmp_probe(arg, "blkdbg")) {
            for (int i = 0; i < 16; i++) decl_dump_pid(i);
            return;
        }
        if (!strcmp_probe(arg, "free"))    { gui_probe_free(); return; }
        if (!strcmp_probe(arg, "cvdirty")) { gui_probe_cvdirty(); return; }
        if (!strcmp_probe(arg, "interact")){ gui_probe_interact(); return; }
        if (!strcmp_probe(arg, "g1204drag"))  { gui_probe_g1204_drag(); return; }
        if (!strcmp_probe(arg, "g1204rs8"))   { gui_probe_g1204_resize8(); return; }
        if (!strcmp_probe(arg, "g1204np"))    { gui_probe_g1204_np(); return; }
        if (!strcmp_probe(arg, "g1204term"))  { gui_probe_g1204_term(); return; }
        if (!strcmp_probe(arg, "g1204ghost"))      { gui_probe_g1204_ghost_shrink(); return; }
        if (!strcmp_probe(arg, "g1204ghost-shrink")){ gui_probe_g1204_ghost_shrink(); return; }
        if (!strcmp_probe(arg, "g1204ghost-grow"))  { gui_probe_g1204_ghost_grow(); return; }
        if (!strcmp_probe(arg, "term"))    { gui_probe_term(); return; }
        {
            char mw[16]; const char *mr = 0;
            split_word(arg, mw, sizeof(mw), &mr);
            if (!strcmp_probe(mw, "mw")) { gui_probe_mw(mr ? mr : "term"); return; }
        }
        {
            char ow[16]; const char *om = 0;
            split_word(arg, ow, sizeof(ow), &om);
            if (!strcmp_probe(ow, "offscreen")) { gui_probe_offscreen(om ? om : "before"); return; }
        }
        if (!strcmp_probe(arg, "r5desk"))  { gui_probe_r5desk(); return; }
        if (!strcmp_probe(arg, "r5dbl"))   { gui_probe_r5dbl(); return; }
        if (!strcmp_probe(arg, "r5term"))  { gui_probe_r5term(); return; }
        if (!strcmp_probe(arg, "menu-accel")) { gui_probe_menu_accel(); return; }
        if (!strcmp_probe(arg, "clickup"))    { gui_probe_clickup(); return; }
        if (!strcmp_probe(arg, "cde"))        { gui_probe_cde(); return; }
        if (!strcmp_probe(arg, "icon-audit")){ gui_probe_icon_audit(); return; }
        if (!strcmp_probe(arg, "scaled"))    { gui_probe_scaled(); return; }
        {
            char aw[16]; const char *ar = 0;
            split_word(arg, aw, sizeof(aw), &ar);
            if (!strcmp_probe(aw, "audit")) { gui_probe_audit(ar ? ar : "none"); return; }
        }
        /* v2.88 开机动画 / 登录界面探针（无参 gui 走真实流程，不在此） */
        {
            char bw[24]; const char *br = 0;
            split_word(arg, bw, sizeof(bw), &br);
            if (!strcmp_probe(bw, "boot-anim")) { gui_probe_bootanim(br ? br : "run"); return; }
            if (!strcmp_probe(bw, "login"))     { gui_probe_login(br ? br : "run"); return; }
        }
        /* cap2 能力扩展探针族：`gui cap2-<case>`（cap2probe.c 分派三包） */
        {
            int n = 0;
            while (arg[n] && n < 5) n++;
            if (n == 5 && arg[0]=='c' && arg[1]=='a' && arg[2]=='p' &&
                arg[3]=='2' && arg[4]=='-') {
                cap2_probe_cmd(arg + 5);
                return;
            }
        }
        {
            char w2[24]; const char *r2 = 0;
            split_word(arg, w2, sizeof(w2), &r2);
            if (!strcmp_probe(w2, "style")) { gui_probe_style(r2 ? r2 : "app"); return; }            if (!strcmp_probe(w2, "perf"))  { gui_perf_set(r2 ? r2 : ""); return; }
            if (!strcmp_probe(w2, "debug")) {
                char w3[16]; const char *r3 = 0;
                split_word(r2 ? r2 : "", w3, sizeof(w3), &r3);
                if (!strcmp_probe(w3, "dragfull")) {
                    extern void gui_dbg_set_dragfull(int on);
                    gui_dbg_set_dragfull(!strcmp_probe(r3 ? r3 : "", "on"));
                }
                return;
            }
        }
    }

    /* 截图专用状态：shot-menu / shot-light / shot-hc / shot-reset /
     * shot-crop（D7 超框裁剪）/ shot-drag（11b 拖拽残影）；
     * 组件态：shot-notepad / shot-canvas / shot-files / shot-images。 */
    int shot_menu = 0, shot_reset = 0, shot_crop = 0, shot_drag = 0;
    int shot_controls = 0;
    int e1_btn = 0, e1_outline = 0;
    const char *e1_state = 0;
    int e1_residue = 0;
    const char *e1_res_state = 0;
    int e3_input = 0;
    const char *e3_input_state = 0;
    int e2_z = 0;
    const char *e2_z_state = 0;
    int free_dash = 0, free_side = 0, free_float = 0, free_overflow = 0;
    int free_interact = 0;
    int deskev = 0;
    int shot_hov = 0, shot_sel = 0;   /* P1-1：截图态——悬停 / 选中桌面条目 */
    int shot_icons = 0, shot_icons_bad = 0, shot_icons_hover = 0;   /* v3：按钮图片资源截图 */
    int shot_decl_img = 0;   /* v3：声明语法 img=/icon= 按钮截图 */
    int shot_appicons = 0;   /* 内置应用图标 32px 拼图帧 */
    const char *pins_mode = 0;  /* pins seed|clear|dump 取证 */
    char probe_search[24]; probe_search[0] = 0;  /* 探针预置搜索词 */
    int probe_nav = 0;        /* 菜单键盘导航串口取证 */
    int shot_hov_gap = 0;              /* P1-1 小修：悬停条目留白（命中容器本身） */
    int shot_style = -1;   /* -1 保持档位；0 app；1 calm */
    int shot_skin = -1;    /* v2.92 探针：0 原本 / 1 小清新 / 2 上游（不落盘） */
    /* 2026-12-09 UI-G2：资源管理器探针参数 */
    int fm_p_view = -1, fm_p_sort = -1, fm_p_asc = -1, fm_p_sidebar = -1;
    int fm_p_menu = 0, fm_p_info = 0, fm_p_tour = 0, fm_p_rects = 0;
    enum gui_token shot_tok = TOK_DARK;
    enum { APP_NONE, APP_NOTEPAD, APP_CANVAS, APP_FILEMGR, APP_IMAGES, APP_BROWSER, APP_SETTINGS, APP_TM, APP_PREVIEW, APP_CALC, APP_INSTWIZ };
#define APP_BLKGEN 99   /* 追加：blkgen 内置页；不改动既有枚举成员 */
    int app_open = APP_NONE;
    char app_path[160]; app_path[0] = 0;
    const char *rest = 0;
    int set_page = -1, set_expand = 0;   /* shot-settings <页> <展开>：持久桌面内切页 */
    const char *sr_mode = 0;   /* P3b 滚动残影探针：bottom|up，空=未启用 */
    int anim_mode = 0, anim_hold_f = 0;   /* v2.87：内容动画演示/取证（1=逐帧跑完，2=停帧供 screendump） */
    int e1_probe = 0, e1_font = -1, e1_icon = -1;   /* v2.92.3 E1 运行期切档前后帧探针 */
    char word[24];
    split_word(arg, word, sizeof(word), &rest);
    if (!strcmp_probe(word, "e1shot")) {
        /* `gui e1shot <font> <icon>`：先以当前档建桌面并打印 before，停 8s 供
         * 宿主截屏后运行时切档重建，再打印 after 并进 idle 供第二张截屏。 */
        e1_probe = 1; probe_no_sample = 1;
        if (rest) {
            const char *p = rest;
            while (*p == ' ') p++;
            if (*p >= '0' && *p <= '2') e1_font = *p++ - '0';
            while (*p == ' ') p++;
            if (*p >= '0' && *p <= '2') e1_icon = *p - '0';
        }
        if (e1_font < 0) e1_font = 2;
        if (e1_icon < 0) e1_icon = 2;
    }
    else if (!strcmp_probe(word, "scroll-residue")) sr_mode = rest ? rest : "bottom";
    if (!strcmp_probe(word, "shot-menu"))  { shot_menu = 1; probe_menu_raise = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-menu-geo")) { shot_menu = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-controls")) { shot_controls = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-controls-card")) { shot_controls = 1; probe_no_sample = 1; probe_card_only = 1; }
    else if (!strcmp_probe(word, "shot-e1-btn")) { e1_btn = 1; probe_no_sample = 1; e1_state = rest ? rest : "idle"; }
    else if (!strcmp_probe(word, "shot-e1-outline")) { e1_outline = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-e1-residue")) { e1_residue = 1; probe_no_sample = 1; e1_res_state = rest ? rest : "idle"; }
    else if (!strcmp_probe(word, "shot-e3-input")) { e3_input = 1; probe_no_sample = 1; e3_input_state = rest ? rest : "idle"; }
    else if (!strcmp_probe(word, "shot-e2-z")) { e2_z = 1; probe_no_sample = 1; e2_z_state = rest ? rest : "stack"; }
    else if (!strcmp_probe(word, "shot-flush-inset"))  { probe_flush_inset = 1;  probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-flush-hpair"))  { probe_flush_hpair = 1;  probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-flush-vgroup")) { probe_flush_vgroup = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-flush-bleed")) { probe_flush_bleed = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-empty")) { probe_no_sample = 1; }
    else if (!strcmp_probe(word, "sample")) { probe_with_sample = 1; }
    else if (!strcmp_probe(word, "shot-light")) shot_tok = TOK_LIGHT;
    else if (!strcmp_probe(word, "shot-hc"))    shot_tok = TOK_HIGH_CONTRAST;
    else if (!strcmp_probe(word, "shot-reset")) shot_reset = 1;
    else if (!strcmp_probe(word, "shot-crop"))  shot_crop = 1;
    else if (!strcmp_probe(word, "shot-drag"))  shot_drag = 1;
    else if (!strcmp_probe(word, "shot-free-dash"))  free_dash = 1;
    else if (!strcmp_probe(word, "shot-free-sidebar")) free_side = 1;
    else if (!strcmp_probe(word, "shot-free-float")) free_float = 1;
    else if (!strcmp_probe(word, "shot-free-overflow")) free_overflow = 1;
    else if (!strcmp_probe(word, "shot-free-interact")) free_interact = 1;
    else if (!strcmp_probe(word, "deskev")) deskev = 1;
    else if (!strcmp_probe(word, "shot-hov"))  shot_hov = 1;
    else if (!strcmp_probe(word, "shot-hov-gap")) shot_hov_gap = 1;
    else if (!strcmp_probe(word, "shot-sel"))  shot_sel = 1;
    else if (!strcmp_probe(word, "shot-icons"))      { shot_icons = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-icons-bad")) { shot_icons_bad = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-icons-hover")) { shot_icons_hover = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-decl-img"))  { shot_decl_img = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "appicons")) { shot_appicons = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "pins")) { pins_mode = rest ? rest : "dump"; }
    else if (!strcmp_probe(word, "menu-pins")) { shot_menu = 1; pins_mode = "seed"; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "tb-run")) { pins_mode = "seed"; app_open = APP_NOTEPAD; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-style-calm")) shot_style = 1;
    else if (!strcmp_probe(word, "shot-style-app"))  shot_style = 0;
    else if (!strcmp_probe(word, "shot-notepad")) { app_open = APP_NOTEPAD; app_path[0] = 0; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "shot-canvas"))  { app_open = APP_CANVAS; }
    else if (!strcmp_probe(word, "shot-files"))   { app_open = APP_FILEMGR; app_path[0] = 0; }
    else if (!strcmp_probe(word, "fm2"))         { app_open = APP_FILEMGR; fm_p_view = 0; }
    else if (!strcmp_probe(word, "fm2-list"))    { app_open = APP_FILEMGR; fm_p_view = 1; }
    else if (!strcmp_probe(word, "fm2-sort"))    { app_open = APP_FILEMGR; fm_p_view = 1; fm_p_sort = 1; fm_p_asc = 0; }
    else if (!strcmp_probe(word, "fm2-menu"))    { app_open = APP_FILEMGR; fm_p_view = 1; fm_p_menu = 1; }
    else if (!strcmp_probe(word, "fm2-props"))   { app_open = APP_FILEMGR; fm_p_view = 1; fm_p_info = 1; }
    else if (!strcmp_probe(word, "fm2-collapse")){ app_open = APP_FILEMGR; fm_p_view = 0; fm_p_sidebar = 1; }
    else if (!strcmp_probe(word, "fm2-empty"))   { app_open = APP_FILEMGR; fm_p_view = 0;
                                                   fs_mkdir("/Wempty"); xcopy_local(app_path, sizeof(app_path), "/Wempty"); }
    else if (!strcmp_probe(word, "fm2-tour"))    { app_open = APP_FILEMGR; fm_p_tour = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "fm2-rects"))   { app_open = APP_FILEMGR; fm_p_rects = 1; }
    else if (!strcmp_probe(word, "shot-images"))  { app_open = APP_IMAGES; app_path[0] = 0; }
    else if (!strcmp_probe(word, "shot-browser")) { app_open = APP_BROWSER; app_path[0] = 0; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "anim-settings")) {
        /* v2.87 内容动画：设置页卡片逐张淡入。`run` 逐帧打印 alpha 跑完；
         * `<n>` 步进到第 n 帧后停帧（不再 gui_frame），供宿主 HMP screendump。 */
        app_open = APP_SETTINGS; probe_no_sample = 1;
        if (rest && !strcmp_probe(rest, "run")) anim_mode = 1;
        else {
            anim_mode = 2;
            if (rest) { const char *q = rest; while (*q >= '0' && *q <= '9') { anim_hold_f = anim_hold_f * 10 + (*q - '0'); q++; } }
            if (anim_hold_f < 1) anim_hold_f = 4;
        }
    }
    else if (!strcmp_probe(word, "shot-settings")) {
        app_open = APP_SETTINGS; probe_no_sample = 1;
        if (rest) {
            const char *p = rest;
            if (*p >= '0' && *p <= '9') set_page = *p - '0';
            while (*p && *p != ' ') p++;
            if (*p == ' ') p++;
            if (*p >= '0' && *p <= '9') set_expand = *p - '0';
        }
    }
    else if (!strcmp_probe(word, "shot-term"))     { shot_term = 1; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "np-save-loop")) { np_loop = 30; app_open = APP_NOTEPAD; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "np-save-loop2")) { np_loop = 30; np_double = 1; app_open = APP_NOTEPAD; probe_no_sample = 1; }
    else if (!strcmp_probe(word, "np-min")) { np_min_probe = 1; app_open = APP_NOTEPAD; probe_no_sample = 1; if (rest && style_contains(rest, "hold")) np_min_hold = 1; }
    else if (!strcmp_probe(word, "br-grow")) {
        /* `gui br-grow`：开浏览器样本页 → 拖右下角拉高 → 打 root/content/status 几何 */
        app_open = APP_BROWSER; probe_no_sample = 1; br_grow_probe = 1;
    }
    else if (!strcmp_probe(word, "im-shrink")) {
        /* `gui im-shrink`：开 images → 拖右下角把窗口压到自然高以下 → 打视口/状态行几何 */
        app_open = APP_IMAGES; probe_no_sample = 1; im_shrink_probe = 1;
    }
    else if (!strcmp_probe(word, "np-dlg")) {
        /* `gui np-dlg`：开记事本 → 写脏数据 → 自动弹 Save changes?（几何取证） */
        np_dlg_shot = 1; app_open = APP_NOTEPAD; probe_no_sample = 1;
    }
    else if (!strcmp_probe(word, "notepad")) { app_open = APP_NOTEPAD; if (rest) xcopy_local(app_path, sizeof(app_path), rest); }
    else if (!strcmp_probe(word, "canvas"))   { app_open = APP_CANVAS; }
    else if (!strcmp_probe(word, "files"))    { app_open = APP_FILEMGR; if (rest) xcopy_local(app_path, sizeof(app_path), rest); }
    else if (!strcmp_probe(word, "images"))    { app_open = APP_IMAGES; if (rest) xcopy_local(app_path, sizeof(app_path), rest); }
    else if (!strcmp_probe(word, "browser"))   { app_open = APP_BROWSER; if (rest) xcopy_local(app_path, sizeof(app_path), rest); }
    else if (!strcmp_probe(word, "taskmgr") || !strcmp_probe(word, "tm")) { app_open = APP_TM; }
    else if (!strcmp_probe(word, "installwiz")) { app_open = APP_INSTWIZ; }
    else if (!strcmp_probe(word, "preview") || !strcmp_probe(word, "ql")) { app_open = APP_PREVIEW; if (rest) xcopy_local(app_path, sizeof(app_path), rest); }
    else if (!strcmp_probe(word, "calc")) { app_open = APP_CALC; }
    else if (!strcmp_probe(word, "shot-blkgen")) { app_open = APP_BLKGEN; }

    /* `gui shot-style-app blkgen` / `gui shot-style-calm blkgen`: 第二词
     * 选中 blkgen 内置页（全保真路径）。 */
    if (rest && !strcmp_probe(rest, "blkgen")) app_open = APP_BLKGEN;

    /* 第二参数档/主题：`gui shot-notepad calm dark` 这类后置词。 */
    if (rest) {
        if (style_contains(rest, "calm")) shot_style = 1;
        else if (style_contains(rest, "app")) shot_style = 0;
        /* v2.92 主题风格探针：gui shot-xxx ... fresh|upstream|classic */
        if (style_contains(rest, "fresh"))         { shot_skin = 1; gui_probe_skin_override = 1; }
        else if (style_contains(rest, "upstream")) { shot_skin = 2; gui_probe_skin_override = 2; }
        else if (style_contains(rest, "classic"))  { shot_skin = 0; gui_probe_skin_override = 0; }
        else if (style_contains(rest, "highcontrast")) { shot_skin = 3; gui_probe_skin_override = 3; }
        if (style_contains(rest, "light")) { shot_tok = TOK_LIGHT; gui_probe_light_override = 1; }
        else if (style_contains(rest, "dark")) { shot_tok = TOK_DARK; gui_probe_light_override = 0; }
        else if (style_contains(rest, "hc")) shot_tok = TOK_HIGH_CONTRAST;
        if (style_contains(rest, "high")) probe_tb_high = 1;
        if (style_contains(rest, "grow")) probe_grow = 1;
        /* 诊断（T-2026-12-06-05）：请求了 grow 却没打开 settings 时，历史实现里探针
         * 静默不打任何几何，下游只能报"串口没有 GUI:stgeom"，无法区分
         * "没进 grow 档"与"GUI_SERIAL_FILE 没接"。这里显式留一行 skip。 */
        if (probe_grow && app_open != APP_SETTINGS)
            ser_write("GUI:stgeom skip reason=app-not-settings\n");
        if (style_contains(rest, "tall")) probe_menu_tall = 1;
        /* `gui shot-menu-geo search=n nav`：预置搜索词 + 键盘导航取证 */
        {
            const char *sp = rest;
            while (*sp && !(sp[0]=='s'&&sp[1]=='e'&&sp[2]=='a'&&sp[3]=='r'&&
                            sp[4]=='c'&&sp[5]=='h'&&sp[6]=='=')) sp++;
            if (*sp) { sp += 7; int n = 0;
                while (*sp && *sp != ' ' && n < 23) probe_search[n++] = *sp++;
                probe_search[n] = 0; }
            if (style_contains(rest, "nav")) probe_nav = 1;
        }
    }

    /* v2.80 hotfix: 进桌面先清空控制台文本并冻结控制台侧绘制/选中，
     * 否则底下的 shell 内容会在鼠标/时钟等路径上被重绘进帧缓冲。 */
    con_clear();
    con_set_gui_mode(1);
    int r = con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE);
    if (r != 0) {
        con_set_gui_mode(0);
        /* v2.92.7: surface the concrete backend/Mode failure reason instead
         * of a generic line.  On real VMware this distinguishes "PCI device
         * missing" from "VRAM/FIFO too small" / "LFB map failed". */
        const char *why = vbe24_last_diag();
        if (!why) why = "unknown";
        con_write("gui: 进入图形块桌面失败: ");
        con_write(why);
        con_write("\n");
        ser_write("IB:desktop-fail mode=vbe24 why=");
        ser_write(why);
        ser_write("\n");
        return;
    }
    /* T-33: desktop reachable on this boot medium. */
    ser_write("IB:desktop-up mode=vbe24\n");
    int free_sample = free_dash || free_side || free_float || free_overflow ||
                      free_interact || deskev || shot_icons || shot_icons_bad ||
                      shot_icons_hover || shot_decl_img;
    int blkgen_on = (app_open == APP_BLKGEN);
    if (blkgen_on) free_sample = 1;   /* blkgen 页不挂 demo 样本（纯追加，不改既有条件） */
    int flush_probe = probe_flush_inset || probe_flush_hpair ||
                      probe_flush_vgroup || probe_flush_bleed;
    gui_begin();
    /* v2.88：仅无参 gui/desktop 走「开机动画 → 登录界面 → 桌面」。带参探针全部在
     * 上方 `if (arg && *arg)` 块内已分派返回，不会经过这里；CUA 桌面入口独立。
     * 登录界面按 Esc 返回 0 → 与桌面 Esc 同一条干净退出路径回文本控制台。 */
    int boot_login_flow = 0;
    if (!arg || !*arg) {
        boot_login_flow = 1;
        if (!gui_boot_login_flow()) {
            const char *why = gui_boot_flow_reason();
            gui_end();
            con_set_gui_mode(0);
            con_force_text();
            con_clear();
            /* v2.92.7: 登录流程退出的具体原因上屏幕 + 串口，不再静默回 shell。 */
            con_write("gui: 登录流程退出: ");
            con_write(why ? why : "unknown");
            con_write("\n");
            ser_write("IB:boot-flow-fail why=");
            ser_write(why ? why : "unknown");
            ser_write("\n");
            return;
        }
    }
    /* install-firstboot-1211：向导优先会话（full + 未安装）不铺 demo 桌面壳
     * （任务栏/侧栏/样本图标），向导是唯一前台窗口；preview 与已安装盘仍走完整桌面。 */
    int wizard_first = !boot_mode_is_preview() && instwiz_not_installed()
                       && ata_drive_count() > 0;
    if (!free_sample && !flush_probe && !wizard_first) gui_demo_build();
    /* v2.88 修（A1 残影）：wizard-first 不铺 demo 桌面壳，但 v2.88 起进桌面之前
     * 开机动画/登录界面刚在帧缓冲上画过；它们的块树释放后不会擦屏，向导窗口
     * 外只剩旧像素（实测 install-boot stepA 截图见开机进度条 + 登录卡片残影）。
     * 补一张与桌面同色的全出血底色（仅 LAYER_BG，不建任务栏/图标），把旧像素盖掉。 */
    if (wizard_first) {
        block *wroot = gui_root_block();
        wroot->w = disp_w(); wroot->h = disp_h();
        wroot->pad_l = 64; wroot->pad_r = 64; wroot->pad_t = 64; wroot->pad_b = 64;
        blk_spec wbg = spec_panel(LAYER_BG, disp_w(), disp_h(), 0);
        block_id wbg_id = b_rect(wroot->id, &wbg);
        if (wbg_id) {
            btable_get(wbg_id)->bleed = 1;
            /* create_block 只置 dirty_layout；随后 gui_instwiz_open 里的 layout_run
             * 会把它清掉，gui_frame 快照就跳过这张底 → 残影仍在。显式标漆脏保住它。 */
            gui_mark_dirty(wbg_id);
        }
    }
    /* ui-shell-1211：任务栏固定项套用 + 应用图标取证入口（与向导优先互不干扰，
     * 向导会话下固定项套用无害、图标取证探针不会与向导同时开启）。 */
    if (pins_mode) pins_apply(pins_mode);
    if (shot_appicons) gui_probe_app_icons();
    if (shot_reset) { gui_reset(); if (!free_sample && !flush_probe) gui_demo_build(); }
    if (shot_tok != TOK_DARK) gui_theme_set(shot_tok);
    if (shot_skin >= 0) gui_theme_set(gui_flavor_token(shot_skin, shot_tok == TOK_LIGHT));
    if (shot_style >= 0) gui_style_set(shot_style);
    if (shot_menu) {
        if (probe_search[0]) xcopy_local(menu_search, sizeof(menu_search), probe_search);
        gui_menu_open();
        if (probe_menu_tall) gui_frame();
        menu_report_rects();
        if (probe_nav) {
            ser_write("MENU:nav rows="); ser_dec(menu_row_n); ser_write("\n");
            for (int i = 0; i < menu_row_n; i++) {
                if (!row_is_active(i)) continue;
                block *r = btable_get(menu_row_ids[i]);
                ser_write("MENU:row "); ser_dec(i);
                ser_write(" sel="); ser_dec(i == menu_sel);
                ser_write(" label="); ser_write(row_label(r) ? row_label(r) : "?");
                ser_write("\n");
            }
            menu_key(KB_DOWN, 0);   /* 方向键下移一格，取证焦点迁移 */
            ser_write("MENU:nav after-down sel="); ser_dec(menu_sel); ser_write("\n");
        }
    }
    if (shot_controls) { shot_controls_build(); gui_frame(); }
    if (e1_btn)       { shot_e1_btn_build(e1_state); gui_frame(); }
    if (e1_outline)   { shot_e1_outline_build(); gui_frame(); }
    if (e1_residue)   { shot_e1_residue_build(e1_res_state); gui_frame(); }
    if (e3_input)     { shot_e3_input_build(e3_input_state); gui_frame(); }
    if (e2_z)         { shot_e2_z_build(e2_z_state); gui_frame(); }
    if (probe_flush_inset)  { shot_flush_inset_build();  gui_frame(); }
    if (probe_flush_hpair)  { shot_flush_hpair_build();  gui_frame(); }
    if (probe_flush_vgroup) { shot_flush_vgroup_build(); gui_frame(); }
    if (probe_flush_bleed)  { shot_flush_bleed_build();  gui_frame(); }
    if (shot_crop) shot_crop_build();
    if (shot_drag) shot_drag_build();
    if (free_dash)  shot_free_dash_build();
    if (free_side)  shot_free_side_build();
    if (free_float) shot_free_float_build();
    if (free_overflow) shot_free_overflow_build();
    if (free_interact) shot_free_interact_build();
    if (app_open == APP_NOTEPAD) gui_notepad_open(app_path[0] ? app_path : 0);
    if (np_dlg_shot) gui_notepad_probe_dlg();
    if (np_min_probe) np_min_probe_run();
    if (np_loop > 0) np_save_loop_run();
    if (app_open == APP_CANVAS)  gui_canvas_demo();
    if (app_open == APP_FILEMGR) gui_filemgr_open(app_path[0] ? app_path : 0);
    if (app_open == APP_FILEMGR && fm_p_rects) {
        /* 矩形探针：root/toolbar/sidebar/content/preview/status 几何落串口，
         * 复核内容块高/工具栏宽是否被布局分到（对应 1 行 / 工具栏右段未入图）。 */
        static const char *rn[6] = {"root", "content", "toolbar", "sidebar", "status", "preview"};
        for (int q = 0; q < 6; q++) {
            int rx = 0, ry = 0, rw = 0, rh = 0;
            if (gui_fm_probe_rect(0, q, &rx, &ry, &rw, &rh)) {
                ser_write("FM:rect "); ser_write(rn[q]);
                ser_write(" x="); ser_dec((uint32_t)rx);
                ser_write(" y="); ser_dec((uint32_t)ry);
                ser_write(" w="); ser_dec((uint32_t)rw);
                ser_write(" h="); ser_dec((uint32_t)rh);
                ser_write("\n");
            }
        }
        gui_frame();
    }
    if (app_open == APP_FILEMGR && fm_p_tour) { fm_probe_tour(); gui_frame(); }
    else if (app_open == APP_FILEMGR && (fm_p_view >= 0 || fm_p_sidebar >= 0 ||
                                         fm_p_menu || fm_p_info)) {
        if (fm_p_sidebar >= 0) gui_fm_probe_sidebar(0, fm_p_sidebar);
        if (fm_p_view >= 0) gui_fm_probe_set(0, fm_p_view, fm_p_sort, fm_p_asc);
        if (fm_p_info) { gui_fm_select(0, 0); gui_fm_probe_info(0); }
        if (fm_p_menu) gui_fm_probe_menu(0);
        gui_frame();
    }
    if (app_open == APP_IMAGES) {
        gui_images_open(app_path[0] ? app_path : 0);
        if (im_shrink_probe) {
            int rx, ry, rw, rh, vx, vy, vw, vh, sx, sy, sw, sh;
            im_probe_rects(0, &rx, &ry, &rw, &rh);
            gui_inject_press(rx + rw - 2, ry + rh - 2);
            gui_inject_move(rx + rw - 2, ry + rh - 2 - 120);   /* 高度 -120（低于自然 480） */
            gui_inject_release();
            layout_run();
            gui_frame();
            im_probe_rects(0, &rx, &ry, &rw, &rh);
            im_probe_rects(1, &vx, &vy, &vw, &vh);
            im_probe_rects(2, &sx, &sy, &sw, &sh);
            ser_write("GUI:imgeom root ");
            ser_dec(rx); ser_write(","); ser_dec(ry); ser_write(",");
            ser_dec(rw); ser_write(","); ser_dec(rh);
            ser_write(" vp "); ser_dec(vx); ser_write(","); ser_dec(vy);
            ser_write(","); ser_dec(vw); ser_write(","); ser_dec(vh);
            ser_write(" st "); ser_dec(sx); ser_write(","); ser_dec(sy);
            ser_write(","); ser_dec(sw); ser_write(","); ser_dec(sh);
            ser_write("\n");
        }
    }
    if (app_open == APP_BROWSER) {
        if (app_path[0]) gui_browser_open(app_path);
        else gui_browser_probe_sample();   /* 无网回归：内嵌样本页 */
        if (br_grow_probe) {
            int rx, ry, rw, rh, vx, vy, vw, vh, sx, sy, sw, sh;
            br_probe_rects(0, &rx, &ry, &rw, &rh);
            gui_inject_press(rx + rw - 2, ry + rh - 2);
            gui_inject_move(rx + rw + 120, ry + rh + 300);   /* 拉高 300（视口应吃掉余量） */
            gui_inject_release();
            layout_run();
            gui_frame();
            br_probe_rects(0, &rx, &ry, &rw, &rh);
            br_probe_rects(1, &vx, &vy, &vw, &vh);
            br_probe_rects(2, &sx, &sy, &sw, &sh);
            ser_write("GUI:brgeom root ");
            ser_dec(rx); ser_write(","); ser_dec(ry); ser_write(",");
            ser_dec(rw); ser_write(","); ser_dec(rh);
            ser_write(" vp "); ser_dec(vx); ser_write(","); ser_dec(vy);
            ser_write(","); ser_dec(vw); ser_write(","); ser_dec(vh);
            ser_write(" st "); ser_dec(sx); ser_write(","); ser_dec(sy);
            ser_write(","); ser_dec(sw); ser_write(","); ser_dec(sh);
            ser_write("\n");
        }
    }
    if (app_open == APP_TM) gui_taskmgr_open(0);
    /* install-firstboot-1211：full 引导态且未安装时，桌面起来后自动弹安装向导；
     * preview 只读会话不弹；已安装系统（install.ok 存在）直接进桌面。判据与
     * shell.c 的 IB:installed= 打点一致（instwiz_not_installed()）。 */
    if (app_open == APP_INSTWIZ ||
        (app_open == APP_NONE && !boot_mode_is_preview() && instwiz_not_installed()
         && ata_drive_count() > 0)) {
        gui_instwiz_open();
    }
    if (app_open == APP_CALC) gui_calc_open();
    if (app_open == APP_PREVIEW) gui_preview_open(app_path[0] ? app_path : 0);
    if (app_open == APP_BLKGEN) blkgen_build();
    if (shot_term) gui_term_open();
    if (app_open == APP_SETTINGS) {
        gui_settings_open();
        if (set_page >= 0) gui_settings_select_page(set_page, set_expand);
        int rx, ry, rw, rh; st_layout_rects(-1, &rx, &ry, &rw, &rh);
        ser_write("GUI:settings-rows root ");
        ser_dec(rx); ser_write(","); ser_dec(ry); ser_write(",");
        ser_dec(rw); ser_write(","); ser_dec(rh);
        for (int i = 0; i < 2; i++) {
            int ox, oy, ow, oh; st_layout_rects(i, &ox, &oy, &ow, &oh);
            ser_write(" opt ");
            ser_dec(ox); ser_write(","); ser_dec(oy); ser_write(",");
            ser_dec(ow); ser_write(","); ser_dec(oh);
        }
        ser_write("\n");
        /* 探针：真拖动右下角把窗口拉高（走 input 的 resize 手势 -> gui_set_geom），
         * 用来验证"窗口变高后主体/选项区是否跟着贴底"，不手写几何。 */
        if (probe_grow) {
            gui_inject_press(rx + rw - 2, ry + rh - 2);
            gui_inject_move(rx + rw + 180, ry + rh + 300);
            gui_inject_release();
            layout_run();
            gui_frame();
            st_layout_rects(-1, &rx, &ry, &rw, &rh);
            /* T-2026-12-06-05 判据：拉高后 row 主轴 grow 是否生效（右栏吃剩余宽）、
             * 交叉轴 stretch 是否同高、末行是否贴 body 底。一行机读，不吃肉眼。 */
            {
                int bx, by, bw, bh, cx2, cy2, cw2, ch2, ox, oy, ow, oh;
                int lx, ly, lw, lh;
                st_probe_rects(2, &bx, &by, &bw, &bh);
                st_probe_rects(3, &cx2, &cy2, &cw2, &ch2);
                st_probe_rects(4, &ox, &oy, &ow, &oh);
                st_probe_rects(0, &lx, &ly, &lw, &lh);
                if (bw <= 0 || bh <= 0 || ow <= 0 || oh <= 0) {
                    ser_write("GUI:stgeom skip reason=empty-rects\n");
                } else {
                ser_write("GUI:stgeom body ");
                ser_dec(bx); ser_write(","); ser_dec(by); ser_write(",");
                ser_dec(bw); ser_write(","); ser_dec(bh);
                ser_write(" cat ");   ser_dec(cx2); ser_write(","); ser_dec(cy2);
                ser_write(","); ser_dec(cw2); ser_write(","); ser_dec(ch2);
                ser_write(" opts ");  ser_dec(ox); ser_write(","); ser_dec(oy);
                ser_write(","); ser_dec(ow); ser_write(","); ser_dec(oh);
                ser_write(" last ");  ser_dec(lx); ser_write(","); ser_dec(ly);
                ser_write(","); ser_dec(lw); ser_write(","); ser_dec(lh);
                ser_write("\n");
                }
            }
            ser_write("GUI:settings-grow root ");
            ser_dec(rx); ser_write(","); ser_dec(ry); ser_write(",");
            ser_dec(rw); ser_write(","); ser_dec(rh);
            for (int i = 0; i < 2; i++) {
                int ox, oy, ow, oh; st_probe_rects(i, &ox, &oy, &ow, &oh);
                ser_write(i == 0 ? " last " : " optrow ");
                ser_dec(ox); ser_write(","); ser_dec(oy);
                ser_write(","); ser_dec(ow); ser_write(","); ser_dec(oh);
            }
            ser_write("\n");
        }
    }
    if (e1_probe) {
        extern void gui_probe_pref_set(int font, int icon);
        gui_frame();
        ser_write("E1:phase=before font="); ser_dec((uint32_t)gui_pref_fontsize());
        ser_write(" icon="); ser_dec((uint32_t)gui_pref_iconsize());
        ser_write(" items="); ser_dec((uint32_t)desk_n); ser_write("\n");
        task_sleep_ticks(800);       /* 宿主按串口锚点截 before 帧（1280×1024） */
        gui_probe_pref_set(e1_font, e1_icon);
        layout_run();
        gui_frame();
        ser_write("E1:phase=after font="); ser_dec((uint32_t)gui_pref_fontsize());
        ser_write(" icon="); ser_dec((uint32_t)gui_pref_iconsize());
        ser_write(" items="); ser_dec((uint32_t)desk_n); ser_write("\n");
    }
    if (shot_icons)      shot_icons_build(0, 0);
    if (shot_icons_bad)  shot_icons_build(1, 0);
    if (shot_icons_hover) shot_icons_build(0, 1);
    if (shot_decl_img)   shot_decl_img_build();
    if (sr_mode) scroll_residue_run(sr_mode);
    if (!shot_crop && !shot_drag && !free_sample) gui_frame();
    if (boot_login_flow) ser_write("GUI:desktop ready\n");
    if (anim_mode) {
        int f = 0, nc = st_anim_cards();
        for (;;) {
            task_sleep_ticks(2);
            gui_frame();
            f++;
            int done = (anim_mode == 1) ? (!anim_busy() && f >= 2) : (f >= anim_hold_f);
            if (anim_mode == 1 || done) {
                ser_write(anim_mode == 1 ? "GUI:anim-settings f=" : "GUI:anim-settings-hold f=");
                ser_dec(f);
                ser_write(" cards="); ser_dec(nc);
                ser_write(" a=");
                for (int i = 0; i < nc; i++) { if (i) ser_putc(','); ser_dec((uint32_t)st_anim_card_alpha(i)); }
                ser_write(" busy="); ser_dec(anim_busy());
                ser_write("\n");
            }
            if (anim_mode == 1) { if (done || f >= 40) break; }
            else if (done) break;
        }
        if (anim_mode == 2) { for (;;) task_sleep_ticks(6); }   /* 停帧：等宿主 screendump 后杀机 */
    }
    if (shot_hov && desk_n > 0) {
        block *b0 = btable_get(desk_item_blk[0]);
        if (b0) {
            gui_inject_hover(b0->x + b0->w / 2, b0->y + b0->h / 2);
            gui_mark_dirty(b0->id);   /* 夹具，非运行期路径 */
        }
    }
    if (shot_hov_gap && desk_n > 0) {
        /* 条目留白处（左侧中高，避开居中的图标/标签子块）：命中叶子即容器本身，
         * 复现「停在图标与标签之间留白」的 hover 路径。 */
        block *b0 = btable_get(desk_item_blk[0]);
        if (b0) {
            gui_inject_hover(b0->x + 4, b0->y + b0->h / 2);
            gui_mark_dirty(b0->id);   /* 夹具，非运行期路径 */
        }
    }
    if (shot_sel && desk_n > 0) {
        desk_sel = 0;
        block *b0 = btable_get(desk_item_blk[0]);
        if (b0) gui_mark_dirty(b0->id);   /* 夹具，非运行期路径 */
    }
    if (shot_hov || shot_hov_gap || shot_sel) gui_frame();
    if (deskev) { layout_run(); gui_frame(); decl_dump_ce_rects(); }

    gui_idle_loop();

    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
}
