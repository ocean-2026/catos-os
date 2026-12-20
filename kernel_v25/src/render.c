/*
 * render.c -- CatOS display FRONT-END (v2.9).
 *
 * Owns ALL console state: the logical cell grid, cursor, current style,
 * 256-entry CLUT, UTF-8 decoder, display-mode policy, consent gate,
 * software cursor and BLINK animation.  Back-ends are stateless painters.
 *
 * v2.9 changes (all the v2.8 "known limitations" except QEMU testing):
 *   - ONE cell = 8x16 px on every back-end.  A 16x16 hanzi is 2 columns
 *     x 1 row, not 2x2.  No even-row rule, no two-row scrolling, ASCII
 *     scrolls exactly one line at a time.
 *   - VGA text mode now paints hanzi through 128 dynamic 8x16 font slots.
 *   - Back-ends may implement scroll()/draw_cursor(): scrolling is a
 *     framebuffer move instead of a full repaint, and gfx/VBE get a
 *     software cursor.  redraw_all() skips cells already covered by clear.
 *   - con_tick() (100 Hz PIT) animates BLINK by repainting only the
 *     affected cells, guarded against re-entering a paint in progress.
 *   - con_write_n() streams arbitrary-length buffers, keeping an
 *     incomplete UTF-8 sequence alive across chunk boundaries.
 */
#include "render.h"
#include "render_be.h"
#include "keyboard.h"
#include "task.h"
#include "mouse.h"
#include "clip.h"
#include "task.h"
#include "kvheap.h"
#include "serial_log.h"
#include "pf_rag.h"

#define CON_MAX_COLS 100        /* 800 / 8, the widest (VBE) terminal */
#define CON_MAX_ROWS 80         /* 592 / 8  -> 75 rows, compact scale */
#define BLINK_TICKS  50         /* 100 Hz PIT -> 0.5 s half-period    */

static con_cell_t cells[CON_MAX_ROWS][CON_MAX_COLS];
static con_cell_t tmp_cells[CON_MAX_ROWS][CON_MAX_COLS];
/* PF:BE 哨兵（临时诊断，相邻全局，不改结构体语义）：塌了就说明 be 自身被越界写。 */
static uint32_t g_be_guard_lo = 0xBE110C01u;
static render_be_t *be;
static uint32_t g_be_guard_hi = 0xBE110C02u;

static int pf_be_valid(render_be_t *b) {
    return b == &be_text || b == &be_gfx || b == &be_vbe || b == &be_vbe24;
}

static void pf_be_record(const char *tag) {
    uint32_t be_p = (uint32_t)(uintptr_t)be;
    ser_write("PF:BE "); ser_write(tag);
    ser_write(" be="); ser_hex("", be_p);
    ser_write(" glo="); ser_hex("", g_be_guard_lo);
    ser_write(" ghi="); ser_hex("", g_be_guard_hi);
    if (be == 0 || !pf_be_valid(be)) ser_write(" BAD-BE");
    if (g_be_guard_lo != 0xBE110C01u || g_be_guard_hi != 0xBE110C02u)
        ser_write(" GUARD-CLOBBER");
    ser_write("\n");
}
static int cols, rows, cur_x, cur_y;

/* v2.21 T51: console scrollback.  Every row that scrolls off the top is
 * archived here.  sb_head is the next write slot, so sb[sb_head-1] is the
 * most recently archived row.  sb_live keeps a verbatim copy of the live
 * grid while the user is looking at history. */
#define CON_SB_ROWS 10000     /* v2.76: 10k lines of history, as asked */
/* v2.76: the archive stores a COMPACT cell (8 bytes: codepoint, the two CLUT
 * indices, attrs, flags).  A full con_cell_t is 20 bytes, and the bss is
 * zero-filled into the flat kernel image, so 10k x 100 full cells would have
 * added 20 MiB to every boot image.  fg/bg RGB are re-resolved from the
 * indices with render_clut() when a row is brought back into view; the only
 * visible effect is that a history row keeps the palette-quantised colour of
 * a custom RGB style instead of the exact RGB. */
typedef struct {
    uint32_t cp;
    uint8_t  fg_idx, bg_idx, attrs, flags;
} sb_cell_t;
/* P1-a (T-2026-12-04-03): the 10,000-row archive is 8,000,000 B.  Kept in
 * .bss it pushed _bss_end past the ring3 arena floor (0x02000000) and dragged
 * ~1.5 MiB of kernel statics into a user-overwritable window.  Default: the
 * archive comes from kvheap at boot (render_sb_heap_init).  Compile with
 * -DRENDER_SB_STATIC to restore the old static array (rollback switch).
 *
 * sb_ready: 0 = not allocated yet (early boot: archiving skipped, no loss of
 * correctness), 1 = usable, -1 = allocation failed -> scrollback disabled,
 * logged once as `SB:alloc fail`. */
#ifdef RENDER_SB_STATIC
static sb_cell_t sb[CON_SB_ROWS][CON_MAX_COLS];
#define SB_READY() 1
#define SB_ROW(k)  (sb[k])
#else
#define SB_CELLS ((unsigned long)CON_SB_ROWS * (unsigned long)CON_MAX_COLS)
static sb_cell_t *sb;
static int sb_ready;
#define SB_READY() (sb_ready > 0)
#define SB_ROW(k)  (sb + (unsigned long)(k) * CON_MAX_COLS)
#endif
static int sb_head, sb_count, sb_view;
static con_cell_t sb_live[CON_MAX_ROWS][CON_MAX_COLS];

/* P1-a: allocate the scrollback archive off the .bss tail.  Called once from
 * kernel.c right after kvheap_init(); safe to call twice.  Never panics:
 * failure degrades to "no scrollback" with a one-line console notice. */
void render_sb_heap_init(void) {
#ifndef RENDER_SB_STATIC
    sb_cell_t zero;
    unsigned long i;
    if (sb_ready) return;
    zero.cp = 0; zero.fg_idx = 0; zero.bg_idx = 0; zero.attrs = 0; zero.flags = 0;
    sb = (sb_cell_t *)kvmalloc((uint32_t)(SB_CELLS * sizeof(sb_cell_t)), 8);
    if (!sb) {
        sb_ready = -1;
        /* console is not up yet at this point in kernel_main (render_init
         * runs from vga_init later), so the notice is serial-only. */
        ser_write("SB:alloc fail 8000000 B scrollback disabled\n");
        con_write("SB:alloc fail 8000000 B scrollback disabled\n");
        return;
    }
    for (i = 0; i < SB_CELLS; i++) sb[i] = zero;
    sb_head = sb_count = sb_view = 0;
    sb_ready = 1;
    ser_write("SB:heap ok 8000000 B\n");
    con_write("SB:heap ok 8000000 B\n");
#endif
}

/* v2.25 full-screen UI takeover backup (one level) */
static con_cell_t ui_backup[CON_MAX_ROWS][CON_MAX_COLS];
static int ui_backup_cur_x, ui_backup_cur_y, ui_backup_valid;

/* current style */
static uint32_t s_fg_rgb, s_bg_rgb, clear_bg;
static uint8_t  s_fg_idx, s_bg_idx, s_attrs;

/* 256-entry colour look-up table (owned here, read by the back-ends) */
static uint32_t clut[256];

/* UTF-8 incremental decoder */
static uint32_t u_cp;
static int      u_need;

/* animation / re-entrancy */
static volatile uint32_t blink_ticks, blink_phase, blink_pending;
static volatile int      render_busy;
/* v2.60: suppress cursor paint during high-frequency output (help, etc.)
 * to avoid cursor flicker from repeated sync_cursor calls. */
static volatile int      display_suppress_cursor;
static int pending_wide;        /* text-mode CJK needs a font-slot rebuild */
static int dcx = -1, dcy = -1;  /* last software-cursor position */

/* active text-mode font-slot map: gslot -> codepoint */
static uint32_t hz_map[CON_TEXT_HZ_SLOTS];

/* transient status bar row (pinyin IME / tab completer, legacy single) */
static con_cell_t saved_row[CON_MAX_COLS];
static int        saved_row_valid;
static int        saved_row_index = -1;   /* v2.25: WHICH row is barrowed */

/* v2.57 mouse cell selection.  The bottom two rows are reserved for the
 * IME candidate bar, so the selectable region is rows 0 .. rows-3. */
static int sel_valid;              /* selection has an anchor + endpoint */
static int sel_dragging;           /* left button still held             */
static int sel_ax, sel_ay;         /* anchor cell                        */
static int sel_cx, sel_cy;         /* current endpoint cell              */
static int paste_pending;          /* middle-click arms a paste          */
static con_paste_fn paste_hook;
static int sel_at(int x, int y);

/* v2.80 hotfix: GUI 持有屏幕期间冻结控制台侧一切绘制/选中。
 * 现象：块桌面下点鼠标会走 con_mouse_poll 的选区重绘，把底层 shell 文本
 * 逐单元格画进 VBE24 帧缓冲，看起来像"露出 bash"。GUI 期间鼠标事件由
 * gui_pump_input 独占消费，控制台既不看也不画。 */
static int con_gui_owned;
void con_set_gui_mode(int on) {
    con_gui_owned = on ? 1 : 0;
    if (on) { sel_valid = 0; sel_dragging = 0; paste_pending = 0; }
}
int con_gui_mode(void) { return con_gui_owned; }

/* v2.58: two-row fixed IME candidate area -- separator row (rows-2) and
 * candidate row (rows-1).  Both rows' original cells are saved verbatim
 * and restored on `con_status_bar_off()`, so leaving the IME never
 * scratches shell output or editor content (text slots rebuilt too). */
#define SB2_ROWS 2
static con_cell_t saved2[SB2_ROWS][CON_MAX_COLS];
static int        saved2_valid;
/* v2.76: IME bar text + whether it currently owns the bottom two rows. */
static char bar_s1[CON_MAX_COLS + 2], bar_s2[CON_MAX_COLS + 2];
static int  bar_active;

/* v2.25 dirty-CELL tracker (the CatOS dirty rectangle: our unit IS the
 * cell).  painted[] remembers the last PIXELS actually on screen for a
 * position; paint() skips the framebuffer write when the next cell to
 * draw is byte-identical.  Repeated identical output (progress bars,
 * blink overlays, self-redrawing apps) costs ZERO VRAM writes.
 * painted_valid is cleared whenever the grid and the framebuffer may
 * disagree (mode switch, clear, scrollback view, scale change). */
static con_cell_t painted[CON_MAX_ROWS][CON_MAX_COLS];
static uint8_t    painted_cur[CON_MAX_ROWS][CON_MAX_COLS]; /* cursor shown */
static uint8_t    painted_valid[CON_MAX_ROWS][CON_MAX_COLS];
static uint32_t   stat_drawn, stat_skipped;

