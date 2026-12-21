/*
 * layout.c -- 两阶段布局（规格 §3）。
 *
 * measure 自底向上算 auto 尺寸；layout 自顶向下写绝对 x/y。
 * 只重算带 dirty_layout 标记的子树：父脏不会强制整棵子树重算。
 * 容器：COLUMN（纵主轴）/ ROW（横主轴）/ STACK（层叠）。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gfx24.h"

static void layout_node(block *b, int ax, int ay, int aw, int ah);

/* ---- 溢出硬约束（R4）：未声明允许溢出的块，子块不得超出父内容框 ---- */
/* 规则：父 overflow == OVF_CLIP 时，非 moved / 非 bleed / 非浮层（layer 更高）/
 * 非 OVF_VISIBLE 的子块矩形收缩进父内容框；OVF_SCROLL 由滚动视口平移处理，
 * 不做几何裁剪。这是"没有声明允许超出父块 = 绝对不能超出"的统一落点：
 * 几何层收缩 + 绘制层像素裁剪（clip_putpx）双保险，命中也沿用祖先框判定。 */
static void clamp_child(block *p, block *c,
                        int cx, int cy, int cw, int ch) {
    if (!p || !c) return;
    if (p->overflow != OVF_CLIP) return;
    if (c->overflow == OVF_VISIBLE || c->moved || c->bleed) return;
    if (c->layer > p->layer) return;
    if (c->x < cx) { c->w -= (cx - c->x); c->x = cx; }
    if (c->y < cy) { c->h -= (cy - c->y); c->y = cy; }
    if (c->x + c->w > cx + cw) c->w = cx + cw - c->x;
    if (c->y + c->h > cy + ch) c->h = cy + ch - c->y;
    if (c->w < 0) c->w = 0;
    if (c->h < 0) c->h = 0;
}



static int leaf_natural_w(block *b) {
    if (b->kind == BLK_TEXT || b->kind == BLK_BUTTON) {
        uint8_t sc = b->st.scale ? b->st.scale : 1;
        return txt_measure_w(b->text, b->font_size, sc, b->font_tabular);
    }
    if (b->kind == BLK_INPUT) return 80;
    if (b->kind == BLK_IMAGE || b->kind == BLK_SURFACE ||
        b->kind == BLK_CANVAS)
        return b->pix_w;
    if (b->kind == BLK_ICON) return b->req_w;   /* v2.82 R3: 内置图标取显式尺寸 */
    if (b->kind == BLK_SPACER) return b->req_w;
    if (b->kind == BLK_DIVIDER) return 0;
    return 0;
}

/* Calm 8pt 网格：内边距 / 间距归整到 {4,8,12,16,24}；1px 描边不动。 */
static int grid_snap(int v) {
    if (!gui_style_calm() || v <= 0) return v;
    static const int steps[5] = { 4, 8, 12, 16, 24 };
    for (int i = 0; i < 5; i++)
        if (v <= steps[i]) return steps[i];
    return 24;
}

static int leaf_natural_h(block *b) {
    if (b->kind == BLK_TEXT || b->kind == BLK_BUTTON) {
        uint8_t sc = b->st.scale ? b->st.scale : 1;
        int h;
        if (b->wrap_lines == 0) {
            /* 旧口径：单行块高 = 字高（wrap=0/16 像素回归硬门禁）。 */
            h = txt_font_h(b->font_size, sc);
        } else {
            int maxw = b->req_w > 0 ? b->req_w : 1000000;
            h = txt_wrapped_h(b->text, b->font_size, sc, b->font_tabular,
                              maxw, b->wrap_lines, b->ellipsis, b->line_h);
        }
        if (gui_style_calm() && b->kind != BLK_TEXT && h < 24) {
            /* 控件高 24（16 字形 + 上下各 4） */
            h = 24;
        }
        return h;
    }
    if (b->kind == BLK_INPUT) {
        uint8_t sc = b->st.scale ? b->st.scale : 1;
        int h = 16 * (int)sc;
        if (gui_style_calm()) h = h < 24 ? 24 : h;
        return h;
    }
    if (b->kind == BLK_IMAGE || b->kind == BLK_SURFACE ||
        b->kind == BLK_CANVAS)
        return b->pix_h;
    if (b->kind == BLK_ICON) return b->req_h;   /* v2.82 R3: 内置图标取显式尺寸 */
    if (b->kind == BLK_SPACER) return b->req_h;
    if (b->kind == BLK_DIVIDER) return 1;
    return 0;
}

