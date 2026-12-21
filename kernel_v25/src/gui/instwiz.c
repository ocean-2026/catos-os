/*
 * instwiz.c -- CatOS first-boot GUI installer wizard (install-firstboot-1211).
 *
 * 四步向导：语言选择 -> 目标磁盘 -> 确认 -> 进度/结果。
 *
 * 打开条件（与 shell.c 的 IB:installed= 打点同一口径）：
 *   - full 引导态（!boot_mode_is_preview()）；preview 只读会话绝不打开、绝不装盘；
 *   - /etc/install.ok 不存在（未安装）；已安装系统重启直接进桌面，不重复弹。
 *
 * 真正装盘复用 install.c 的 install_run()：向导本身不往只读根 FS 播种任何文件，
 * 成功/失败的落盘与回滚仍由 install.c 负责。串口可断言打点：
 *   IB:ui-open            向导打开
 *   IB:ui-step=lang|disk|confirm|result
 *   IB:ui-done code=N     装盘结束（N=0 成功，其余为 INST_ERR_*）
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
#include "fs.h"
#include "ata.h"
#include "boot_mode.h"
#include "install.h"
#include "keyboard.h"

/* v2.91：正文字号放大到 2×（8×16 -> 16×32 点阵），窗口与行高同步按 800×600 重排。 */
#define IW_PAD     20
#define IW_ROWH    46
#define IW_TITLE_H 34
#define IW_BODY_W  640
#define IW_BODY_H  380
#define IW_BTN_W   150
#define IW_BTN_H   40
#define IW_MAX_DRV 4

enum { IW_ST_LANG = 0, IW_ST_DISK = 1, IW_ST_CONFIRM = 2, IW_ST_RESULT = 3 };

static int        iw_active;
static block_id   iw_root, iw_body, iw_footer;
static int        iw_step, iw_lang, iw_drv, iw_ndrv, iw_rc;
static int        iw_installing;
static int        iw_confirm;      /* 二次确认浮层：1=正在确认是否取消安装 */
static int        iw_prev_step;     /* 进入确认浮层前所在的步骤 */
static uint32_t   iw_sec[IW_MAX_DRV];
static char       iw_disk_txt[IW_MAX_DRV][48];

/* ---- 小字符串助手（口径同 taskmgr.c） ---------------------------------- */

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
static void iw_dec(uint32_t v) {
    char b[11]; int i = 10; b[i] = 0;
    if (!v) { ser_putc('0'); return; }
    while (v && i) { b[--i] = (char)('0' + (v % 10)); v /= 10; }
    ser_write(&b[i]);
}