static void painted_invalidate_all(void) {
    for (int y = 0; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++)
            painted_valid[y][x] = 0;
}

/* ---- colour helpers ----------------------------------------------------- */
uint32_t render_clut(uint8_t idx) { return clut[idx]; }

uint8_t render_quantize(uint32_t rgb) {
    int r = CON_RGB_R(rgb), g = CON_RGB_G(rgb), b = CON_RGB_B(rgb);
    uint8_t best = 0;
    long best_d = 0x7FFFFFFF;
    for (int i = 0; i < 256; i++) {
        int dr = r - CON_RGB_R(clut[i]);
        int dg = g - CON_RGB_G(clut[i]);
        int db = b - CON_RGB_B(clut[i]);
        long d = (long)dr * dr + (long)dg * dg + (long)db * db;
        if (d < best_d) { best_d = d; best = (uint8_t)i; }
    }
    return best;
}

/* VGA's 16-colour index is BGR + intensity, not RGB.  First try an exact
 * nearest match against the modern CLUT 0..15 so theme colours keep their
 * dedicated DAC slot; only unmatched arbitrary RGB falls back to the
 * legacy 3-bit threshold ramp. */
uint8_t render_rgb_to_vga(uint32_t rgb) {
    int r = CON_RGB_R(rgb), g = CON_RGB_G(rgb), b = CON_RGB_B(rgb);
    uint8_t best = 0;
    long best_d = 0x7FFFFFFF;
    for (int i = 0; i < 16; i++) {
        int dr = r - CON_RGB_R(clut[i]);
        int dg = g - CON_RGB_G(clut[i]);
        int db = b - CON_RGB_B(clut[i]);
        long d = (long)dr * dr + (long)dg * dg + (long)db * db;
        if (d < best_d) { best_d = d; best = (uint8_t)i; }
    }
    if (best_d < 24 * 24 * 3) return best;
    uint8_t i = (uint8_t)((b >= 128 ? 1 : 0) | (g >= 128 ? 2 : 0) |
                          (r >= 128 ? 4 : 0));
    if (r > 192 || g > 192 || b > 192) i |= 8;
    return i;
}

static void clut_init(void) {
    /* v2.37 modern terminal theme (P0-2): single table drives both the text
     * DAC and the truecolour back-end.  bg #0C0C0C, body #DCDCDC, secondary
     * #8B949E; accent green #7EE787, path blue #60A5FA; semantic
     * red #F85149 / yellow #E3B341 / cyan #39C5CF / success green #56D364. */
    static const uint32_t vga16[16] = {
        0x0C0C0C,0x1F6FEB,0x56D364,0x39C5CF,
        0xF85149,0xD299DD,0xE3B341,0xDCDCDC,
        0x8B949E,0x60A5FA,0x7EE787,0x39C5CF,
        0xF85149,0xD299DD,0xE3B341,0xFFFFFF
    };
    for (int i = 0; i < 16; i++) clut[i] = vga16[i];
    for (int i = 16; i < 256; i++) {
        uint8_t g = (uint8_t)((i - 16) * 255 / 239);
        clut[i] = CON_RGB(g, g, g);
    }
}

/* ---- cell helpers ------------------------------------------------------- */
static void cell_blank(con_cell_t *c) {
    c->cp = 0;
    c->fg = s_fg_rgb;   c->bg = s_bg_rgb;
    c->fg_idx = s_fg_idx; c->bg_idx = s_bg_idx;
    c->attrs = s_attrs; c->flags = CELL_F_SINGLE;
    c->gslot = CELL_GSLOT_NONE;
}
static void cell_set(con_cell_t *c, uint32_t cp, uint8_t flags) {
    c->cp = cp;
    c->fg = s_fg_rgb;   c->bg = s_bg_rgb;
    c->fg_idx = s_fg_idx; c->bg_idx = s_bg_idx;
    c->attrs = s_attrs; c->flags = flags;
    c->gslot = CELL_GSLOT_NONE;
}

/* A WIDE_R is never painted on its own; its glyph comes from WIDE_L.
 * render_busy fences the PIT IRQ out of a half-drawn cell. */
static void paint(int x, int y) {
    if (con_gui_owned) return;          /* GUI 持有屏幕，控制台不许落像素 */
    if (x < 0 || x >= cols || y < 0 || y >= rows) return;
    con_cell_t *c = &cells[y][x];
    if (c->flags == CELL_F_WIDE_R) return;
    /* v2.62: while output is suppressed (a foreground command is running or
     * the viewport is scrolling), do NOT paint the cursor overlay at all.
     * A reverse-video cursor parked on a cell that output then writes into
     * is what makes characters look "swallowed". */
    int is_cur = (!display_suppress_cursor && !sb_view && be->draw_cursor &&
                  x == cur_x && y == cur_y);
    int show_cur = is_cur && !blink_phase;   /* dark half of the blink */
    /* v2.25 dirty-cell skip: compare against what is REALLY on screen. */
    if (painted_valid[y][x] && painted_cur[y][x] == (uint8_t)show_cur) {
        con_cell_t t = *c;
        if (be->sw_blink && (t.attrs & CON_ATTR_BLINK) && !blink_phase)
            t.attrs |= CON_ATTR_HIDDEN;
        con_cell_t p = painted[y][x];
        if (t.cp == p.cp && t.fg == p.fg && t.bg == p.bg &&
            t.attrs == p.attrs && t.flags == p.flags) {
            stat_skipped++;
            return;
        }
    }
    render_busy++;
    con_cell_t t = *c;
    if (be->sw_blink && (t.attrs & CON_ATTR_BLINK) && !blink_phase)
        t.attrs |= CON_ATTR_HIDDEN;      /* software blink: hide text */
    if (sel_at(x, y)) {                  /* v2.57 selection: inverse */
        uint32_t f = t.fg, b = t.bg;
        t.fg = b; t.bg = f;
    }
    if (show_cur) {
        /* Desired terminal cursor: a cell with no glyph shows an UNDERLINE;
         * a cell that already holds a glyph shows a BACKGROUND-INVERSE
         * (reverse-video) overlay.  Both blink with the BLINK phase so a
         * stale overlay never lingers (the old #58 block trail is gone). */
        if (t.cp == 0) {
            be->draw_cell(x, y, &t);
            be->draw_cursor(x, y, t.fg);          /* underline (empty cell) */
        } else {
            con_cell_t inv = t;                    /* swap fg/bg = inverse */
            uint32_t f = t.fg, b = t.bg;
            inv.fg = b; inv.bg = f;
            be->draw_cell(x, y, &inv);             /* reverse video (filled) */
        }
    } else {
        be->draw_cell(x, y, &t);
    }
    /* v2.66: the pixel mouse sprite is raw LFB pixels; a cell paint just
     * overwrote part of it, so the backend refreshes the arrow here. */
    if (be->mouse_over_repaint) be->mouse_over_repaint(x, y);
    painted[y][x] = t;
    painted_cur[y][x] = (uint8_t)show_cur;
    painted_valid[y][x] = 1;
    stat_drawn++;
    render_busy--;
}

/* Move the software cursor by repainting the old cell (without overlay)
 * and the new one (with overlay).  Text mode uses the hardware cursor. */
static void sync_cursor(int force) {
    if (!be->draw_cursor) {
        if (be->set_cursor) be->set_cursor(cur_x, cur_y);
        dcx = dcy = -1;
        return;
    }
    /* v2.60: skip during bulk output to prevent cursor flicker on help, etc.
     * Cursor will snap to current position after con_unsuppress_cursor(). */
    if (display_suppress_cursor) return;
    if (force || dcx != cur_x || dcy != cur_y) {
        if (dcx >= 0) paint(dcx, dcy);
        paint(cur_x, cur_y);
        dcx = cur_x; dcy = cur_y;
    }
}

/* Text mode: assign the 128 spare 8x16 VGA font slots (0x80..0xFF) to
 * the distinct hanzi currently visible, in first-appearance order.
 * Rebuilt on every full redraw, so it needs no LRU and no persistent
 * state.  Overflow degrades to '?' (gfx/VBE have no such limit). */
static void hz_rebuild_map(void) {
    for (int i = 0; i < CON_TEXT_HZ_SLOTS; i++) hz_map[i] = 0;
    int n = 0;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            con_cell_t *c = &cells[y][x];
            if (c->flags != CELL_F_WIDE_L) continue;
            int slot = -1;
            for (int i = 0; i < n; i++)
                if (hz_map[i] == c->cp) { slot = i; break; }
            if (slot < 0 && n < CON_TEXT_HZ_SLOTS) {
                hz_map[n] = c->cp; slot = n++;
            }
            if (slot < 0) {
                c->cp = '?'; c->flags = CELL_F_SINGLE;
                c->gslot = CELL_GSLOT_NONE;
                if (x + 1 < cols && cells[y][x + 1].flags == CELL_F_WIDE_R)
                    cell_blank(&cells[y][x + 1]);
                continue;
            }
            c->gslot = (uint8_t)slot;
        }
}

static void redraw_all(void) {
    if (con_gui_owned) return;
    if (be->mode == CON_MODE_TEXT) hz_rebuild_map();
    clear_bg = s_bg_rgb;
    painted_invalidate_all();
    be->clear(clear_bg);
    /* Everything already covered by clear() needs no repaint. */
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            con_cell_t *c = &cells[y][x];
            if (c->flags == CELL_F_WIDE_R) continue;
            if (c->cp == 0 && c->bg == clear_bg) {
                /* be->clear() already put these pixels on screen. */
                painted[y][x] = *c;
                painted_cur[y][x] = 0;
                painted_valid[y][x] = 1;
                continue;
            }
            paint(x, y);
        }
    sync_cursor(1);
}

/* v2.67 anti-flicker: repaint the grid WITHOUT be->clear().
 * redraw_all() blanks the whole screen first, so every CJK write and every
 * scroll that the backend could not pan showed a full white/black flash.
 * Every painted cell covers its own background rectangle, so drawing all
 * cells over the previous frame is flicker-free (and in text mode it is a
 * plain VRAM overwrite). */
static void repaint_all(void) {
    if (be->mode == CON_MODE_TEXT) hz_rebuild_map();
    clear_bg = s_bg_rgb;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) painted_valid[y][x] = 0;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            if (cells[y][x].flags == CELL_F_WIDE_R) continue;
            paint(x, y);
        }
    sync_cursor(1);
}