static void measure_node(block *b) {
    if (!b) return;
    stat_add_layout_nodes(1);

    /* 根节点帧尺寸由 gui_begin 固定，不参与 auto 聚合。 */
    if (b->kind == BLK_ROOT) return;

    /* 子块尺寸已由 measure_dirty 后序遍历算好，这里只做聚合，不再下行重复计数。 */
    block *c = b->first_child;
    if (b->kind == BLK_COLUMN || b->kind == BLK_ROW || b->kind == BLK_STACK ||
        b->kind == BLK_FREE) {
        int max_w = 0, max_h = 0, sum_w = 0, sum_h = 0, n = 0;
        for (c = b->first_child; c; c = c->next_sibling, n++) {
            if (c->w > max_w) max_w = c->w;
            if (c->h > max_h) max_h = c->h;
            sum_w += c->w; sum_h += c->h;
        }
        int gap = n > 1 ? grid_snap(b->gap) * (n - 1) : 0;
        int nat_w, nat_h;
        if (b->kind == BLK_COLUMN) {
            nat_w = b->pad_l + b->pad_r + max_w;
            nat_h = b->pad_t + b->pad_b + sum_h + gap;
        } else if (b->kind == BLK_ROW) {
            nat_w = b->pad_l + b->pad_r + sum_w + gap;
            nat_h = b->pad_t + b->pad_b + max_h;
        } else {
            nat_w = b->pad_l + b->pad_r + max_w;
            nat_h = b->pad_t + b->pad_b + max_h;
        }
        b->w = b->req_w > 0 ? b->req_w : nat_w;
        b->h = b->req_h > 0 ? b->req_h : nat_h;
    } else {
        int nw = leaf_natural_w(b), nh = leaf_natural_h(b);
        b->w = b->req_w > 0 ? b->req_w : nw;
        b->h = b->req_h > 0 ? b->req_h : nh;
    }
}

/* 子块可用框：bleed 子块对齐父级整框，其余对齐父级内容框（父原点+padding）。 */
static void child_box(block *c,
                      int fx, int fy, int fw, int fh,
                      int cx, int cy, int cw, int ch,
                      int *ox, int *oy, int *ow, int *oh) {
    if (c->bleed) { *ox = fx; *oy = fy; *ow = fw; *oh = fh; }
    else          { *ox = cx; *oy = cy; *ow = cw; *oh = ch; }
}

static void place_child(block *child, int bx, int by, int bw, int bh,
                        int cross_axis, int mx, int my) {
    /* cross_axis: 0 = 交叉轴横向（COLUMN），1 = 交叉轴纵向（ROW）；
     * mx/my 为主轴光标位置（已按父内容框起算）。 */
    int cx = mx, cy = my;
    if (cross_axis == 0) {
        if (child->align_cross == XALN_STRETCH) child->w = bw;
        else if (child->align_cross == XALN_CENTER) cx = bx + (bw - child->w) / 2;
        else if (child->align_cross == XALN_END)   cx = bx + bw - child->w;
    } else {
        if (child->align_cross == XALN_STRETCH) child->h = bh;
        else if (child->align_cross == XALN_CENTER) cy = by + (bh - child->h) / 2;
        else if (child->align_cross == XALN_END)   cy = by + bh - child->h;
    }
    child->x = cx; child->y = cy;
}

