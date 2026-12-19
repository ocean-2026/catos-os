/*
 * shadows.c -- cap2 elevation 0..5 柔和投影（v2.90：跟随块体圆角轮廓）。
 *
 * 旧实现按直角矩形 9-slice 拼接阴影带：块体有圆角（cap2 声明角 / calm 自动
 * 圆角）时，阴影仍是直角方框，圆角外露出一块方形暗角；且剖面方向反了
 * （外缘最暗、贴块处最亮，外缘硬切）。现在改为逐像素圆角矩形 SDF：
 *   阴影形状 = 块体轮廓偏移 (SH_OX, SH_OY)、同一组圆角半径；
 *   覆盖率 = 令牌强度 str × clamp(1 - d / pad, 0, 1)（d = 到轮廓的像素距离，
 *            轮廓内 d<=0 取满强度，向外线性衰减到 0，无硬边）。
 * 块体本体随后绘制并遮住轮廓内部分；圆角处阴影沿同一圆弧收口。
 */
#include "gui/block.h"
#include "gui/tokens.h"
#include "gui_int.h"
#include "gfx24.h"

extern void gui_draw_border(int x, int y, int w, int h, uint32_t color,
                            uint8_t bw);

#define SH_MAX_PAD 10

/* 各档外扩半径 / 右下偏移（光源固定 x+ / y+）。 */
static const int SH_PAD[6] = { 0, 2, 3, 5, 7, SH_MAX_PAD };
static const int SH_OX[6]  = { 0, 1, 2, 3, 4, 6 };
static const int SH_OY[6]  = { 0, 1, 2, 3, 4, 6 };

/* 整数平方根（向下取整）；逐位法足够便宜。 */
static unsigned sh_isqrt(unsigned v) {
    unsigned r = 0, bit = 1u << 30;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) { v -= r + bit; r = (r >> 1) + bit; }
        else r >>= 1;
        bit >>= 2;
    }
    return r;
}

/* 圆角矩形有符号距离×2：坐标均为 2 倍像素单位（像素中心 = 2*col+1）。
 * 返回 2×像素距离：轮廓外为正、轮廓内为负。四角半径可各不相同（0=方角）。 */
int gui_round_sdf2(int px2, int py2, int w2, int h2,
                   int rtl2, int rtr2, int rbl2, int rbr2) {
    int dx = 0, dy = 0, rad = -1;
    if (rtl2 > 0 && px2 < rtl2 && py2 < rtl2) {
        dx = rtl2 - px2; dy = rtl2 - py2; rad = rtl2;
    } else if (rtr2 > 0 && px2 > w2 - rtr2 && py2 < rtr2) {
        dx = px2 - (w2 - rtr2); dy = rtr2 - py2; rad = rtr2;
    } else if (rbl2 > 0 && px2 < rbl2 && py2 > h2 - rbl2) {
        dx = rbl2 - px2; dy = py2 - (h2 - rbl2); rad = rbl2;
    } else if (rbr2 > 0 && px2 > w2 - rbr2 && py2 > h2 - rbr2) {
        dx = px2 - (w2 - rbr2); dy = py2 - (h2 - rbr2); rad = rbr2;
    }
    if (rad >= 0) {
        if (dx < 0) dx = 0;
        if (dy < 0) dy = 0;
        return (int)sh_isqrt((unsigned)(dx * dx + dy * dy)) - rad;
    }
    {
        int ox = px2 < 0 ? -px2 : (px2 > w2 ? px2 - w2 : 0);
        int oy = py2 < 0 ? -py2 : (py2 > h2 ? py2 - h2 : 0);
        return (int)sh_isqrt((unsigned)(ox * ox + oy * oy));
    }
}

static void sh_blend(int x, int y, uint32_t str) {
    if (x < 0 || y < 0 || x >= disp_w() || y >= disp_h()) return;
    /* 阴影色 = 黑；覆盖率 = 剖面 × 令牌强度。 */
    uint32_t cov = str;
    if (cov == 0) return;
    if (cov >= 255) { gfx24_putpx(x, y, 0x000000u); return; }
    uint32_t under = gfx24_getpx(x, y);
    int ia = 255 - (int)cov;
    int r = (int)(under >> 16 & 0xFF) * ia / 255;
    int g = (int)(under >>  8 & 0xFF) * ia / 255;
    int b = (int)(under      & 0xFF) * ia / 255;
    gfx24_putpx(x, y, ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b);
}

void sh_paint(block *b, uint8_t elevation) {
    if (!b || b->w <= 0 || b->h <= 0) return;
    if (b->kind == BLK_ROOT || b->bleed) return;
    const struct style *tok = gui_active_style();

    /* 防御兜底：值域校验已在 CE 提交期 validate2 拒绝 0..5 之外的档位；
     * 这里再 clamp 一次，防止内核内旧路径 / 残留字段把越界档带进索引表，
     * 避免 shadow[el]/SH_PAD[el]/SH_OX[el] 越界读。 */
    if (elevation > 5) elevation = 5;

    int el = elevation;
    if (b->focused && el < 5) el++;            /* 焦点自动 +1 档，上限 5 */

    /* HC：无阴影，用描边替代。 */
    if (tok->radius_hc_zero || b->hc_force) {
        if (el > 0)
            gui_draw_border(b->x, b->y, b->w, b->h, tok->border,
                            tok->border_w_hc ? tok->border_w_hc : 2);
        return;
    }

    uint32_t str = tok->shadow[el];
    if (!str) return;

    int pad = SH_PAD[el], ox = SH_OX[el], oy = SH_OY[el];
    if (pad <= 0) return;

    /* 圆角半径：与块体本体同一判定（声明角 / calm 自动角 / 方角）。 */
    int r[4];
    gui_block_radii(b, r);
    int lim = (b->w < b->h ? b->w : b->h) / 2;
    int rt2[4];
    for (int k = 0; k < 4; k++) {
        int v = r[k];
        if (v < 0) v = 0;
        if (v > lim) v = lim;
        if (v > 63) v = 63;
        rt2[k] = v * 2;
    }

    int sx = b->x + ox, sy = b->y + oy;
    int w2 = b->w * 2, h2 = b->h * 2;
    int pad2 = pad * 2;
    int x0 = sx - pad, y0 = sy - pad;
    int x1 = sx + b->w + pad, y1 = sy + b->h + pad;
    int dw = disp_w(), dh = disp_h();
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > dw) x1 = dw;
    if (y1 > dh) y1 = dh;

    for (int y = y0; y < y1; y++) {
        int py2 = 2 * (y - sy) + 1;
        for (int x = x0; x < x1; x++) {
            int px2 = 2 * (x - sx) + 1;
            int d = gui_round_sdf2(px2, py2, w2, h2,
                                   rt2[0], rt2[1], rt2[2], rt2[3]);
            if (d >= pad2) continue;
            uint32_t cov;
            if (d <= 0) cov = str;
            else cov = (uint32_t)str * (uint32_t)(pad2 - d) / (uint32_t)pad2;
            if (cov) sh_blend(x, y, cov);
        }
    }
}