/* v2.81: re-verify the frame when the shell comes back to the prompt.
 *
 * Every scroll moves pixels through the back-end (v24 memmove, text VRAM
 * shift, or hardware pan) while the cell grid and the dirty tracker are
 * shifted in step.  If ANY of those pixel moves does not land exactly where
 * the grid expects -- a half-applied pan, a save/restore of the mouse sprite
 * landing after the shift, a host-side update caught mid-copy -- the result
 * is a text fragment sitting one row away from where it belongs, at the same
 * column ("错误换行 / 仅行偏移" in the bug report).  It then sticks, because
 * the grid entry itself is correct, so the dirty-cell cache keeps skipping
 * that cell forever.
 *
 * One write-only full repaint per command makes the resting screen
 * authoritative again.  No be->clear() is involved, so this cannot flash;
 * cost is a single frame's worth of cell paints per command. */
static uint32_t s_scroll_events;

void con_resync_frame(void) {
    if (!be || s_scroll_events == 0) return;
    s_scroll_events = 0;
    repaint_all();
}

/* Text mode rebuilds its 128 dynamic font slots whenever the set of visible
 * hanzi changes.  Only the wide cells can differ, so repaint just those:
 * a full-screen redraw for every typed Chinese character was the single
 * biggest source of "the screen blinks on every refresh". */
static void repaint_wide_only(void) {
    hz_rebuild_map();
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            if (cells[y][x].flags != CELL_F_WIDE_L) continue;
            painted_valid[y][x] = 0;
            if (x + 1 < cols) painted_valid[y][x + 1] = 0;
            paint(x, y);
        }
    sync_cursor(1);
}

/* Repaint only cells whose appearance changes with the blink phase. */
static int pf_cb_in_text(uint32_t a) { return a >= 0x01000000u && a < 0x01b00000u; }
static void blink_apply(void) {
    if (!be || !be->sw_blink) return;
    /* #243 b33: 回调落点 .text 校验——虚表槽被写坏时不要野跳 */
    if (!pf_cb_in_text((uint32_t)(uintptr_t)be->draw_cell) ||
        (be->draw_cursor && !pf_cb_in_text((uint32_t)(uintptr_t)be->draw_cursor)) ||
        (be->scroll && !pf_cb_in_text((uint32_t)(uintptr_t)be->scroll)) ||
        (be->set_cursor && !pf_cb_in_text((uint32_t)(uintptr_t)be->set_cursor)) ||
        (be->mouse_over_repaint && !pf_cb_in_text((uint32_t)(uintptr_t)be->mouse_over_repaint))) {
        static int badcb_once;
        if (!badcb_once) { badcb_once = 1;
            ser_write("BLINK-BAD-CB obj="); ser_hex("", (uint32_t)(uintptr_t)be);
            ser_hex(" cell=", (uint32_t)(uintptr_t)be->draw_cell);
            ser_hex(" cur=", (uint32_t)(uintptr_t)be->draw_cursor);
            ser_hex(" scr=", (uint32_t)(uintptr_t)be->scroll);
            ser_write("\n");
        }
        return;
    }
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            con_cell_t *c = &cells[y][x];
            if (c->flags != CELL_F_WIDE_R && (c->attrs & CON_ATTR_BLINK))
                paint(x, y);
        }
    if (be->draw_cursor) paint(cur_x, cur_y);
}

/* v2.91.1 P2 (#243/H2): timer ISR 只翻相位、置标志，绝不在中断上下文绘制
 * （旧的 blink_apply/con_scrollback 在 IRQ0 里跑 paint()，ISR 栈深与重入
 * 放大协作帧被踩的概率）。真正重绘下沉到任务上下文 con_blink_pump()。 */
static volatile int wheel_pending;
int con_scrollback(int delta);
void con_tick(void) {
    if (!be) return;
    /* v2.91.1 (#243): GUI 持有屏幕时文本控制台不可见，blink/wheel 重绘无意义；
     * 彻底跳过可避免在 GUI 会话里走 blink_apply→paint 这条崩溃路径。 */
    if (con_gui_owned) { (void)mouse_take_wheel(); return; }
    int w = mouse_take_wheel();
    if (w) wheel_pending = w;
    if (++blink_ticks < BLINK_TICKS) return;
    blink_ticks = 0;
    blink_phase ^= 1u;
    blink_pending = 1;
}

void con_blink_pump(void) {
    if (!be || render_busy) return;
    /* #243 b29: be 指针/哨兵自检——被越界写坏时不要进 blink_apply→paint 的虚表调用 */
    if (!pf_be_valid(be) || g_be_guard_lo != 0xBE110C01u || g_be_guard_hi != 0xBE110C02u) {
        static int blink_bad_once;
        if (!blink_bad_once) { blink_bad_once = 1; pf_be_record("BLINK-BAD"); }
        return;
    }
    if (con_gui_owned) { blink_pending = 0; wheel_pending = 0; return; }
    int w = wheel_pending;
    if (w) {
        wheel_pending = 0;
        con_scrollback(w > 0 ? (w > 8 ? 24 : w * 3)
                             : (w < -8 ? -24 : w * 3));
    }
    if (blink_pending) { blink_pending = 0; blink_apply(); }
}

static void render_flush(void) {
    if (pending_wide) { pending_wide = 0; repaint_wide_only(); }
    else if (blink_pending && !render_busy) {
        blink_pending = 0; blink_apply();
    }
}

/* ONE row at a time.  Because a hanzi is 2x1 (not 2x2), a scroll can
 * never cut a glyph in half -- no even-row invariant is needed. */
static void scroll_one(void) {
    int bar_was = bar_active;
    if (bar_was) con_status_bar_off();      /* restore the cells the bar stole */
    /* Archive the row we are about to discard BEFORE shifting the grid. */
    if (sb_view == 0 && SB_READY()) {
        for (int x = 0; x < cols && x < CON_MAX_COLS; x++) {
            SB_ROW(sb_head)[x].cp     = cells[0][x].cp;
            SB_ROW(sb_head)[x].fg_idx = cells[0][x].fg_idx;
            SB_ROW(sb_head)[x].bg_idx = cells[0][x].bg_idx;
            SB_ROW(sb_head)[x].attrs  = cells[0][x].attrs;
            SB_ROW(sb_head)[x].flags  = cells[0][x].flags;
        }
        sb_head = (sb_head + 1) % CON_SB_ROWS;
        if (sb_count < CON_SB_ROWS) sb_count++;
    }
    for (int y = 1; y < rows; y++)
        for (int x = 0; x < cols; x++) cells[y - 1][x] = cells[y][x];
    for (int x = 0; x < cols; x++) cell_blank(&cells[rows - 1][x]);
    cur_y--; if (cur_y < 0) cur_y = 0;
    /* The dirty tracker mirrors the grid: rows shift up with it, the new
     * bottom row is whatever be->scroll()/redraw_all() leaves there. */
    for (int y = 1; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            painted[y - 1][x]     = painted[y][x];
            painted_cur[y - 1][x] = painted_cur[y][x];
            painted_valid[y - 1][x] = painted_valid[y][x];
        }
    for (int x = 0; x < cols; x++) painted_valid[rows - 1][x] = 0;
    /* Erase a software cursor drawn into the LFB BEFORE the pan moves the
     * framebuffer; otherwise its pixels scroll with the viewport and leave
     * a ghost one line higher (QEMU -vga std with hardware panning, seen
     * as a stray cursor after a newline). */
    if (be->draw_cursor && dcx >= 0) paint(dcx, dcy);
    if (be->scroll && be->scroll(1, s_bg_rgb) == 0) {
        /* Backend moved the pixels itself (VBE hardware panning). */
        clear_bg = s_bg_rgb;
        sync_cursor(1);
    } else {
        /* Full re-render from the grid: write-only, never reads VRAM
         * (text mode also rebuilds its dynamic font-slot map here).
         * v2.67: no be->clear() here -- that blank frame was the visible
         * "scroll flash".  repaint_all() overwrites cell by cell. */
        repaint_all();
    }
    if (bar_was) con_status_bar_reapply();   /* pin the IME bar to the new bottom */
    s_scroll_events++;                       /* v2.81: prompt-time re-verify */
}

/* Overwriting either half of a hanzi must erase BOTH halves. */
static void break_block(int x, int y) {
    if (x < 0 || x >= cols || y < 0 || y >= rows) return;
    int bx = x, w = 1;
    if (cells[y][x].flags == CELL_F_WIDE_R && x > 0 &&
        cells[y][x - 1].flags == CELL_F_WIDE_L) { bx = x - 1; w = 2; }
    else if (cells[y][x].flags == CELL_F_WIDE_L) w = 2;
    for (int i = 0; i < w; i++) {
        if (bx + i < cols) {
            cell_blank(&cells[y][bx + i]);
            paint(bx + i, y);
        }
    }
}

static void ensure_room(int wide) {
    int w = wide ? 2 : 1;
    if (cur_x + w > cols) { cur_x = 0; cur_y++; }
    while (cur_y >= rows) scroll_one();
}

static void cell_put_cp(uint32_t cp) {
    switch (cp) {
    case '\n':
        cur_x = 0; cur_y++;
        while (cur_y >= rows) scroll_one();
        break;
    case '\r': cur_x = 0; break;
    case '\b':
        if (cur_x > 0) {
            cur_x--;
            if (cells[cur_y][cur_x].flags == CELL_F_WIDE_R && cur_x > 0)
                cur_x--;
            break_block(cur_x, cur_y);
            cell_blank(&cells[cur_y][cur_x]);
            paint(cur_x, cur_y);
        }
        break;
    case '\t': {
        int nx = (cur_x + 4) & ~3;
        while (cur_x < nx) cell_put_cp(' ');
        return;                         /* recursion already syncs cursor */
    }
    default: {
        int wide = 0;
        /* v2.16: "is there a 16x16 glyph for this codepoint" is the sole
         * criterion for a double-width cell.  The old hardcoded
         * cp >= 0x1100 excluded CJK punctuation/symbols outside that
         * range and degraded them all to '?'.  It also let 0x80..0xFF
         * fall through to render_font_glyph(), whose basic table covers
         * only 0x20..0x7E -- an out-of-bounds read. */
        if (cp >= 0x80 && be->cjk && render_font_hz(cp)) wide = 1;
        else if (cp > 0x7E || cp < 0x20) cp = '?';
        ensure_room(wide);
        break_block(cur_x, cur_y);
        if (wide && cur_x + 1 < cols) break_block(cur_x + 1, cur_y);
        if (wide) {
            cell_set(&cells[cur_y][cur_x], cp, CELL_F_WIDE_L);
            cell_set(&cells[cur_y][cur_x + 1], 0, CELL_F_WIDE_R);
            if (be->mode == CON_MODE_TEXT) pending_wide = 1;
            else paint(cur_x, cur_y);
            cur_x += 2;
        } else {
            cell_set(&cells[cur_y][cur_x], cp, CELL_F_SINGLE);
            paint(cur_x, cur_y);
            cur_x++;
        }
        break;
    }
    }
    if (cur_x >= cols) { cur_x = 0; cur_y++; }
    while (cur_y >= rows) scroll_one();
    sync_cursor(0);
}