static void layout_column(block *b,
                           int fx, int fy, int fw, int fh,
                           int cx, int cy, int cw, int ch) {
    int n = 0;
    for (block *c = b->first_child; c; c = c->next_sibling) n++;
    if (n == 0) return;
    int gap = n > 1 ? grid_snap(b->gap) : 0;

    /* v3：pct_h 显式百分比高（相对父内容框；0 = 未声明 ≡ 旧行为）。 */
    for (block *c = b->first_child; c; c = c->next_sibling) {
        if (c->pct_h > 0) {
            int h = ch * (int)c->pct_h / 1000;
            if (c->min_h > 0 && h < c->min_h) h = c->min_h;
            if (c->max_h > 0 && h > c->max_h) h = c->max_h;
            c->h = h < 0 ? 0 : h;
        }
    }

    int total_h = 0, grow_w = 0;
    for (block *c = b->first_child; c; c = c->next_sibling) {
        total_h += c->h;
        grow_w += c->grow;
    }
    total_h += gap * (n - 1);

    /* v3 主轴弹性：父框剩余高度按 grow 权重分给子块（单 flex 子块 = 长高填满
     * 剩余），整数余数补给最后一个 grow 子块。grow 全为 0 时本段不生效，
     * 后续落位与旧实现逐像素一致（未声明新语义的子树不受影响）。 */
    if (grow_w > 0) {
        int slack = ch - total_h;
        if (slack > 0) {
            block *lastg = 0;
            int given = 0;
            for (block *c = b->first_child; c; c = c->next_sibling) {
                if (!c->grow) continue;
                int add = slack * (int)c->grow / grow_w;
                c->h += add; given += add; lastg = c;
            }
            if (lastg && given < slack) lastg->h += slack - given;
            total_h = 0;
            for (block *c = b->first_child; c; c = c->next_sibling) total_h += c->h;
            total_h += gap * (n - 1);
        } else if (slack < 0) {
            /* T-2026-12-06-03：负余量（父框比子树自然高还矮）。旧行为是整段跳过，
             * grow 子块保持自然高、再由 clamp_child 静默裁掉 —— 结果是"长得跟
             * 兄弟重叠"。这里让 grow 子块按权重**收缩**，但只收缩声明了 min_h>0
             * 的块，且收缩量不超过 (h - min_h)：没声明 min_h 的块保持旧行为（被裁）。
             * 收缩不足的部分仍留给 clamp_child，行为不反转。 */
            int need = -slack;
            int given = 0;
            block *lastg = 0;
            for (block *c = b->first_child; c; c = c->next_sibling) {
                if (!c->grow || c->min_h <= 0) continue;
                int want = need * (int)c->grow / grow_w;
                int can = c->h - (int)c->min_h;
                if (can < 0) can = 0;
                if (want > can) want = can;
                if (want <= 0) continue;
                c->h -= want; given += want; lastg = c;
            }
            /* 权重取整后仍有残余：补给最后一个还有收缩空间的 grow 块 */
            if (lastg && given < need) {
                int rest = need - given;
                for (block *c = b->first_child; c; c = c->next_sibling) {
                    if (!c->grow || c->min_h <= 0) continue;
                    int can = c->h - (int)c->min_h;
                    if (can < 0) can = 0;
                    int take = rest < can ? rest : can;
                    c->h -= take; rest -= take; given += take;
                    if (rest <= 0) break;
                }
            }
            if (given > 0) {
                total_h = 0;
                for (block *c = b->first_child; c; c = c->next_sibling) total_h += c->h;
                total_h += gap * (n - 1);
            }
        }
    }

    int y0;
    if (b->align_main == ALN_CENTER)      y0 = cy + (ch - total_h) / 2;
    else if (b->align_main == ALN_END)    y0 = cy + ch - total_h;
    else                                  y0 = cy;

    int extra = 0, slot = 0;
    if (b->align_main == ALN_SPACE_BETWEEN && n > 1) {
        extra = ch - total_h;
        slot = extra / (n - 1);
    }
    int y = y0;
    for (block *c = b->first_child; c; c = c->next_sibling) {
        int ox, oy, ow, oh;
        child_box(c, fx, fy, fw, fh, cx, cy, cw, ch, &ox, &oy, &ow, &oh);
        /* v3：主轴 anchor（ANC_B / ANC_VCENTER）在 COLUMN 内消费——此前只有
         * FREE 子块认 anchor，窗口拉高后状态行/工具条永远停在打开时的位置。
         * 未声明 anchor 仍走 ALN_START（y 游标），锚定子块不推进主轴游标。 */
        int yy = y, anchored = 0;
        if (c->anchor & ANC_B)            { yy = cy + ch - c->h - c->px_y; anchored = 1; }
        else if (c->anchor & ANC_VCENTER) { yy = cy + (ch - c->h) / 2 + c->px_y; anchored = 1; }
        place_child(c, ox, oy, ow, oh, 0, ox, yy);
        /* moved 块：绝对几何取 pos_x/pos_y（R1.1），跨帧保持，不参与主轴游标。
         * 此前 COLUMN 无条件覆写，文件管理器右键菜单（COLUMN 子块 + gui_set_pos）
         * 被摆回内容左缘/列尾：串口报 620,480，实际 152,858 且被底边裁切（§42）。 */
        if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }
        clamp_child(b, c, ox, oy, ow, oh);
        layout_node(c, c->x, c->y, c->w, c->h);
        if (!anchored) y += c->h + gap + slot;
    }
}

