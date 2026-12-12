/*
 * icons.c -- cap2 内置单色图标（16 档位图；≥24px 块 2× 放大到 32 档）+ tint 着色。
 *
 * 图标号（b->icon）：0 menu / 1 search / 2 settings / 3 file / 4 folder /
 * 5 warn / 6 info / 7 close / 8 catos（CatOS 猫头 logo，品牌）/ 9 image（画框+山形）。
 * 12 起为内置 GUI 应用专用槽（见 gui_app_icon，tokens.h）：notepad/files/browser/
 * terminal/calc/taskmgr/canvas/installer。tint_role：0=不自着色(走 fg) 1=fg 2=bg
 * 3=accent 4=border。逐像素经 blk_cov 覆盖率混合。
 *
 * 位图存储：20 图标 × 16 行 × 16bit = 640B 静态，未越 4KiB 红线。
 */
#include "gui/block.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "gfx24.h"

/* 每行 16 位：col c 对应位 (15-c)。 */
static const uint16_t ICON_GLYPH[ICON_APP_MAX][16] = {
    /* 0 menu：三条横杠 */
    { 0x0000,0x0000,0x0000,0x0000,
      0xFFF8,0x0000,0x0000,0xFFF8,
      0x0000,0x0000,0xFFF8,0x0000,
      0x0000,0xFFF8,0x0000,0x0000 },
    /* 1 search：圆 + 斜柄 */
    { 0x0000,0x0000,0x0000,0x0000,
      0x03C0,0x07E0,0x07E0,0x07E0,
      0x07E0,0x07E0,0x03C0,0x0010,
      0x0008,0x0004,0x0000,0x0000 },
    /* 2 settings：三条滑杆 + 滑块 */
    { 0x0000,0x0000,0x0000,0x0000,
      0x3FFC,0x0600,0x0000,0x3FFC,
      0x0300,0x0000,0x3FFC,0x0300,
      0x0000,0x0000,0x0000,0x0000 },
    /* 3 file：文档轮廓 */
    { 0x0000,0x0000,0x0000,0x07E0,
      0x0810,0x07E0,0x0810,0x0810,
      0x0810,0x0810,0x0810,0x07E0,
      0x0000,0x0000,0x0000,0x0000 },
    /* 4 folder：文件夹 */
    { 0x0000,0x0000,0x0000,0x0000,
      0x0F00,0xFFF8,0x1008,0x1008,
      0x1008,0x1008,0x1008,0xFFF8,
      0x0000,0x0000,0x0000,0x0000 },
    /* 5 warn：三角 + 感叹号 */
    { 0x0000,0x0000,0x0000,0x0080,
      0x01C0,0x01C0,0x03E0,0x0080,
      0x0080,0x0080,0x0080,0x07F0,
      0x0000,0x0000,0x0000,0x0000 },
    /* 6 info：圆 i */
    { 0x0000,0x0000,0x0000,0x0000,
      0x03E0,0x07F0,0x0080,0x07F0,
      0x0080,0x0080,0x0080,0x07F0,
      0x03E0,0x0000,0x0000,0x0000 },
    /* 7 close：X */
    { 0x0000,0x0000,0x0000,0x0000,
      0x0810,0x0420,0x0240,0x0180,
      0x0180,0x0240,0x0420,0x0810,
      0x0000,0x0000,0x0000,0x0000 },
    /* 8 catos：猫头（CatOS_Logo_Pixel 16×16，bit15=col0） */
    { 0x0000,0x0240,0x0660,0x0FF0,
      0x17E8,0x3BDC,0x7C3E,0xFDFF,
      0xFDFF,0x7C3E,0x3BDC,0x17E8,
      0x0FF0,0x07E0,0x03C0,0x0180 },
    /* 9 image：画框 + 山形（v2.83 桌面/资源管理器共用条目图标表） */
    { 0x0000,0xFFFE,0x8002,0x8382,
      0x87C2,0x8DC2,0x8982,0x8002,
      0x9C02,0xB802,0xF002,0x8002,
      0xFFFE,0x0000,0x0000,0x0000 },
    /* 10 back：左向箭头 ‹ */
    { 0x0000,0x0000,0x0000,0x0000,
      0x0020,0x0040,0x0080,0x0100,
      0x0100,0x0080,0x0040,0x0020,
      0x0000,0x0000,0x0000,0x0000 },
    /* 11 fwd：右向箭头 › */
    { 0x0000,0x0000,0x0000,0x0000,
      0x0400,0x0200,0x0100,0x0080,
      0x0080,0x0100,0x0200,0x0400,
      0x0000,0x0000,0x0000,0x0000 },
    /* 12 notepad：纸页 + 文本行 */
    { 0x0000,0x0000,0x07E0,0x0810,
      0x0810,0x07E0,0x0810,0x07E0,
      0x0810,0x07E0,0x0810,0x07E0,
      0x0000,0x0000,0x0000,0x0000 },
    /* 13 files：文件夹 + 文档 */
    { 0x0000,0x0000,0x0F00,0xFFF8,
      0x1008,0x1008,0x1008,0x1008,
      0xFFF8,0x0000,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 14 browser：地球（圆 + 经线 + 赤道） */
    { 0x0000,0x0000,0x0000,0x03C0,
      0x07E0,0x0420,0x7FF0,0x0420,
      0x07E0,0x03C0,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 15 terminal：窗口 + >_ */
    { 0x0000,0x0000,0xFFFE,0x8002,
      0x9802,0x9402,0x9802,0x8002,
      0x8182,0xFFFE,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 16 calc：机身 + 显示窗 + 按键 */
    { 0x0000,0x0000,0x0FF0,0x0808,
      0x0FF0,0x0808,0x0A5A,0x0808,
      0x0A5A,0x0FF0,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 17 taskmgr：上升柱状图 */
    { 0x0000,0x0000,0x0000,0x0180,
      0x0180,0x0360,0x0360,0x0530,
      0x0530,0x07F0,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 18 canvas：调色板 + 三个色点 */
    { 0x0000,0x0000,0x03C0,0x07E0,
      0x0420,0x1520,0x0420,0x07E0,
      0x03C0,0x0000,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 19 installer：光盘（圆环 + 中心方孔） */
    { 0x0000,0x0000,0x03C0,0x07E0,
      0x0420,0x0180,0x0420,0x07E0,
      0x03C0,0x0000,0x0000,0x0000,
      0x0000,0x0000,0x0000,0x0000 },
    /* 20 power：电源符号（竖柄 + 下半弧） */
    { 0x0000,0x0000,0x0100,0x0100,
      0x0100,0x0100,0x0100,0x0280,
      0x0440,0x0440,0x0440,0x0440,
      0x0280,0x0000,0x0000,0x0000 }
};

void icon_draw(block *b, uint32_t fg, uint32_t accent) {
    if (!b || b->w <= 0 || b->h <= 0) return;
    const struct style *tok = gui_active_style();
    uint32_t color;
    switch (b->tint_role) {
    case 1:  color = tok->fg;     break;
    case 2:  color = tok->bg;     break;
    case 3:  color = tok->accent; break;
    case 4:  color = tok->border; break;
    default: color = fg;          break;
    }

    uint8_t ic = b->icon;
    if (ic >= ICON_APP_MAX) ic = 0;
    const uint16_t *glyph = ICON_GLYPH[ic];

    if (b->icon_fit) {
        /* P0-2：先扫源 16×16 墨迹 bbox，再按块 w/h 最近邻非整数映射撑满块框。
         * 仅桌面条目置位；旧整格 2× 居中路径保留在下方 else，供标题栏/菜单/对话框复用。 */
        int min_r = 16, max_r = -1, min_c = 16, max_c = -1;
        for (int row = 0; row < 16; row++) {
            uint16_t bits = glyph[row];
            if (!bits) continue;
            for (int col = 0; col < 16; col++) {
                if (bits & (1u << (15 - col))) {
                    if (row < min_r) min_r = row;
                    if (row > max_r) max_r = row;
                    if (col < min_c) min_c = col;
                    if (col > max_c) max_c = col;
                }
            }
        }
        if (max_r < 0 || max_c < 0) return;            /* 空图标：不画 */
        int iw = max_c - min_c + 1;
        int ih = max_r - min_r + 1;
        int dw = b->w, dh = b->h;
        for (int dy = 0; dy < dh; dy++) {
            int sr = min_r + (int)((uint32_t)dy * (uint32_t)ih / (uint32_t)dh);
            if (sr < 0) sr = 0; if (sr > 15) sr = 15;
            uint16_t bits = glyph[sr];
            for (int dx = 0; dx < dw; dx++) {
                int sc = min_c + (int)((uint32_t)dx * (uint32_t)iw / (uint32_t)dw);
                if (sc < 0) sc = 0; if (sc > 15) sc = 15;
                if (!(bits & (1u << (15 - sc)))) continue;
                int px = b->x + dx, py = b->y + dy;
                int cov = blk_cov(b, px, py);
                blk_px_blend(px, py, color, cov);
            }
        }
        (void)accent;
        return;
    }

    int scale = (b->w >= 24 && b->h >= 24) ? 2 : 1;
    int gw = 16 * scale, gh = 16 * scale;
    int ox = b->x + (b->w - gw) / 2;
    int oy = b->y + (b->h - gh) / 2;

    for (int row = 0; row < 16; row++) {
        uint16_t bits = glyph[row];
        for (int col = 0; col < 16; col++) {
            if (!(bits & (1u << (15 - col)))) continue;
            for (int sy = 0; sy < scale; sy++)
                for (int sx = 0; sx < scale; sx++) {
                    int px = ox + col * scale + sx;
                    int py = oy + row * scale + sy;
                    int cov = blk_cov(b, px, py);
                    blk_px_blend(px, py, color, cov);
                }
        }
    }
    (void)accent;
}

/* 品牌/复用入口：在块 b 的 (x0,y0) 起按 scale 画第 idx 号内置字形。
 * 与 icon_draw 共用同一张表与同一套混合路径，调用方不要再抄一份循环。
 * 返回占用宽度 16*scale（像素），越界由 blk_cov 钳制。 */
/* v2.83：条目 → 字形索引（桌面图标列与资源管理器行共用这一份映射，
 * 两处不再各写一份）。只复用现有字形，不新增 BLK_KIND。 */
uint8_t icon_for_entry(const char *name, int is_dir) {
    if (is_dir) return 4;                      /* folder */
    const char *dot = 0;
    for (const char *p = name; p && *p; p++) if (*p == '.') dot = p;
    if (!dot || !dot[1]) return 3;             /* file（通用） */
    const char *e = dot + 1;
    /* 逐字符大小写折叠比对（无 strcasecmp 依赖）。 */
    struct { const char *ext; uint8_t idx; } tab[] = {
        { "txt", 3 }, { "md", 3 }, { "log", 3 }, { "cfg", 3 }, { "conf", 3 },
        { "bmp", 9 }, { "ppm", 9 }, { "png", 9 }, { "jpg", 9 },
    };
    for (unsigned i = 0; i < sizeof(tab) / sizeof(tab[0]); i++) {
        int k = 0, ok = 1;
        for (; tab[i].ext[k]; k++) {
            char c = e[k];
            if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
            if (c != tab[i].ext[k]) { ok = 0; break; }
        }
        if (ok && e[k] == 0) return tab[i].idx;
    }
    return 3;                                   /* 未知扩展名：通用文件图标 */
}

int icon_glyph_run(block *b, uint8_t idx, uint32_t color, int x0, int y0, int scale) {
    if (!b || scale <= 0) return 0;
    if (idx >= ICON_APP_MAX) idx = 0;
    const uint16_t *glyph = ICON_GLYPH[idx];
    for (int row = 0; row < 16; row++) {
        uint16_t bits = glyph[row];
        if (!bits) continue;
        for (int col = 0; col < 16; col++) {
            if (!(bits & (1u << (15 - col)))) continue;
            for (int sy = 0; sy < scale; sy++)
                for (int sx = 0; sx < scale; sx++) {
                    int px = x0 + col * scale + sx;
                    int py = y0 + row * scale + sy;
                    int cov = blk_cov(b, px, py);
                    blk_px_blend(px, py, color, cov);
                }
        }
    }
    return 16 * scale;
}