/* ---- UTF-8 -------------------------------------------------------------- */
static int utf8_feed(unsigned char b, uint32_t *out) {
    if (u_need == 0) {
        if (b < 0x80) { *out = b; return 1; }
        if ((b & 0xE0) == 0xC0) { u_cp = b & 0x1F; u_need = 1; return 0; }
        if ((b & 0xF0) == 0xE0) { u_cp = b & 0x0F; u_need = 2; return 0; }
        if ((b & 0xF8) == 0xF0) { u_cp = b & 0x07; u_need = 3; return 0; }
        *out = '?'; return 1;
    }
    if ((b & 0xC0) != 0x80) { u_need = 0; *out = '?'; return 1; }
    u_cp = (u_cp << 6) | (b & 0x3F);
    if (--u_need == 0) {
        *out = u_cp;
        if (u_cp > 0x10FFFFu || (u_cp >= 0xD800u && u_cp <= 0xDFFFu))
            *out = '?';
        return 1;
    }
    return 0;
}

void con_flush_utf8(void) {
    if (u_need) { u_need = 0; cell_put_cp('?'); }
}

/* Stateless single-codepoint decoder for positioned writes. */
static int utf8_one(const char *s, uint32_t *out) {
    const unsigned char *p = (const unsigned char *)s;
    uint32_t cp; int n;
    if (p[0] < 0x80)                    { cp = p[0]; n = 1; }
    else if ((p[0] & 0xE0) == 0xC0)    { cp = p[0] & 0x1F; n = 2; }
    else if ((p[0] & 0xF0) == 0xE0)    { cp = p[0] & 0x0F; n = 3; }
    else if ((p[0] & 0xF8) == 0xF0)    { cp = p[0] & 0x07; n = 4; }
    else { *out = '?'; return 1; }
    for (int i = 1; i < n; i++) {
        if (!p[i] || (p[i] & 0xC0) != 0x80) { *out = '?'; return i; }
        cp = (cp << 6) | (p[i] & 0x3F);
    }
    if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) cp = '?';
    *out = cp;
    return n;
}

/* ---- reflow: re-wrap into a differently sized 8x16 grid ---------------- */
static void tmp_shift(int n) {
    if (n <= 0) return;
    if (n > CON_MAX_ROWS) n = CON_MAX_ROWS;
    for (int y = n; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++)
            tmp_cells[y - n][x] = tmp_cells[y][x];
    for (int y = CON_MAX_ROWS - n; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++)
            cell_blank(&tmp_cells[y][x]);
}

static void reflow(int oc, int orow, int nc, int nrow) {
    if (oc > CON_MAX_COLS) oc = CON_MAX_COLS;
    if (orow > CON_MAX_ROWS) orow = CON_MAX_ROWS;
    if (nc > CON_MAX_COLS) nc = CON_MAX_COLS;
    if (nrow > CON_MAX_ROWS) nrow = CON_MAX_ROWS;
    for (int y = 0; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++)
            cell_blank(&tmp_cells[y][x]);

    int nx = 0, ny = 0;
    for (int y = 0; y < orow; y++) {
        for (int x = 0; x < oc; x++) {
            con_cell_t *c = &cells[y][x];
            if (c->flags == CELL_F_WIDE_R) continue;
            int w = (c->flags == CELL_F_WIDE_L) ? 2 : 1;
            if (nx + w > nc) { nx = 0; ny++; }
            if (ny >= nrow) { tmp_shift(ny - nrow + 1); ny = nrow - 1; }
            tmp_cells[ny][nx] = *c;
            tmp_cells[ny][nx].gslot = CELL_GSLOT_NONE;
            if (w == 2 && nx + 1 < nc) {
                if (x + 1 < oc) tmp_cells[ny][nx + 1] = cells[y][x + 1];
                else cell_blank(&tmp_cells[ny][nx + 1]);
                tmp_cells[ny][nx + 1].flags = CELL_F_WIDE_R;
                tmp_cells[ny][nx + 1].gslot = CELL_GSLOT_NONE;
            }
            nx += w;
        }
        nx = 0; ny++;
        if (ny >= nrow) { tmp_shift(ny - nrow + 1); ny = nrow - 1; }
    }
    for (int y = 0; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++)
            cells[y][x] = tmp_cells[y][x];
}

/* v2.66: heal callback registered with be_vbe24.  The pixel mouse sprite
 * is invisible to the dirty-cell tracker; after any non-paint LFB
 * mutation (pixel-shift scroll) the backend calls this with the sprite's
 * pixel rect so every covered cell is force-repainted from the grid. */
static void con_mc_dirty(int px, int py, int pw, int ph) {
    if (!be) return;
    int cw = be->cell_w > 0 ? be->cell_w : 8;
    int chh = be->cell_h > 0 ? be->cell_h : 16;
    int x0 = px / cw, x1 = (px + pw - 1) / cw;
    int y0 = py / chh, y1 = (py + ph - 1) / chh;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            if (x < 0 || x >= cols || y < 0 || y >= rows) continue;
            painted_valid[y][x] = 0;
            paint(x, y);
        }
}

/* T-2026-12-13-11：网格维度必须夹在静态容量内。
 * v24_apply_geom() 按 w/8 算列，1280x1024 → cols=160 > CON_MAX_COLS(100)；
 * 之后 paint()/con_mc_dirty() 以 x<cols 索引 cells[80][100]，会跨行错位写
 * （≥1920 宽时直接越出 .bss）。这里统一夹取，显示侧仍按 be->cols 绘制。 */
static void con_clamp_grid(void) {
    if (cols > CON_MAX_COLS) cols = CON_MAX_COLS;
    if (cols < 1) cols = 1;
    if (rows > CON_MAX_ROWS) rows = CON_MAX_ROWS;
    if (rows < 1) rows = 1;
}

static int switch_backend(render_be_t *nb) {
    render_be_t *old = be;
    int oc = cols, orow = rows;
    /* Shut the old hardware down FIRST: VBE's dispi disable must precede
     * a Mode 13h / text-mode register sequence, not follow it. */
    old->leave();
    if (nb->enter() != 0) {
        old->enter();                   /* restore the old mode */
        return CON_ENODEV;
    }
    reflow(oc, orow, nb->cols, nb->rows);
    be = nb;
    pf_be_record("switch");
    cols = be->cols;
    rows = be->rows;
    con_clamp_grid();
    extern void vbe24_set_mouse_dirty_cb(void (*cb)(int, int, int, int));
    vbe24_set_mouse_dirty_cb(nb == &be_vbe24 ? con_mc_dirty : 0);
    mouse_clamp((int)be->pixel_w, (int)be->pixel_h);
    saved_row_valid = 0;           /* bottom row changed size/position */
    saved2_valid = 0;
    dcx = dcy = -1;
    sb_view = 0;                   /* archive rows never match the new grid */
    redraw_all();
    if (cur_x > cols) cur_x = cols;
    if (cur_y >= rows) cur_y = rows - 1;
    sync_cursor(1);
    return 0;
}

/* ---- consent gate ------------------------------------------------------- */
static int con_ask_consent(int origin) {
    con_write("\n[display] Leaving graphics mode requires your consent.\n");
    if (origin == CON_ORIGIN_TASK)
        con_write("[display] A user program requested TEXT mode.\n");
    con_write("[display] Press Y to allow, any other key to deny: ");
    for (;;) {
        while (!kb_peek()) kb_wait_block();
        int k = kb_getkey();
        if (k == 'y' || k == 'Y') {
            con_write("Y\n[display] consent granted.\n");
            return 1;
        }
        if (k < 0) continue;
        con_write("\n[display] consent denied - mode unchanged.\n");
        return 0;
    }
}

/* ---- public API --------------------------------------------------------- */
void render_init(void) {
    clut_init();
    be = &be_text;
    pf_be_record("init");
    cols = be->cols; rows = be->rows;
    con_clamp_grid();
    cur_x = cur_y = 0;
    u_cp = 0; u_need = 0;
    blink_ticks = blink_phase = blink_pending = 0;
    render_busy = 0;
    pending_wide = 0;
    dcx = dcy = -1;
    s_fg_idx = CON_LIGHT_GREY; s_bg_idx = CON_BLACK; s_attrs = 0;
    s_fg_rgb = clut[s_fg_idx]; s_bg_rgb = clut[s_bg_idx];
    clear_bg = s_bg_rgb;
    /* Do NOT call be->enter() at boot: GRUB already set text mode 03. */
    for (int y = 0; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++) cell_blank(&cells[y][x]);
    be->clear(s_bg_rgb);
    sync_cursor(1);
    /* v2.61: default to dark theme so the first prompt has proper tokens */
    extern void con_apply_theme(int dark);
    con_apply_theme(1);
}

/* v2.72: repaint the WHOLE frame with the current palette background without
 * losing the text.  con_clear() blanks the cells too, so pal_apply_scheme()
 * could not use it; the result was a frame painted with the OLD background
 * (#0C0C0C) and cells painted with the NEW one -- the visible "font boxes /
 * leftover rectangle" complaint.  One be->clear() plus a full cell repaint
 * keeps the text and makes the backdrop and the cells the same colour. */
void con_repaint_frame(void) {
    if (!be) return;
    clear_bg = s_bg_rgb;
    be->clear(clear_bg);
    repaint_all();
}

/* v2.82 R1 P1-6: cells snapshot their fg/bg RGB when written, so after a
 * scheme switch the old rows keep the old role colours (bright green on the
 * new light background).  Walk the grid and re-map any colour that matches an
 * old role onto the corresponding new role; unknown colours (panels, inverse
 * video, selection) are left alone. */
void con_restamp_roles(const uint32_t *old_rgb, const uint32_t *new_rgb, int n) {
    if (!old_rgb || !new_rgb || n <= 0) return;
    for (int y = 0; y < CON_MAX_ROWS; y++) {
        for (int x = 0; x < CON_MAX_COLS; x++) {
            con_cell_t *c = &cells[y][x];
            for (int i = 0; i < n; i++) {
                if (c->fg == old_rgb[i]) {
                    c->fg = new_rgb[i];
                    c->fg_idx = render_quantize(c->fg);
                }
                if (c->bg == old_rgb[i]) {
                    c->bg = new_rgb[i];
                    c->bg_idx = render_quantize(c->bg);
                }
            }
        }
    }
}