static void layout_row(block *b,
                       int fx, int fy, int fw, int fh,
                       int cx, int cy, int cw, int ch) {
    int n = 0;
    for (block *c = b->first_child; c; c = c->next_sibling) n++;
    if (n == 0) return;
    int total_w = 0, gap = n > 1 ? grid_snap(b->gap) : 0;
    int grow_w = 0;
    for (block *c = b->first_child; c; c = c->next_sibling) {
        total_w += c->w;
        grow_w += c->grow;
    }
    total_w += gap * (n - 1);

    /* v3 主轴弹性（ROW，T-2026-12-06-05）：与 layout_column 同口径 —— 只在
     * slack>0 时按 grow 权重分配横向剩余，整数余数补给最后一个 grow 子块。
     * grow 全为 0 的 ROW 不进入本段，落位与旧实现逐像素一致。 */
    if (grow_w > 0) {
        int slack = cw - total_w;
        if (slack > 0) {
            block *lastg = 0;
            int given = 0;
            for (block *c = b->first_child; c; c = c->next_sibling) {
                if (!c->grow) continue;
                int add = slack * (int)c->grow / grow_w;
                c->w += add; given += add; lastg = c;
            }
            if (lastg && given < slack) lastg->w += slack - given;
            total_w = 0;
            for (block *c = b->first_child; c; c = c->next_sibling) total_w += c->w;
            total_w += gap * (n - 1);
        }
    }

    int x0;
    if (b->align_main == ALN_CENTER)      x0 = cx + (cw - total_w) / 2;
    else if (b->align_main == ALN_END)    x0 = cx + cw - total_w;
    else                                  x0 = cx;

    int extra = 0, slot = 0;
    if (b->align_main == ALN_SPACE_BETWEEN && n > 1) {
        extra = cw - total_w;
        slot = extra / (n - 1);
    }
    int x = x0;
    for (block *c = b->first_child; c; c = c->next_sibling) {
        int ox, oy, ow, oh;
        child_box(c, fx, fy, fw, fh, cx, cy, cw, ch, &ox, &oy, &ow, &oh);
        place_child(c, ox, oy, ow, oh, 1, x, oy);
        /* moved 块：绝对几何取 pos_x/pos_y（R1.1），跨帧保持。
         * 原先只有 STACK 与「叶子继承」路径认 moved，ROW 会无条件覆写。 */
        if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }
        clamp_child(b, c, ox, oy, ow, oh);
        layout_node(c, c->x, c->y, c->w, c->h);
        x += c->w + gap + slot;
    }
}