static blk_spec iw_proto(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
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

/* ---- 磁盘枚举：判定口径与 install.c pick_target() 一致 ------------------- */

static void iw_gather_disks(void) {
    iw_ndrv = 0;
    int n = ata_drive_count();
    for (int d = 0; d < n && iw_ndrv < IW_MAX_DRV; d++) {
        uint32_t sec = ata_drive_sectors(d);
        if (sec > 1) {
            iw_sec[iw_ndrv] = sec;
            char mi[16]; mi[0] = 0; xnum(mi, sizeof(mi), sec / 2048u);
            char line[48]; line[0] = 0;
            xcat(line, sizeof(line), "ATA");
            char dn[4]; dn[0] = 0; xnum(dn, sizeof(dn), (uint32_t)d);
            xcat(line, sizeof(line), dn);
            xcat(line, sizeof(line), "   ");
            xcat(line, sizeof(line), mi);
            xcat(line, sizeof(line), " MiB");
            xcopy(iw_disk_txt[iw_ndrv], sizeof(iw_disk_txt[0]), line);
            iw_ndrv++;
        }
    }
    iw_drv = 0;
}

/* ---- 正文自绘 ------------------------------------------------------------ */

static const char *iw_lang_label(int i) {
    return i == 0 ? "中文（简体）" : "English";
}

static void iw_body_render(block_id id) {
    block *b = btable_get(id);
    if (!b) return;
    const struct style *tok = gui_active_style();
    gui_fill_rect(b->x, b->y, b->w, b->h, tok->bg);

    int x = b->x + IW_PAD, y = b->y + IW_PAD + 6;
    int row_y = y + IW_ROWH;

    if (iw_confirm) {
        gui_draw_text_utf8(x, y, trs("Cancel installation?", "确认取消安装？"), tok->fg, 2);
        gui_draw_text_utf8(x, row_y,
            trs("Nothing has been written to disk yet.", "尚未向磁盘写入任何内容。"),
            tok->fg, 2);
        gui_draw_text_utf8(x, row_y + IW_ROWH,
            trs("Continue = back   Quit = leave", "继续安装 = 返回   退出 = 离开"),
            tok->fg, 2);
        return;
    }

    if (iw_step == IW_ST_LANG) {
        gui_draw_text_utf8(x, y, trs("Choose language", "选择语言"), tok->fg, 2);
        for (int i = 0; i < 2; i++) {
            int ry = row_y + IW_ROWH * i;
            if (i == iw_lang) gui_fill_rect(b->x + 8, ry, b->w - 16, IW_ROWH, tok->sel_bg);
            gui_draw_text_utf8(x + 8, ry + 6, iw_lang_label(i), tok->fg, 2);
        }
    } else if (iw_step == IW_ST_DISK) {
        gui_draw_text_utf8(x, y, trs("Select target disk", "选择目标磁盘"), tok->fg, 2);
        if (iw_ndrv == 0) {
            gui_draw_text_utf8(x, row_y,
                trs("No writable hard disk found", "未发现可安装的硬盘"), tok->fg, 2);
            gui_draw_text_utf8(x, row_y + IW_ROWH,
                trs("Attach a disk and retry.", "请挂载硬盘后重试。"), tok->fg, 2);
        }
        for (int i = 0; i < iw_ndrv; i++) {
            int ry = row_y + IW_ROWH * i;
            if (i == iw_drv) gui_fill_rect(b->x + 8, ry, b->w - 16, IW_ROWH, tok->sel_bg);
            gui_draw_text_utf8(x + 8, ry + 6, iw_disk_txt[i], tok->fg, 2);
        }
    } else if (iw_step == IW_ST_CONFIRM) {
        gui_draw_text_utf8(x, y, trs("Confirm installation", "确认安装"), tok->fg, 2);
        char line[120]; line[0] = 0;
        xcat(line, sizeof(line), trs("Install CatOS to: ", "将 CatOS 安装到："));
        xcat(line, sizeof(line), iw_ndrv > 0 ? iw_disk_txt[iw_drv] : trs("(none)", "(无)"));
        gui_draw_text_utf8(x, row_y, line, tok->fg, 2);
        gui_draw_text_utf8(x, row_y + IW_ROWH,
            trs("Disk data will be erased.", "该磁盘上的数据将被清除。"), tok->fg, 2);
        gui_draw_text_utf8(x, row_y + IW_ROWH * 2,
            trs("Press Install to begin.", "点击「安装」开始。"), tok->fg, 2);
    } else { /* IW_ST_RESULT */
        gui_draw_text_utf8(x, y, trs("Installation result", "安装结果"), tok->fg, 2);
        if (iw_installing) {
            gui_draw_text_utf8(x, row_y,
                trs("Installing, please wait...", "正在安装，请稍候…"), tok->fg, 2);
        } else if (iw_rc == INST_OK) {
            gui_draw_text_utf8(x, row_y,
                trs("Install complete. Reboot now.", "安装完成，请重启计算机。"), tok->fg, 2);
        } else {
            char line[120]; line[0] = 0;
            xcat(line, sizeof(line), trs("Install failed: ", "安装失败：code="));
            char cb[12]; cb[0] = 0; xnum(cb, sizeof(cb), (uint32_t)iw_rc);
            xcat(line, sizeof(line), cb);
            xcat(line, sizeof(line), "  ");
            xcat(line, sizeof(line), install_strerror(iw_rc));
            /* 错误消息可能较长：长行退回 1× 以免越界截断。 */
            int lw = gui_text_width_utf8(line) * 2;
            gui_draw_text_utf8(x, row_y, line, tok->fg, lw <= (b->w - 2 * IW_PAD) ? 2 : 1);
        }
    }
}

/* ---- 交互 --------------------------------------------------------------- */

static void iw_body_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx;
    if (!iw_active) return;
    block *b = btable_get(iw_body);
    if (!b) return;
    int row = (ly - (b->y + IW_PAD + IW_ROWH)) / IW_ROWH;
    if (iw_step == IW_ST_LANG) {
        if (row >= 0 && row < 2) { iw_lang = row; gui_mark_dirty(iw_body); }
    } else if (iw_step == IW_ST_DISK) {
        if (row >= 0 && row < iw_ndrv) { iw_drv = row; gui_mark_dirty(iw_body); }
    }
}