void con_clear(void) {
    for (int y = 0; y < CON_MAX_ROWS; y++)
        for (int x = 0; x < CON_MAX_COLS; x++) cell_blank(&cells[y][x]);
    cur_x = cur_y = 0; u_need = 0;
    for (int i = 0; i < CON_TEXT_HZ_SLOTS; i++) hz_map[i] = 0;
    saved_row_valid = 0;
    saved2_valid = 0;
    dcx = dcy = -1;
    redraw_all();
    sync_cursor(1);
}

void con_putc(char c) { con_write_n(&c, 1, 1); }

void con_write(const char *s) {
    if (!s) return;
    int n = 0;
    while (s[n]) n++;
    con_write_n(s, n, 1);
}
void con_write_utf8(const char *s) { con_write(s); }

/* v2.73: CLI output indent.
 * The shell arms this right before a builtin runs and disarms right after, so
 * ONLY command output is affected -- the prompt, the banner, kernel logs and
 * full-screen TUI editors keep their exact layout.  While armed, every output
 * line that starts at column 0 gets two leading spaces; a wrapped line is a
 * continuation of the same logical line and is left flush. */
static int s_out_indent;                /* 0 = off (default) */
static int s_out_line_start = 1;        /* next printable char begins a line */

int con_out_indent_probe(void) { return s_out_indent * 10 + s_out_line_start; }

void con_set_out_indent(int on) {
    s_out_indent = on ? 1 : 0;
    s_out_line_start = 1;
}

void con_write_n(const char *s, int n, int final) {
    if (con_gui_owned) return;
    if (!s || n <= 0) {
        if (final) con_flush_utf8();
        render_flush();
        return;
    }
    for (int i = 0; i < n; i++) {
        uint32_t cp;
        if (!utf8_feed((unsigned char)s[i], &cp)) continue;
        if (cp == '\n' || cp == '\r') {
            s_out_line_start = 1;       /* next printable char opens a line */
        } else if (cp != '\b' && s_out_indent && s_out_line_start) {
            cell_put_cp(' ');
            cell_put_cp(' ');
            s_out_line_start = 0;
        } else if (cp != '\b') {
            s_out_line_start = 0;
        }
        cell_put_cp(cp);
    }
    if (final) con_flush_utf8();
    render_flush();
}

void con_set_style(uint8_t fi, uint8_t bi, uint8_t at) {
    s_fg_idx = fi; s_bg_idx = bi; s_attrs = at;
    s_fg_rgb = clut[fi]; s_bg_rgb = clut[bi];
}
void con_set_style_rgb(uint32_t fg, uint32_t bg, uint8_t at) {
    uint32_t old_bg = s_bg_rgb;
    s_fg_rgb = fg & 0x00FFFFFFu; s_bg_rgb = bg & 0x00FFFFFFu;
    s_fg_idx = render_quantize(s_fg_rgb);
    s_bg_idx = render_quantize(s_bg_rgb);
    s_attrs = at;
    /* v2.72 root-cause fix: cells snapshot their colours when they are
     * written (cell_blank/cell_set copy s_bg_rgb into c->bg).  Two
     * independent "background" sources existed -- the built-in theme canvas
     * (con_apply_theme's clut[0], #0A0E14) and the hive colour role
     * (Terminal\Colors\Background, #0C0C0C) applied later by the boot code.
     * Cells stamped under the first kept #0A0E14 while the frame was cleared
     * with the second, so only text-covered cells looked "themed" and the
     * rest kept the old canvas -- the user-visible artifact was exactly
     * "the background colour does not cover the whole screen".
     * Re-stamp every cell that still carries the previous default background,
     * so both agree again; callers repaint the frame afterwards. Cells with an
     * explicitly different background (panels, inverse video) are untouched. */
    if (old_bg != s_bg_rgb) {
        for (int y = 0; y < CON_MAX_ROWS; y++)
            for (int x = 0; x < CON_MAX_COLS; x++)
                if (cells[y][x].bg == old_bg) cells[y][x].bg = s_bg_rgb;
    }
}
void con_set_fg(uint8_t fi)     { s_fg_idx = fi; s_fg_rgb = clut[fi]; }
void con_set_fg_rgb(uint32_t c) { s_fg_rgb = c & 0x00FFFFFFu;
                                  s_fg_idx = render_quantize(s_fg_rgb); }
void con_set_bg_rgb(uint32_t c) { s_bg_rgb = c & 0x00FFFFFFu;
                                  s_bg_idx = render_quantize(s_bg_rgb); }
void con_set_attrs(uint8_t at)  { s_attrs = at; }
uint8_t con_get_fg(void)        { return s_fg_idx; }
uint8_t con_get_attrs(void)     { return s_attrs; }

/* v2.61: named colour tokens mapped to the dark / light palettes below.
 * The order MUST stay in sync with the two palette arrays. */
static const char * const token_names[] = {
    "canvas","surface","surfaceRaised","border","borderStrong",
    "text","textMuted","textDisabled",
    "accent","accentHover","focus","selectionBg",
    "success","warning","error","info","link",
    "diffAddBg","diffDelBg"
};
#define TOKEN_COUNT ((int)(sizeof(token_names)/sizeof(token_names[0])))

/* Dark theme (default) -- GitHub-inspired, cold-toned near-black canvas.
 * Light theme is g_light_tokens[]; switch via con_apply_theme(0). */
static uint32_t g_dark_tokens[TOKEN_COUNT] = {
    /* v2.62: high-contrast vivid dark -- deeper canvas, brighter text,
     * saturated accents so colours read clearly on the framebuffer. */
    CON_RGB(0x0A,0x0E,0x14), /* canvas          (deeper navy-black) */
    CON_RGB(0x14,0x1B,0x26), /* surface */
    CON_RGB(0x1E,0x28,0x36), /* surfaceRaised */
    CON_RGB(0x33,0x41,0x53), /* border */
    CON_RGB(0x4A,0x5B,0x70), /* borderStrong */
    CON_RGB(0xF2,0xF6,0xFC), /* text            (near-white, crisp) */
    CON_RGB(0xA2,0xAF,0xC2), /* textMuted       (brighter muted) */
    CON_RGB(0x6B,0x79,0x8F), /* textDisabled */
    CON_RGB(0x3D,0xB7,0xFF), /* accent          (vivid azure) */
    CON_RGB(0x69,0xCB,0xFF), /* accentHover */
    CON_RGB(0x36,0xE0,0xC8), /* focus           (vivid cyan-teal) */
    CON_RGB(0x1B,0x4A,0x7A), /* selectionBg */
    CON_RGB(0x3F,0xE0,0x7A), /* success         (vivid green) */
    CON_RGB(0xFF,0xC2,0x47), /* warning         (vivid amber) */
    CON_RGB(0xFF,0x53,0x68), /* error           (vivid red) */
    CON_RGB(0x4C,0xC8,0xFF), /* info */
    CON_RGB(0x5B,0x9D,0xFF), /* link */
    CON_RGB(0x14,0x3D,0x22), /* diffAddBg */
    CON_RGB(0x45,0x1B,0x24), /* diffDelBg */
};
static uint32_t g_light_tokens[TOKEN_COUNT] = {
    /* v2.62: high-contrast vivid light -- pure white surfaces, near-black
     * text, saturated accents for punchy readability. */
    CON_RGB(0xFF,0xFF,0xFF), /* canvas */
    CON_RGB(0xFB,0xFC,0xFE), /* surface */
    CON_RGB(0xEC,0xF1,0xF7), /* surfaceRaised */
    CON_RGB(0xC3,0xCF,0xDB), /* border */
    CON_RGB(0x9A,0xAA,0xBC), /* borderStrong */
    CON_RGB(0x0D,0x14,0x1E), /* text            (near-black) */
    CON_RGB(0x42,0x51,0x63), /* textMuted */
    CON_RGB(0x78,0x86,0x96), /* textDisabled */
    CON_RGB(0x02,0x5F,0xD6), /* accent          (vivid blue) */
    CON_RGB(0x01,0x48,0xA8), /* accentHover */
    CON_RGB(0x00,0x9A,0x88), /* focus           (vivid teal) */
    CON_RGB(0xCF,0xEC,0xFF), /* selectionBg */
    CON_RGB(0x0C,0x8A,0x38), /* success         (vivid green) */
    CON_RGB(0x8A,0x56,0x00), /* warning         (vivid amber-brown) */
    CON_RGB(0xC8,0x14,0x22), /* error           (vivid red) */
    CON_RGB(0x02,0x5F,0xD6), /* info */
    CON_RGB(0x02,0x5F,0xD6), /* link */
    CON_RGB(0xCE,0xFA,0xD9), /* diffAddBg */
    CON_RGB(0xFF,0xE1,0xE0), /* diffDelBg */
};

static uint32_t parse_hex_rgb(const char **pp);   /* fwd decl */

/* Parse 0..6 hex digits from *pp into a 24-bit RGB value (MSB-first).
 * Returns 0xFFFFFFFF on malformed input; *pp advances past consumed chars. */
static uint32_t parse_hex_rgb(const char **pp) {
    const char *p = *pp;
    uint32_t v = 0; int bits = 0;
    while (*p && bits < 6) {
        int d;
        if      (*p >= '0' && *p <= '9')      d = *p - '0';
        else if (*p >= 'a' && *p <= 'f')      d = *p - 'a' + 10;
        else if (*p >= 'A' && *p <= 'F')      d = *p - 'A' + 10;
        else break;
        v = (v << 4) | (uint32_t)d;
        bits++; p++;
    }
    if (bits == 6) v |= (v & 0xF00000u) ? 0 : 0x000000u;  /* keep as-is */
    *pp = p;
    return v;
}

/* Parse a colour string into RGB.  Handles "#RRGGBB", "RRGGBB", or any of
 * the named tokens above (case-insensitive, first-match prefix).
 * Returns 0 on success, -1 when the string is unrecognised. */
int con_parse_color(const char *s, uint32_t *out_rgb) {
    if (!s || !*s) return -1;
    const char *p = s;
    /* hex literal: optional '#', then exactly 6 hex digits */
    int has_hash = (*p == '#');
    if (has_hash) p++;
    if ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')) {
        uint32_t v = parse_hex_rgb(&p);
        int n = (int)(p - s);
        if ((has_hash ? n == 7 : n == 6) && v != 0xFFFFFFFFu) {
            *out_rgb = v & 0x00FFFFFFu;
            return 0;
        }
        return -1;
    }
    /* named token -- case-insensitive prefix match */
    for (int i = 0; i < TOKEN_COUNT; i++) {
        const char *t = token_names[i];
        const char *q = p;
        while (*t) {
            int ac = *q >= 'a' && *q <= 'z' ? *q - 32 : *q;
            int tc = *t >= 'a' && *t <= 'z' ? *t - 32 : *t;
            if (ac != tc) break;
            t++; q++;
        }
        if (*t == 0 && (*q == 0 || *q == ' ' || *q == ',')) {
            *out_rgb = g_dark_tokens[i];
            return 0;
        }
    }
    return -1;
}