static void layout_stack(block *b,
                         int fx, int fy, int fw, int fh,
                         int cx, int cy, int cw, int ch) {
    /* 主轴 = 横向，交叉轴 = 纵向（与 ROW 一致）。 */
    for (block *c = b->first_child; c; c = c->next_sibling) {
        int ox, oy, ow, oh;
        child_box(c, fx, fy, fw, fh, cx, cy, cw, ch, &ox, &oy, &ow, &oh);
        int ccx = ox, ccy = oy;
        if (c->align_main == ALN_CENTER)       ccx = ox + (ow - c->w) / 2;
        else if (c->align_main == ALN_END)    ccx = ox + ow - c->w;
        if (c->align_cross == XALN_STRETCH)   c->h = oh;
        else if (c->align_cross == XALN_CENTER) ccy = oy + (oh - c->h) / 2;
        else if (c->align_cross == XALN_END)   ccy = oy + oh - c->h;
        /* moved 块：绝对几何由声明位置属性 pos_x/pos_y 落（R1.1），跨帧保持。 */
        if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }
        else          { c->x = ccx;     c->y = ccy; }
        clamp_child(b, c, ox, oy, ow, oh);
        layout_node(c, c->x, c->y, c->w, c->h);
    }
}

/* FREE 子块解约束：父框 → 锚点/百分比 → min/max → 落矩形。
 * 布局阶段绝不 clamp 子块坐标（越界与否由溢出策略在绘制/命中层对齐）；
 * FREE 子块不参与父容器主轴流动，各自按声明几何落位。 */
static void layout_free_child(block *c, int fx, int fy, int fw, int fh) {
    int l = c->m_l, r = c->m_r, t = c->m_t, b = c->m_b;
    int ax = fx + l, ay = fy + t;
    int aw = fw - l - r, ah = fh - t - b;
    if (aw < 0) aw = 0;
    if (ah < 0) ah = 0;

    int w, h;
    if (c->pct_w > 0) w = aw * (int)c->pct_w / 1000;
    else              w = c->req_w > 0 ? c->req_w : leaf_natural_w(c);
    if (c->pct_h > 0) h = ah * (int)c->pct_h / 1000;
    else              h = c->req_h > 0 ? c->req_h : leaf_natural_h(c);

    /* min/max 只约束尺寸，不回写坐标。 */
    if (c->min_w > 0 && w < c->min_w) w = c->min_w;
    if (c->min_h > 0 && h < c->min_h) h = c->min_h;
    if (c->max_w > 0 && w > c->max_w) w = c->max_w;
    if (c->max_h > 0 && h > c->max_h) h = c->max_h;
    if (w < 0) w = 0;
    if (h < 0) h = 0;
    c->w = w; c->h = h;

    int x, y;
    if (c->anchor & ANC_R)            x = ax + aw - w - c->px_x;
    else if (c->anchor & ANC_HCENTER) x = ax + (aw - w) / 2 + c->px_x;
    else {
        x = ax + c->px_x;
        if (c->pct_x > 0) x = ax + aw * (int)c->pct_x / 1000;
    }
    if (c->anchor & ANC_B)            y = ay + ah - h - c->px_y;
    else if (c->anchor & ANC_VCENTER) y = ay + (ah - h) / 2 + c->px_y;
    else {
        y = ay + c->px_y;
        if (c->pct_y > 0) y = ay + ah * (int)c->pct_y / 1000;
    }

    /* 拖拽收敛为 pos 偏移属性；moved 后布局保留绝对几何，跨帧不重置。
     * 与 column / 叶子继承路径一致：moved 块绝对位置取 pos_x/pos_y；
     * 未 moved 才在锚点/父框坐标上叠加 pos 偏移。 */
    if (c->moved) {
        c->x = c->pos_x;
        c->y = c->pos_y;
    } else {
        c->x = x + c->pos_x;
        c->y = y + c->pos_y;
    }
}

static void layout_free(block *b,
                        int fx, int fy, int fw, int fh,
                        int cx, int cy, int cw, int ch) {
    for (block *c = b->first_child; c; c = c->next_sibling) {
        int ox, oy, ow, oh;
        child_box(c, fx, fy, fw, fh, cx, cy, cw, ch, &ox, &oy, &ow, &oh);
        layout_free_child(c, ox, oy, ow, oh);
        layout_node(c, c->x, c->y, c->w, c->h);
    }
}