static void iw_goto(int step);
static void iw_rebuild_footer(void);

static void iw_do_install(void) {
    /* 先落到「进度」页并刷一帧，再同步调用 install_run() 装盘；
     * install.c 负责写盘/校验/回滚，向导本身不往根 FS 播种文件。 */
    iw_installing = 1;
    iw_step = IW_ST_RESULT;
    iw_rebuild_footer();
    gui_mark_dirty(iw_body);
    layout_run();
    gui_frame();
    install_set_lang(iw_lang == 0 ? "zh" : "en");
    iw_rc = install_run();
    iw_installing = 0;
    ser_write("IB:ui-done code="); iw_dec((uint32_t)iw_rc); ser_write("\n");
    iw_goto(IW_ST_RESULT);
}

static void iw_btn_back(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (iw_step > 0) iw_goto(iw_step - 1);
}
static void iw_btn_next(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (iw_step == IW_ST_LANG) iw_goto(IW_ST_DISK);
    else if (iw_step == IW_ST_DISK && iw_ndrv > 0) iw_goto(IW_ST_CONFIRM);
}
static void iw_btn_install(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (iw_installing) return;
    iw_do_install();
}
static void iw_btn_retry(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (iw_installing) return;
    iw_goto(IW_ST_DISK);
}

/* 二次确认：取消/退出安装前先问一次，避免误触直接退出。 */
static void iw_ask_cancel(void) {
    if (iw_installing || iw_confirm) return;
    iw_prev_step = iw_step;
    iw_confirm = 1;
    iw_rebuild_footer();
    gui_mark_dirty(iw_body);
    layout_run();
    ser_write("IB:ui-confirm cancel\n");
}
static void iw_continue(void) {
    iw_confirm = 0;
    iw_goto(iw_prev_step);
}
/* 确认退出：关向导并请求退出 GUI 会话，回到文本 Shell 提示符（去处明确，不卡死）。 */
static void iw_quit(const char *tag) {
    gui_instwiz_close_all();
    ser_write("IB:ui-"); ser_write(tag); ser_write("\n");
    gui_request_exit();
}
static void iw_btn_ask_cancel(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    iw_ask_cancel();
}
static void iw_btn_continue(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    iw_continue();
}
static void iw_btn_quit(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    iw_quit("cancel to=shell");
}
static void iw_btn_close(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    iw_quit("close to=shell");
}

static void iw_add_btn(block_id row, const char *label,
                       void (*fn)(block_id, int32_t, int32_t)) {
    blk_spec s = iw_proto(LAYER_WORK, IW_BTN_W, IW_BTN_H, 1);
    s.role_bg = ROLE_PANEL;
    s.scale = 2;                      /* 按钮文字 2× */
    s.font_size = 0;
    s.corner_tl = s.corner_tr = s.corner_bl = s.corner_br = 8;
    s.on_click = fn;
    b_button(row, &s, label);
}