/* v2.61: apply a full theme palette to entries 0..TOKEN_COUNT-1 + greys (16+32).
 * Also resets the default foreground/background style so e.g. switching from
 * dark -> light after boot looks correct immediately. */
void con_apply_theme(int dark) {
    uint32_t *pal = dark ? g_dark_tokens : g_light_tokens;
    for (int i = 0; i < TOKEN_COUNT; i++) clut[i] = pal[i];
    /* standard VGA entry mapping for backward compat:
     * 0=black canvas, 7=light grey text, 15=white, 8-14 reserved dim variants */
    clut[0]  = pal[0];      /* canvas bg       */
    clut[1]  = pal[9];      /* accent          */
    clut[2]  = pal[12];     /* success         */
    clut[3]  = pal[15];     /* info            */
    clut[4]  = pal[14];     /* error           */
    clut[5]  = pal[16];     /* link tint       */
    clut[6]  = pal[1];      /* surface warm    */
    clut[7]  = pal[5];      /* text bright     */
    clut[8]  = pal[6];      /* text muted dim  */
    clut[9]  = pal[10];     /* focus bright    */
    clut[10] = pal[2];      /* success bright  */
    clut[11] = pal[15];     /* info bright     */
    clut[12] = pal[14];     /* error bright    */
    clut[13] = pal[13];     /* warning bright  */
    clut[14] = pal[1];      /* accent bright   */
    clut[15] = pal[7];      /* white / pure bg */
    /* extended greys (16..255): linear ramp from surface to near-white */
    for (int i = 16; i < 256; i++) {
        uint8_t g = (uint8_t)((i - 16) * 220 / 239);
        uint32_t base = dark ? CON_RGB(30, 33, 40) : CON_RGB(240, 242, 245);
        clut[i] = CON_RGB(
            (uint8_t)((CON_RGB_R(base) + g) & 0xFF),
            (uint8_t)((CON_RGB_G(base) + g) & 0xFF),
            (uint8_t)((CON_RGB_B(base) + g) & 0xFF));
    }
    clear_bg = s_bg_rgb = clut[s_bg_idx];
    be->clear(s_bg_rgb);
}

int con_set_palette(uint8_t idx, uint32_t rgb) {
    clut[idx] = rgb & 0x00FFFFFFu;
    if (be->set_palette) be->set_palette(idx, clut[idx]);
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) {
            if (cells[y][x].fg_idx == idx) cells[y][x].fg = clut[idx];
            if (cells[y][x].bg_idx == idx) cells[y][x].bg = clut[idx];
        }
    redraw_all();
    return 0;
}
uint32_t con_palette(uint8_t idx) { return clut[idx]; }

void con_move_cursor(void) { sync_cursor(1); }

void con_set_cursor(uint8_t x, uint8_t y) {
    if ((int)x >= cols) x = (uint8_t)(cols - 1);
    if ((int)y >= rows) y = (uint8_t)(rows - 1);
    cur_x = x; cur_y = y;
    /* Keep dcx/dcy so sync_cursor() erases the OLD cursor position.
     * Resetting them to -1 left the previous cursor painted on screen --
     * the T51 line editor hit this as a stray cursor after every edit and
     * after each newline. */
    sync_cursor(1);
}

void con_get_cursor(int *x, int *y) {
    if (x) *x = cur_x;
    if (y) *y = cur_y;
}

/* v2.60: snap cursor to bottom-left of live grid. Used after exiting
 * an explicit scrollback view so the terminal cursor doesn't jump around
 * when wheel scrolling stops or the user starts typing again. */
void con_reset_cursor(void) {
    if (!be) return;
    cur_x = 0;
    cur_y = rows - 1;
    dcx = dcy = -1;
    sync_cursor(1);
}

/* v2.60: suppress per-char cursor repaint during high-frequency output */
void con_suppress_cursor(int on) {
    display_suppress_cursor = on ? 1 : 0;
}
void con_unsuppress_cursor(void) {
    display_suppress_cursor = 0;
    /* Snap cursor to its real position — paint() will handle any
     * movement since the suppression started. */
    if (be && be->draw_cursor) {
        if (dcx >= 0) paint(dcx, dcy);
        paint(cur_x, cur_y);
        dcx = cur_x; dcy = cur_y;
    } else if (be && be->set_cursor) {
        be->set_cursor(cur_x, cur_y);
    }
}

void con_putc_at(uint8_t x, uint8_t y, char c) {
    if ((int)x >= cols || (int)y >= rows) return;
    break_block(x, y);
    cell_set(&cells[y][x], (unsigned char)c, CELL_F_SINGLE);
    paint(x, y);
}
void con_write_at(uint8_t x, uint8_t y, const char *s) {
    if (!s) return;
    while (*s && (int)x < cols) con_putc_at(x++, y, *s++);
}

void con_write_at_utf8(uint8_t x, uint8_t y, const char *s) {
    if (!s) return;
    int cx = x, cy = y;
    while (*s && cx < cols && cy < rows) {
        uint32_t cp;
        int used = utf8_one(s, &cp);
        s += used;
        int wide = 0;
        /* v2.16: glyph-table driven, see cell_put_cp() above. */
        if (cp >= 0x80 && be->cjk && render_font_hz(cp)) wide = 1;
        else if (cp > 0x7E || cp < 0x20) cp = '?';
        int w = wide ? 2 : 1;
        if (cx + w > cols) break;
        break_block(cx, cy);
        if (w == 2) break_block(cx + 1, cy);
        cell_set(&cells[cy][cx], cp,
                 wide ? CELL_F_WIDE_L : CELL_F_SINGLE);
        if (w == 2) cell_set(&cells[cy][cx + 1], 0, CELL_F_WIDE_R);
        if (be->mode == CON_MODE_TEXT && wide) pending_wide = 1;
        else paint(cx, cy);
        cx += w;
    }
    render_flush();
}

/* ---- transient status bar ------------------------------------------------
 * The IME needs a candidate line without permanently eating a console
 * row.  We keep a verbatim copy of the bottom row and put it back when
 * the composition ends.  Only the inverse attribute is changed, so a
 * text-mode font-slot rebuild (redraw_all) cannot repaint the screen in
 * the bar's colours. */
void con_status_bar(const char *s) { con_status_bar_at(rows - 1, s); }

void con_status_bar_at(int row, const char *s) {
    if (!s) return;
    if (row < 0 || row >= rows) return;
    /* Only one bar at a time: if the bar moved (IME following the input
     * line), put the previous row back before borrowing the new one. */
    if (saved_row_valid && row != saved_row_index) con_status_bar_off();
    if (!saved_row_valid) {
        for (int x = 0; x < cols; x++) saved_row[x] = cells[row][x];
        saved_row_valid = 1;
        saved_row_index = row;
    }
    uint8_t old_attrs = s_attrs;
    s_attrs |= CON_ATTR_INVERSE;
    for (int x = 0; x < cols; x++) cell_blank(&cells[row][x]);
    con_write_at_utf8(0, (uint8_t)row, s);
    s_attrs = old_attrs;
    for (int x = 0; x < cols; x++) paint(x, row);
    sync_cursor(1);
}

/* v2.76: the IME bar is painted INTO the bottom two cell rows (their old
 * content is stashed and restored by con_status_bar_off).  Any grid move --
 * one output line, a wheel/PgUp viewport jump, a resize -- shifts those rows
 * up, so the candidate bar used to travel with the text ("滚动时候选框跟着
 * 滚").  con_status_bar_reapply() puts it back at the new bottom. */
/* v2.76: `bar_active` means "the IME bar has text to re-pin", NOT "it is
 * currently painted"; con_status_bar_off() clears the painted state but must
 * keep the text, otherwise the reapply that follows a scroll has nothing to
 * draw and the bar simply disappears.  Turning the IME off goes through
 * con_status_bar_forget(), which drops the text as well. */
void con_status_bar_forget(void) {
    bar_active = 0;
    con_status_bar_off();
}

void con_status_bar_reapply(void) {
    if (!bar_active) return;
    char s1[CON_MAX_COLS + 2], s2[CON_MAX_COLS + 2];
    int i;
    for (i = 0; bar_s1[i] && i < CON_MAX_COLS; i++) s1[i] = bar_s1[i];
    s1[i] = 0;
    for (i = 0; bar_s2[i] && i < CON_MAX_COLS; i++) s2[i] = bar_s2[i];
    s2[i] = 0;
    con_status_bar2(s1, s2);
}

/* v2.58: fixed two-row IME area.  `sep` paints the separator row (rows-2)
 * -- an empty string fills the whole row with '-' (U+2500 has no glyph in
 * the built-in font; scheme A of ime-plan 3.1.2).  `cand` paints the
 * candidate row (rows-1).  Original cells of BOTH rows are saved once
 * and put back verbatim by con_status_bar_off(). */
static void invalidate_row(int y) {
    if (y < 0 || y >= rows) return;
    for (int x = 0; x < cols; x++) painted_valid[y][x] = 0;
}

void con_status_bar2(const char *sep, const char *cand) {
    if (!be || rows < 2) return;
    con_status_bar_off();                 /* release a legacy single bar */
    {
        int i = 0;
        for (const char *q = sep; q && *q && i < CON_MAX_COLS; q++) bar_s1[i++] = *q;
        bar_s1[i] = 0;
        i = 0;
        for (const char *q = cand; q && *q && i < CON_MAX_COLS; q++) bar_s2[i++] = *q;
        bar_s2[i] = 0;
        bar_active = 1;
    }
    int r1 = rows - 2, r2 = rows - 1;
    if (!saved2_valid) {
        for (int x = 0; x < cols; x++) {
            saved2[0][x] = cells[r1][x];
            saved2[1][x] = cells[r2][x];
        }
        saved2_valid = 1;
    }
    /* Drop the dirty-cell cache for both borrowed rows: a repaint that
     * shrinks the previous wide CJK block to a short ASCII line must not
     * leave stale halves on screen. */
    invalidate_row(r1);
    invalidate_row(r2);
    uint8_t old_attrs = s_attrs;
    s_attrs |= CON_ATTR_INVERSE;
    for (int x = 0; x < cols; x++) cell_blank(&cells[r1][x]);
    if (sep && *sep) {
        con_write_at_utf8(0, (uint8_t)r1, sep);
    } else {
        char dash[CON_MAX_COLS + 1];
        for (int x = 0; x < cols; x++) dash[x] = '-';
        dash[cols] = 0;
        con_write_at((uint8_t)0, (uint8_t)r1, dash);
    }
    for (int x = 0; x < cols; x++) cell_blank(&cells[r2][x]);
    if (cand && *cand) con_write_at_utf8(0, (uint8_t)r2, cand);
    s_attrs = old_attrs;
    for (int x = 0; x < cols; x++) { paint(x, r1); paint(x, r2); }
    render_flush();
    sync_cursor(1);
}