void layout_node(block *b, int ax, int ay, int aw, int ah) {
    if (!b) return;
    int pad_l = grid_snap(b->pad_l), pad_r = grid_snap(b->pad_r);
    int pad_t = grid_snap(b->pad_t), pad_b = grid_snap(b->pad_b);
    int cax = ax + pad_l, cay = ay + pad_t;
    int caw = aw - pad_l - pad_r, cah = ah - pad_t - pad_b;
    if (caw < 0) caw = 0;
    if (cah < 0) cah = 0;

    switch (b->kind) {
    case BLK_COLUMN: layout_column(b, ax, ay, aw, ah, cax, cay, caw, cah); break;
    case BLK_ROW:    layout_row(b,    ax, ay, aw, ah, cax, cay, caw, cah); break;
    case BLK_STACK:
    case BLK_ROOT:  layout_stack(b,  ax, ay, aw, ah, cax, cay, caw, cah); break;
    case BLK_FREE:  layout_free(b,  ax, ay, aw, ah, cax, cay, caw, cah); break;
    default: break;
    }

    /* 叶子块的子块继承父块内容框（父原点 + padding）。 */
    if (b->kind != BLK_COLUMN && b->kind != BLK_ROW &&
        b->kind != BLK_STACK && b->kind != BLK_ROOT &&
        b->kind != BLK_FREE) {
        int lx = b->x + pad_l, ly = b->y + pad_t;
        for (block *c = b->first_child; c; c = c->next_sibling) {
            /* 拖拽/缩放收敛为 moved 几何：绝对位置由 pos_x/pos_y 落，跨帧不重置。 */
            if (c->moved) { c->x = c->pos_x; c->y = c->pos_y; }
            else          { c->x = lx;       c->y = ly; }
            clamp_child(b, c, lx, ly, b->w - pad_l - pad_r,
                        b->h - pad_t - pad_b);
            layout_node(c, c->x, c->y, c->w, c->h);
        }
    }
}

static void measure_dirty(block *b) {
    if (!b) return;
    /* 子树无脏标记则整体跳过，不向上冒泡重算。 */
    int child_dirty = 0;
    for (block *c = b->first_child; c; c = c->next_sibling) {
        measure_dirty(c);
        if (c->dirty_layout) child_dirty = 1;
    }
    if (!b->dirty_layout && !child_dirty) return;
    if (child_dirty) b->dirty_layout = 1;   /* 脏位冒泡到最近布局容器 */
    measure_node(b);
}

static int layout_dirty(block *b) {
    if (!b) return 0;
    int dirty = b->dirty_layout;
    for (block *c = b->first_child; c; c = c->next_sibling)
        if (layout_dirty(c)) dirty = 1;
    if (!dirty) return 0;
    layout_node(b, b->x, b->y, b->w, b->h);
    b->dirty_layout = 0;
    return 1;
}

/* R2 生效区（clip/内容框）唯一计算出处：paint / input 只读本结果，
 * 禁止在绘制或命中路径各自重算父框 / pad。
 *
 * 语义：返回该块内容框（自身 rect 扣 pad；未声明 pad 即自身 rect）与
 * 祖先链上「生效裁剪」的交集。祖先 OVF_VISIBLE、或层高于父级的浮层
 * （LAYER_CHROME 及以上）不参与裁剪，与 块化GUI-v2-规格.md §3.2 一致；
 * 路径上非 bleed 的祖先按内容框（原点 + pad）取框，bleed 子块对齐祖先整框。
 * 根块生效区即屏幕。 */