static void iw_rebuild_footer(void) {
    block *f = btable_get(iw_footer);
    if (!f) return;
    while (f->first_child) b_remove(f->first_child->id);

    if (iw_confirm) {
        iw_add_btn(iw_footer, trs("Continue", "继续安装"), iw_btn_continue);
        iw_add_btn(iw_footer, trs("Quit", "退出向导"), iw_btn_quit);
    } else if (iw_step == IW_ST_LANG) {
        iw_add_btn(iw_footer, trs("Cancel", "取消"), iw_btn_ask_cancel);
        iw_add_btn(iw_footer, trs("Next", "下一步"), iw_btn_next);
    } else if (iw_step == IW_ST_DISK) {
        iw_add_btn(iw_footer, trs("Back", "上一步"), iw_btn_back);
        iw_add_btn(iw_footer, trs("Next", "下一步"), iw_btn_next);
    } else if (iw_step == IW_ST_CONFIRM) {
        iw_add_btn(iw_footer, trs("Back", "上一步"), iw_btn_back);
        iw_add_btn(iw_footer, trs("Install", "安装"), iw_btn_install);
    } else if (!iw_installing) {
        if (iw_rc == INST_OK) {
            iw_add_btn(iw_footer, trs("Close", "关闭"), iw_btn_close);
        } else {
            iw_add_btn(iw_footer, trs("Retry", "重试"), iw_btn_retry);
            iw_add_btn(iw_footer, trs("Close", "关闭"), iw_btn_close);
        }
    }
}

static void iw_goto(int step) {
    iw_step = step;
    static const char *tag[4] = { "lang", "disk", "confirm", "result" };
    iw_rebuild_footer();
    gui_mark_dirty(iw_body);
    layout_run();
    ser_write("IB:ui-step="); ser_write(tag[step]); ser_write("\n");
}

static int iw_key(int code, void *ud) {
    (void)ud;
    if (!iw_active) return 0;
    if (iw_installing) return 1;   /* 装盘进行中吞掉键盘，避免误触 */
    if (iw_confirm) {
        /* 确认浮层：Esc（第二次取消）或 Enter 都确认取消、退到文本 Shell；
         * 「继续安装」按钮返回向导。首次 Esc 不能直接退出，必须先落确认浮层。 */
        if (code == 27 || code == 0x0d || code == 0x0a) { iw_quit("cancel to=shell"); return 1; }
        return 1;
    }
    if (code == 27) { iw_ask_cancel(); return 1; }
    if (iw_step == IW_ST_LANG) {
        if (code == KB_UP || code == KB_DOWN) { iw_lang ^= 1; gui_mark_dirty(iw_body); return 1; }
        if (code == 0x0d || code == 0x0a) { iw_btn_next(0, 0, 0); return 1; }
        return 1;
    }
    if (iw_step == IW_ST_DISK) {
        if (code == KB_UP && iw_drv > 0) { iw_drv--; gui_mark_dirty(iw_body); return 1; }
        if (code == KB_DOWN && iw_drv < iw_ndrv - 1) { iw_drv++; gui_mark_dirty(iw_body); return 1; }
        if (code == 0x0d || code == 0x0a) { iw_btn_next(0, 0, 0); return 1; }
        return 1;
    }
    if (iw_step == IW_ST_CONFIRM && (code == 0x0d || code == 0x0a)) {
        iw_btn_install(0, 0, 0); return 1;
    }
    return 0;
}

static void iw_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    iw_ask_cancel();
}

/* ---- 打开 / 关闭 --------------------------------------------------------- */

void gui_instwiz_close_all(void) {
    if (iw_root) { b_remove(iw_root); iw_root = 0; }
    iw_active = 0;
    iw_body = iw_footer = 0;
    iw_ndrv = iw_drv = 0;
    iw_confirm = 0;
    iw_prev_step = 0;
    gui_set_key_hook(0, 0);
}