void con_status_bar_off(void) {
    if (saved2_valid) {
        int r1 = rows - 2, r2 = rows - 1;
        if (r1 < 0) r1 = 0;
        for (int x = 0; x < cols; x++) {
            cells[r1][x] = saved2[0][x];
            cells[r2][x] = saved2[1][x];
        }
        saved2_valid = 0;
        if (be->mode == CON_MODE_TEXT) redraw_all();  /* rebuild CJK slots */
        else for (int x = 0; x < cols; x++) { paint(x, r1); paint(x, r2); }
    }
    if (!saved_row_valid) { sync_cursor(1); return; }
    int row = saved_row_index >= 0 ? saved_row_index : rows - 1;
    for (int x = 0; x < cols; x++) cells[row][x] = saved_row[x];
    saved_row_valid = 0;
    saved_row_index = -1;
    if (be->mode == CON_MODE_TEXT) redraw_all();  /* reassign font slots */
    else for (int x = 0; x < cols; x++) paint(x, row);
    sync_cursor(1);
}

/* ---- v2.21 T51: scrollback viewer --------------------------------------
 * The archived rows are only ever PAINTED; the live grid is restored from
 * sb_live when the offset returns to 0.  No output is produced while the
 * viewer is active, so scroll_one() cannot corrupt the archive. */
static void sb_repaint(void) {
    if (be->mode == CON_MODE_TEXT) redraw_all();   /* rebuild CJK slots */
    else for (int y = 0; y < rows; y++)
             for (int x = 0; x < cols; x++) paint(x, y);
    sync_cursor(1);
}

/* Linear viewport over the line sequence (oldest -> newest):
 *   arch[sb_count-1] ... arch[1] arch[0]  live[0] ... live[rows-1]
 * arch[0] is the most recently archived row; live[] is the verbatim live
 * snapshot taken when the viewer was first entered.  At offset v the window
 * holds rows v-1..0 from the archive followed by live rows 0..rows-1-v.
 *
 * A step moves the whole viewport by ONE row: the grid shifts by row memmove
 * and only the newly filled edge row is sourced from the sequence.  There is
 * no full-screen blank and no constant hint bar. */

/* Copy archive row j (0 = newest archived) into cell row y. */
static void sb_row_to_cell(int y, int j) {
    int k = (sb_head - 1 - j + CON_SB_ROWS * 2) % CON_SB_ROWS;
    for (int x = 0; x < cols && x < CON_MAX_COLS; x++) {
        con_cell_t *c = &cells[y][x];
        c->cp     = SB_ROW(k)[x].cp;
        c->fg_idx = SB_ROW(k)[x].fg_idx;
        c->bg_idx = SB_ROW(k)[x].bg_idx;
        c->attrs  = SB_ROW(k)[x].attrs;
        c->flags  = SB_ROW(k)[x].flags;
        c->fg     = render_clut(c->fg_idx);
        c->bg     = render_clut(c->bg_idx);
        c->gslot  = CELL_GSLOT_NONE;
    }
}

/* Copy live snapshot row ly into cell row y. */
static void sb_live_to_cell(int y, int ly) {
    if (y < 0 || y >= rows) return;
    if (ly < 0) ly = 0;
    if (ly >= CON_MAX_ROWS) ly = CON_MAX_ROWS - 1;
    for (int x = 0; x < cols; x++) cells[y][x] = sb_live[ly][x];
}

/* Fill grid row y from whichever sequence line belongs to view v.  The
 * row's dirty tracker is invalidated so paint() actually draws the new
 * content (otherwise it matches the previously painted row and skips). */
static void sb_fill_row(int y, int v) {
    if (v - y > 0) {
        sb_row_to_cell(y, v - y - 1);
    } else {
        sb_live_to_cell(y, y - v);
    }
    for (int x = 0; x < cols; x++) painted_valid[y][x] = 0;
}

static void sb_paint_row(int y) {
    for (int x = 0; x < cols; x++) paint(x, y);
}

/* v2.76: BULK viewport move.  The old code walked the view one row at a
 * time (sb_step_older/sb_step_newer), and EVERY step shifted the whole cell
 * grid and repainted all rows with the dirty trackers cleared.  A single
 * PgUp is rows-1 = 35 steps and one wheel notch is up to 24, so one key
 * press cost 24..35 full-screen repaints -- the "wheel scrolling is very
 * laggy" symptom.  The viewport is now rebuilt in one pass: set sb_view,
 * refill every grid row from the archive/live sequence, repaint once.  The
 * result on screen is identical, the cost is O(rows*cols) per EVENT instead
 * of per ROW, and the transformation stays exactly invertible (returning to
 * sb_view == 0 reproduces the live grid byte for byte). */
int con_scrollback(int delta) {
    int want = sb_view + delta;
    if (want < 0) want = 0;
    if (want > sb_count) want = sb_count;
    if (want == sb_view) return sb_view;

    if (sb_view == 0 && want > 0)
        for (int y = 0; y < rows; y++)
            for (int x = 0; x < cols; x++) sb_live[y][x] = cells[y][x];

    int bar_was = bar_active;
    if (bar_was) con_status_bar_off();      /* the bar rows are viewport rows */
    sb_view = want;
    for (int y = 0; y < rows; y++) sb_fill_row(y, sb_view);
    for (int y = 0; y < rows; y++) sb_paint_row(y);
    if (bar_was) con_status_bar_reapply();
    if (sb_view == 0) con_reset_cursor();   /* cursor stays at bottom */
    else sync_cursor(1);
    return sb_view;
}

int  con_scrollback_view(void) { return sb_view; }
void con_scrollback_reset(void) {
    if (!sb_view) return;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) cells[y][x] = sb_live[y][x];
    sb_view = 0;
    con_reset_cursor();         /* v2.61: cursor stays at bottom after quit */
    sb_repaint();
}

/* ---- v2.25: input-line anchoring + adjustable glyph scale ---------------- */

/* Scroll (with archive) until the cursor row is the middle row.  The
 * shell calls this before printing each prompt: output pushes the input
 * line down, and the next prompt re-centres it -- like a modern full-
 * screen terminal keeping the active line mid-viewport. */
void con_scroll_anchor(void) {
    if (!be) return;
    int mid = rows / 2;
    int guard = rows;               /* scroll_one() always decrements cur_y */
    while (cur_y > mid && guard-- > 0) scroll_one();
    sync_cursor(1);
}

/* v2.66: scroll the live grid up by exactly n rows (each archived to
 * scrollback).  The line editor uses this when a wrapped command line
 * grows past the bottom edge. */
void con_scroll_up(int n) {
    if (!be || n <= 0) return;
    while (n-- > 0) scroll_one();
}

static int vbe24_scale(void) {
    /* Mirrors be_vbe24's current glyph scale via its cell height. */
    if (be_vbe24.cell_h == 8)  return 0;
    if (be_vbe24.cell_h == 32) return 2;
    return 1;
}

int con_get_cell_scale(void) {
    return vbe24_scale();
}

int con_set_cell_size(int s) {
    if (!be) return CON_ENOSYS;
    if (be != &be_vbe24 || !be->set_scale) return CON_ENOSYS;
    if (s < 0 || s > 2) return CON_EINVAL;
    if (vbe24_scale() == s && cols == be->cols && rows == be->rows)
        return 0;
    int oc = cols, orow = rows;
    if (be->set_scale(s) != 0) return CON_ENODEV;
    reflow(oc, orow, be->cols, be->rows);
    cols = be->cols;
    rows = be->rows;
    con_clamp_grid();
    saved_row_valid = 0;
    saved2_valid = 0;
    dcx = dcy = -1;
    sb_view = 0;
    redraw_all();
    if (cur_x > cols) cur_x = cols;
    if (cur_y >= rows) cur_y = rows - 1;
    sync_cursor(1);
    return 0;
}

int con_screen_push(void) {
    if (ui_backup_valid) return -1;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) ui_backup[y][x] = cells[y][x];
    ui_backup_cur_x = cur_x; ui_backup_cur_y = cur_y;
    ui_backup_valid = 1;
    return 0;
}

int con_screen_pop(void) {
    if (!ui_backup_valid) return -1;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < cols; x++) cells[y][x] = ui_backup[y][x];
    cur_x = ui_backup_cur_x; cur_y = ui_backup_cur_y;
    if (cur_x >= cols) cur_x = cols - 1;
    if (cur_y >= rows) cur_y = rows - 1;
    ui_backup_valid = 0;
    saved_row_valid = 0; saved_row_index = -1;
    saved2_valid = 0;
    dcx = dcy = -1;
    redraw_all();
    sync_cursor(1);
    return 0;
}

int con_get_mode(void) { return be->mode; }
int con_cols(void)     { return cols; }
int con_rows(void)     { return rows; }
const char *con_backend_name(void) { return be->name; }
struct render_be *con_backend(void) { return be; }
const char *con_mode_name(int m) {
    if (m == CON_MODE_TEXT) return "text";
    if (m == CON_MODE_GFX)  return "graphics (8bpp indexed)";
    if (m == CON_MODE_VBE)  return "vbe (32bpp truecolour)";
    if (m == CON_MODE_VBE24) return "vbe24 (24bpp truecolour, drawable)";
    return "unknown";
}

int con_info(int what) {
    switch (what) {
    case CON_INFO_MODE:        return be->mode;
    case CON_INFO_COLS:        return cols;
    case CON_INFO_ROWS:        return rows;
    case CON_INFO_COLORS:      return (int)be->colors;
    case CON_INFO_ATTRS:       return be->attr_mask;
    case CON_INFO_PIXEL_W:     return be->pixel_w;
    case CON_INFO_PIXEL_H:     return be->pixel_h;
    case CON_INFO_BPP:         return be->bpp;
    case CON_INFO_CJK:         return be->cjk;
    case CON_INFO_HZ_COUNT:    return (int)render_font_hz_count();
    case CON_INFO_CELL_W:      return be->cell_w ? (int)be->cell_w : CON_CELL_W;
    case CON_INFO_CELL_H:      return be->cell_h ? (int)be->cell_h : CON_CELL_H;
    case CON_INFO_BLINK:       return 1;
    case CON_INFO_SCROLL_FAST: return be->scroll ? 1 : 0;
    case CON_INFO_WC:          return be->wc_mode;
    case CON_INFO_HW_SCROLL:   return be->hw_scroll;
    case CON_INFO_CELLS_DRAWN: return (int)(stat_drawn & 0x7FFFFFFFu);
    case CON_INFO_CELLS_SKIPPED: return (int)(stat_skipped & 0x7FFFFFFFu);
    case CON_INFO_CELL_SCALE:  return vbe24_scale();
    default:                   return CON_ENOSYS;
    }
}