void gui_eff_clip(const block *b, int *ox, int *oy, int *ow, int *oh) {
    if (!ox || !oy || !ow || !oh) return;
    if (!b) { *ox = *oy = *ow = *oh = 0; return; }

    int x0, y0, x1, y1;
    if (b->kind == BLK_ROOT) {
        x0 = 0; y0 = 0; x1 = disp_w(); y1 = disp_h();
    } else if (b->bleed) {
        /* v2.92：全出血块（桌面底 / 任务栏）自身矩形即生效区——pad 是给子块
         * 的内边距，不能用来裁自己的底色，否则任务栏两侧露 8px 未上色 gutter。 */
        x0 = b->x; y0 = b->y;
        x1 = b->x + b->w; y1 = b->y + b->h;
        for (const block *p = b->parent, *c = b; p; c = p, p = p->parent) {
            if (p->kind == BLK_ROOT) break;
            if (b->layer > p->layer) continue;
            if (b->overflow == OVF_VISIBLE || p->overflow == OVF_VISIBLE) continue;
            int px = p->x, py = p->y, pw = p->w, ph = p->h;
            if (!c->bleed) {
                int pcw = pw - p->pad_l - p->pad_r;
                int pch = ph - p->pad_t - p->pad_b;
                if (pcw < 0) pcw = 0;
                if (pch < 0) pch = 0;
                px = p->x + p->pad_l;  py = p->y + p->pad_t;
                pw = pcw;              ph = pch;
            }
            int qx1 = px + pw, qy1 = py + ph;
            if (x0 < px) x0 = px;
            if (y0 < py) y0 = py;
            if (x1 > qx1) x1 = qx1;
            if (y1 > qy1) y1 = qy1;
        }
    } else {
        int cw = b->w - b->pad_l - b->pad_r;
        int ch = b->h - b->pad_t - b->pad_b;
        if (cw < 0) cw = 0;
        if (ch < 0) ch = 0;
        x0 = b->x + b->pad_l;  y0 = b->y + b->pad_t;
        x1 = x0 + cw;          y1 = y0 + ch;

        for (const block *p = b->parent, *c = b; p; c = p, p = p->parent) {
            if (p->kind == BLK_ROOT) break;          /* 根 = 屏幕天花板，不裁 */
            if (b->layer > p->layer) continue;       /* 浮层逃逸父框 */
            if (b->overflow == OVF_VISIBLE ||
                p->overflow == OVF_VISIBLE) continue; /* 可见溢出放开裁剪 */

            int px = p->x, py = p->y, pw = p->w, ph = p->h;
            if (!c->bleed) {
                int pcw = pw - p->pad_l - p->pad_r;
                int pch = ph - p->pad_t - p->pad_b;
                if (pcw < 0) pcw = 0;
                if (pch < 0) pch = 0;
                px = p->x + p->pad_l;  py = p->y + p->pad_t;
                pw = pcw;              ph = pch;
            }
            int qx1 = px + pw, qy1 = py + ph;
            if (x0 < px) x0 = px;
            if (y0 < py) y0 = py;
            if (x1 > qx1) x1 = qx1;
            if (y1 > qy1) y1 = qy1;
        }
    }
    if (x1 < x0) x1 = x0;
    if (y1 < y0) y1 = y0;
    *ox = x0; *oy = y0; *ow = x1 - x0; *oh = y1 - y0;
}

/* R3.1 / R3.3 C4：drag_bounds 声明约束的唯一收敛落点。只在声明几何 setter
 * 内单次调用；input 拖拽路径不就地夹紧、不回写几何。几何允许越界，绘制由
 * 像素裁剪栈、命中由 hit_allowed 按生效区分别收口。 */