void gui_instwiz_open(void) {
    if (iw_active) return;
    /* 只读试用会话：绝不打开、绝不装盘。 */
    if (boot_mode_is_preview()) {
        ser_write("IB:ui-open skip reason=preview\n");
        return;
    }
    iw_gather_disks();
    iw_confirm = 0;
    iw_prev_step = 0;
    iw_installing = 0;
    iw_rc = 0;

    block_id root_id = gui_root_block()->id;
    int win_w = IW_BODY_W + IW_PAD * 2;      /* 680 */
    int win_h = IW_TITLE_H + IW_BODY_H + IW_BTN_H + IW_PAD * 3;  /* 510 */
    blk_spec root = iw_proto(LAYER_WORK, win_w, win_h, 1);
    root.pad_l = root.pad_r = root.pad_t = root.pad_b = IW_PAD;
    root.gap = IW_PAD;
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    iw_root = b_column(root_id, &root);
    block *pr = btable_get(iw_root);
    {
        int px = (disp_w() - win_w) / 2, py = (disp_h() - win_h) / 2;
        if (px < 0) px = 0;
        if (py < 0) py = 0;
        gui_set_pos(pr, px, py);
    }
    pr->st.corner_radius = 16;
    ui_z_front(pr);

    /* 标题条（2× 字号，高度同步放大）。 */
    blk_spec title = iw_proto(LAYER_WORK, IW_BODY_W, IW_TITLE_H, 0);
    title.role_bg = ROLE_TITLE; title.role_fg = ROLE_TITLE_FG; title.bg = INHERIT_COLOR;
    title.align_cross = XALN_STRETCH;
    title.pad_l = 4; title.pad_r = 4;
    block_id ibar = b_row(iw_root, &title);
    {
        blk_spec ts = iw_proto(LAYER_WORK, 0, 32, 0);
        ts.role_bg = ROLE_NONE; ts.bg = 0;
        ts.role_fg = ROLE_TITLE_FG;
        ts.scale = 2;
        block_id iwtid = b_text(ibar, &ts, trs("CatOS Installer", "CatOS 安装向导"));
        block *iwtb = btable_get(iwtid);
        if (iwtb && gui_active_style()->bold_title) iwtb->font_bold = 1;
    }
    gui_tbar_t tbar;
    gui_tbar_dots(ibar, &title, IW_TITLE_H, iw_close_click, 0, 1, &tbar);

    /* 正文（自绘，按步骤切换）。 */
    blk_spec body = iw_proto(LAYER_WORK, IW_BODY_W, IW_BODY_H, 0);
    body.render = iw_body_render;
    body.focusable = 1;
    body.grow = 1;
    body.align_cross = XALN_STRETCH;
    body.on_click = iw_body_click;
    iw_body = b_rect(iw_root, &body);

    /* 底部按钮行。 */
    blk_spec ftr = iw_proto(LAYER_WORK, IW_BODY_W, IW_BTN_H, 0);
    ftr.align_cross = XALN_CENTER;
    ftr.align_main = ALN_END;
    ftr.gap = 12;
    iw_footer = b_row(iw_root, &ftr);

    layout_run();
    iw_active = 1;
    gui_set_key_hook(iw_key, 0);
    ser_write("IB:ui-open\n");
    iw_goto(IW_ST_LANG);
    gui_mark_dirty_union(pr, pr->x, pr->y, pr->w, pr->h);
}

int gui_instwiz_active(void) { return iw_active; }

/* 与 shell.c:8386 的 IB:installed= 打点同一判据：/etc/install.ok 存在即已安装。 */
int instwiz_not_installed(void) {
    char ib[32];
    int n = fs_fs_ready() ? fs_read_text("/etc/install.ok", ib, (int)sizeof(ib) - 1) : 0;
    return n <= 0;
}