int con_request_mode(int mode, int origin) {
    (void)origin;                       /* consent is mandatory for all */
    if (mode != CON_MODE_TEXT && mode != CON_MODE_GFX &&
        mode != CON_MODE_VBE && mode != CON_MODE_VBE24) return CON_EINVAL;
    if (mode == be->mode) return 0;
    if (mode == CON_MODE_TEXT) {
        if (!con_ask_consent(origin)) return CON_EACCES;
        return switch_backend(&be_text);
    }
    if (mode == CON_MODE_GFX)   return switch_backend(&be_gfx);
    if (mode == CON_MODE_VBE24) return switch_backend(&be_vbe24);
    return switch_backend(&be_vbe);
}

int con_force_text(void) {
    if (be->mode != CON_MODE_TEXT) switch_backend(&be_text);
    return 0;
}

/* v2.83 R16 P1：先落回文本再进 VBE24，等价于一次干净的"重新探测模式"。 */
int con_reenter_graphics(void) {
    con_force_text();
    return con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE);
}

void con_diag(void) { if (be->diag) be->diag(); }

/* ---- v2.57: mouse glue (selection / wheel / paste) ---------------------- */

static void sel_box(int *x0, int *y0, int *x1, int *y1) {
    *x0 = sel_ax < sel_cx ? sel_ax : sel_cx;
    *x1 = sel_ax < sel_cx ? sel_cx : sel_ax;
    *y0 = sel_ay < sel_cy ? sel_ay : sel_cy;
    *y1 = sel_ay < sel_cy ? sel_cy : sel_ay;
}

static int sel_at(int x, int y) {
    if (!sel_valid) return 0;
    int x0, y0, x1, y1;
    sel_box(&x0, &y0, &x1, &y1);
    return x >= x0 && x <= x1 && y >= y0 && y <= y1;
}

static void sel_repaint_box(int x0, int y0, int x1, int y1) {
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++)
            if (x >= 0 && x < cols && y >= 0 && y < rows) {
                /* Force the dirty tracker to drop its cached appearance: the
                 * selection inverse swaps fg/bg at draw time, so a plain
                 * cell-content comparison would wrongly skip the repaint. */
                painted_valid[y][x] = 0;
                paint(x, y);
            }
}

static void sel_clear(void) {
    if (!sel_valid) return;
    int x0, y0, x1, y1;
    sel_box(&x0, &y0, &x1, &y1);
    sel_valid = 0; sel_dragging = 0;
    sel_repaint_box(x0, y0, x1, y1);
}

static void cell_of_pixel(int px, int py, int *cx, int *cy) {
    int cw = be->cell_w ? (int)be->cell_w : 8;
    int ch = be->cell_h ? (int)be->cell_h : 16;
    int x = px / cw, y = py / ch;
    if (x < 0) x = 0;
    if (x >= cols) x = cols - 1;
    if (y < 0) y = 0;
    int ymax = rows - 3;                 /* bottom two rows: IME bar */
    if (ymax < 0) ymax = 0;
    if (y > ymax) y = ymax;
    *cx = x; *cy = y;
}

static int utf8_encode_cp(uint32_t cp, uint8_t *out) {
    if (cp < 0x80) { out[0] = (uint8_t)cp; return 1; }
    if (cp < 0x800) {
        out[0] = (uint8_t)(0xC0 | (cp >> 6));
        out[1] = (uint8_t)(0x80 | (cp & 0x3F)); return 2;
    }
    if (cp < 0x10000) {
        out[0] = (uint8_t)(0xE0 | (cp >> 12));
        out[1] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
        out[2] = (uint8_t)(0x80 | (cp & 0x3F)); return 3;
    }
    out[0] = (uint8_t)(0xF0 | (cp >> 18));
    out[1] = (uint8_t)(0x80 | ((cp >> 12) & 0x3F));
    out[2] = (uint8_t)(0x80 | ((cp >> 6) & 0x3F));
    out[3] = (uint8_t)(0x80 | (cp & 0x3F)); return 4;
}

static void sel_serialize(void) {
    if (!sel_valid) return;
    int x0, y0, x1, y1;
    sel_box(&x0, &y0, &x1, &y1);
    uint8_t buf[CLIP_CAP];
    int n = 0;
    for (int y = y0; y <= y1; y++) {
        if (y > y0 && n < CLIP_CAP - 1) buf[n++] = '\n';
        int col0 = (y == y0) ? x0 : 0;
        int col1 = (y == y1) ? x1 : cols - 1;
        uint8_t rowtext[CON_MAX_COLS * 4];
        int rn = 0;
        for (int x = col0; x <= col1; x++) {
            con_cell_t *c = &cells[y][x];
            if (c->flags == CELL_F_WIDE_R) continue;
            uint32_t cp = c->cp;
            if (cp == 0) { rowtext[rn++] = ' '; continue; }
            uint8_t tmp[4];
            int k = utf8_encode_cp(cp, tmp);
            for (int i = 0; i < k && rn < (int)sizeof(rowtext); i++)
                rowtext[rn++] = tmp[i];
        }
        while (rn > 0 && rowtext[rn - 1] == ' ') rn--;
        for (int i = 0; i < rn && n < CLIP_CAP - 1; i++) buf[n++] = rowtext[i];
    }
    clip_set(buf, n);
}

void con_mouse_poll(void) {
#ifdef CATOS_PF_AB_MOUSE
    return;   /* A/B: 短路鼠标轮询路径（diag，默认关） */
#endif
    /* PF:MC2：入口无条件观测 be/cur/own/ret（b38: 改为编译开关，默认关闭——
     * 每次鼠标轮询都 ser_write 会阻塞 COM1 把 GUI 拖死）。 */
#ifdef CATOS_PF_MC2_TRACE
    {
        extern char _bss_end[];
        uint32_t be_p = (uint32_t)(uintptr_t)be;
        uint32_t fn = (be ? (uint32_t)(uintptr_t)be->mouse_cursor : 0u);
        int valid = (be != 0 && pf_be_valid(be));
        ser_write("PF:MC2 be="); ser_hex("", be_p);
        ser_write(" cur="); ser_hex("", fn);
        ser_write(" own="); ser_hex("", (uint32_t)con_gui_owned);
        ser_write(" ret="); ser_hex("", (uint32_t)__builtin_return_address(0));
        ser_write(" glo="); ser_hex("", g_be_guard_lo);
        ser_write(" ghi="); ser_hex("", g_be_guard_hi);
        if (!valid) ser_write(" BAD-BE");
        if (fn && (fn < 0x1000000u || fn >= (uint32_t)_bss_end)) ser_write(" BAD-cur");
        if (g_be_guard_lo != 0xBE110C01u || g_be_guard_hi != 0xBE110C02u)
            ser_write(" GUARD-CLOBBER");
        ser_write("\n");
    }
#endif
    if (con_gui_owned) return;   /* 事件留给 gui_pump_input */
    mouse_event_t e;
    while (mouse_poll_event(&e)) {
#ifdef CATOS_PF_AB_MOUSE_LOOP
        return;   /* A/B e: 拿到事件即返回，不进 dispatch（diag，默认关） */
#endif
        /* Software pixel cursor: only the drawable gfx24 back-end hooks
         * this; text mode draws no mouse cursor (wheel still scrolls). */
        if (be->mouse_cursor) be->mouse_cursor(e.x, e.y, 1);

        /* Button edges first, so a wheel packet that also carries a button
         * change is not swallowed by the wheel branch. */
        if (e.changed & MOUSE_BTN_MID && (e.down & MOUSE_BTN_MID)) {
#ifndef CATOS_PF_AB_PASTE
            if (paste_hook && !clip_empty()) paste_hook(clip_get(), clip_len());
            else                              paste_pending = 1;
#endif
        }
        if (e.changed & MOUSE_BTN_RIGHT && (e.down & MOUSE_BTN_RIGHT)) {
            sel_clear();
            continue;
        }
#ifndef CATOS_PF_AB_SEL
        if (e.changed & MOUSE_BTN_LEFT) {
            int cx, cy;
            cell_of_pixel(e.x, e.y, &cx, &cy);
            if (e.down & MOUSE_BTN_LEFT) {
                int ox0, oy0, ox1, oy1;
                if (sel_valid) sel_box(&ox0, &oy0, &ox1, &oy1);
                else { ox0 = oy0 = ox1 = oy1 = -1; }
                sel_ax = sel_cx = cx;
                sel_ay = sel_cy = cy;
                sel_valid = 1; sel_dragging = 1;
                if (ox0 >= 0) sel_repaint_box(ox0, oy0, ox1, oy1);
                sel_repaint_box(cx, cy, cx, cy);
            } else {
                sel_dragging = 0;
                if (sel_valid) sel_serialize();
            }
            continue;
        }
#endif

        if (e.dz) {
            /* 3 lines per notch; delta > 0 = older history. */
            con_scrollback(e.dz > 0 ? 3 : -3);
            continue;
        }

#ifndef CATOS_PF_AB_SEL
        if (sel_dragging) {
            int cx, cy;
            cell_of_pixel(e.x, e.y, &cx, &cy);
            if (cx != sel_cx || cy != sel_cy) {
                int ox0, oy0, ox1, oy1;
                sel_box(&ox0, &oy0, &ox1, &oy1);
                sel_cx = cx; sel_cy = cy;
                sel_repaint_box(ox0, oy0, ox1, oy1);
                sel_repaint_box(cx, cy, cx, cy);
            }
        }
#endif
    }
    PF_RAG(con_mouse_poll);
}

int con_mouse_paste_taken(void) {
    int v = paste_pending;
    paste_pending = 0;
    return v;
}

void con_set_paste_hook(con_paste_fn fn) {
    paste_hook = fn;
    if (!fn) { paste_pending = 0; return; }
    if (paste_pending && !clip_empty()) {
        paste_pending = 0;
        paste_hook(clip_get(), clip_len());
    }
}

void con_mouse_state(int *x, int *y, uint8_t *buttons) {
    mouse_get_state(x, y, buttons);
}

int con_selection_nonempty(void) { return sel_valid && !clip_empty(); }