static void drag_clamp_bounds(block *b, int *nx, int *ny) {
    if (!b) return;
    if (b->drag_bounds == BOUND_SCREEN) {
        if (*nx < 0) *nx = 0;
        if (*ny < 0) *ny = 0;
        if (*nx + b->w > disp_w()) *nx = disp_w() - b->w;
        if (*ny + b->h > disp_h()) *ny = disp_h() - b->h;
    } else if (b->drag_bounds == BOUND_LOOSE) {
        /* 宽松：顶部标题条（高 24，块更矮时取块高）必须在屏内；水平至少留
         * 6px 可见；块的其余部分允许出屏。 */
        int th = b->h < 24 ? b->h : 24;
        if (*nx < -(b->w - 6)) *nx = -(b->w - 6);
        if (*nx > disp_w() - 6) *nx = disp_w() - 6;
        if (*ny < 0) *ny = 0;
        if (*ny + th > disp_h()) *ny = disp_h() - th;
    } else if (b->drag_bounds == BOUND_PARENT && b->parent) {
        block *p = b->parent;
        int px = p->x + p->pad_l, py = p->y + p->pad_t;
        int pw = p->w - p->pad_l - p->pad_r;
        int ph = p->h - p->pad_t - p->pad_b;
        if (*nx < px) *nx = px;
        if (*ny < py) *ny = py;
        if (*nx + b->w > px + pw) *nx = px + pw - b->w;
        if (*ny + b->h > py + ph) *ny = py + ph - b->h;
    }
}

/* 几何/位置变更前缓存已提交的旧矩形：与拖拽路径（input.c）同一口径，供合成层
 * 算「旧 ∪ 新」损伤。拖拽手势已在 input.c 快照过（has_old=1），这里不覆盖；
 * 尚未落过绝对几何的新块（w/h 仍为 0）不记旧矩形，避免把零值/堆残留当旧框。
 * 此前只有拖拽与全屏切换快照旧框，程序化位移/缩放（set_pos/set_geom）的旧位置
 * 不进损伤，旧帧在缩短/挪位相位残留（T-2026-12-04-12）。 */
static void snap_old_rect(block *b) {
    if (b->has_old) return;
    if (b->w <= 0 && b->h <= 0) return;
    b->old_x = b->x; b->old_y = b->y;
    b->old_w = b->w; b->old_h = b->h;
    b->has_old = 1;
}

/* R1.1 声明几何 setter：事件 / 组件路径改几何的唯一入口。
 *
 * 共同规则：只写声明属性，不直接落绝对 x/y/w/h；置 moved=1、标脏，绝对几何
 * 由下一帧 layout_run 按 pos / req 落。setter 不出帧、不触发布局。
 *
 * gui_set_pos：写拖拽收敛的偏移属性 pos_x/pos_y（跨帧保持）；drag_bounds
 * 约束在此单次应用。
 * gui_set_geom：写声明尺寸 req_w/req_h（-1 = auto），不写位置。 */
void gui_set_pos(block *b, int x, int y) {
    if (!b) return;
    snap_old_rect(b);
    int nx = x, ny = y;
    drag_clamp_bounds(b, &nx, &ny);
    b->pos_x = nx;
    b->pos_y = ny;
    b->moved = 1;
    b->dirty_layout = 1;
    b->dirty_paint = 1;
}

/* gui_set_geom：只写声明尺寸 req_w/req_h（-1 = auto），不写位置、不置 moved。
 *
 * moved 的语义是「位移已定，绝对 x/y 取 pos_x/pos_y」，只有 gui_set_pos 能置位。
 * 尺寸变更不应顺带把位置切到 pos 默认值（0,0）：单调用本 setter 的块会立刻跳到
 * 左上角。改尺寸的调用方必须与本块的 gui_set_pos 成对调用（resize 路径即
 * input.c 先 gui_set_geom 再 gui_set_pos），否则位置语义不成立。 */
void gui_set_geom(block *b, int w, int h) {
    if (!b) return;
    snap_old_rect(b);
    b->req_w = w;
    b->req_h = h;
    b->dirty_layout = 1;
    b->dirty_paint = 1;
}

/* 普通布局之后：锚定浮层按锚点矩形做第二趟 place（measure 自然高 -> 翻转/钳制）。 */
static void pop_walk(block *b) {
    if (!b) return;
    if (b->kind == BLK_POPOVER) pop_layout(b);
    for (block *c = b->first_child; c; c = c->next_sibling) pop_walk(c);
}

void layout_run(void) {
    stat_set_layout_nodes(0);
    measure_dirty(gui_root_block());
    layout_dirty(gui_root_block());
    pop_walk(gui_root_block());
}
