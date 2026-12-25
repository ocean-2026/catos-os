/*
 * btable.c -- 块表：内核唯一真源（规格 §1）。
 *
 * 定长数组 + 空闲链；block_id = 数组下标 + 1。owner 字段预留
 * （0 = 内核，>0 = pid），v1 恒为 0，不做跨进程归属。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "kstring.h"

#define GUI_MAX_BLOCKS 256

static block     slots[GUI_MAX_BLOCKS];
static block    *free_head;
static uint32_t  n_live;          /* 已分配、尚未归还块表的节点数 */

block *btable_get(block_id id) {
    if (id == 0 || id > GUI_MAX_BLOCKS) return 0;
    block *b = &slots[id - 1];
    return b->id == id ? b : 0;
}

static void free_unlink(block *target) {
    block **pp = &free_head;
    while (*pp) {
        if (*pp == target) { *pp = target->free_next; return; }
        pp = &(*pp)->free_next;
    }
}

/* 按描述里的显式 id 落槽；id 槽位被占用时返回 0，由调用方退到空闲链。 */
block *btable_alloc_at(blk_kind kind, block_id id) {
    if (id == 0 || id > GUI_MAX_BLOCKS) return 0;
    block *b = &slots[id - 1];
    if (b->id != 0) return 0;
    free_unlink(b);
    memset(b, 0, sizeof(*b));
    b->id = id;
    b->kind = kind;
    b->click_on_up = 1;      /* v2.93：控件默认松开命中触发；需按下触发者显式置 0 */
    n_live++;
    /* PF:BTA：同 id 复用落档，与 PF:BTF 配对；此时五槽已被 memset 清 0。 */
    ser_write("PF:BTA id="); ser_hex("", b->id);
    ser_write(" kind=");     ser_hex("", b->kind); ser_write("\n");
    return b;
}

block *btable_alloc(blk_kind kind) {
    /* 取最小空闲槽：保证重建后 id 分配顺序确定，不依赖释放次序（LIFO 会乱序）。 */
    block *b = 0;
    for (int i = 0; i < GUI_MAX_BLOCKS; i++) {
        if (slots[i].id == 0) { b = &slots[i]; break; }
    }
    if (!b) return 0;
    memset(b, 0, sizeof(*b));
    b->id = (block_id)(b - slots + 1);
    b->kind = kind;
    b->click_on_up = 1;      /* v2.93：控件默认松开命中触发；需按下触发者显式置 0 */
    n_live++;
    /* PF:BTA：同 id 复用落档（同 alloc_at）。 */
    ser_write("PF:BTA id="); ser_hex("", b->id);
    ser_write(" kind=");     ser_hex("", b->kind); ser_write("\n");
    return b;
}

void btable_free(block *b) {
    if (!b || b->id == 0) return;
    /* PF:BTF：释放瞬间留档五槽旧值 + id/parent/kind，供与 PF:BTA 配对（临时诊断，不 abort）。 */
    {
        ser_write("PF:BTF id=");   ser_hex("", b->id);
        ser_write(" parent=");     ser_hex("", (uint32_t)(uintptr_t)b->parent);
        ser_write(" kind=");       ser_hex("", b->kind);
        ser_write(" click=");      ser_hex("", (uint32_t)(uintptr_t)b->on_click);
        ser_write(" drag=");       ser_hex("", (uint32_t)(uintptr_t)b->on_drag);
        ser_write(" dbl=");        ser_hex("", (uint32_t)(uintptr_t)b->on_dblclick);
        ser_write(" rclk=");       ser_hex("", (uint32_t)(uintptr_t)b->on_rclick);
        ser_write(" render=");     ser_hex("", (uint32_t)(uintptr_t)b->render);
        ser_write(" usr=");        ser_hex("", (uint32_t)(uintptr_t)b->usr);
        ser_write("\n");
    }
    anim_cancel(b->id);      /* v2.87：块释放即撤销其动画槽，防 id 复用后幽灵动画 */
    b->id = 0;
    b->parent = b->first_child = b->next_sibling = 0;
    /* T-2026-12-12-07 毒化（可观测性，默认关闭）：仅在显式定义
     * CATOS_GUI_POISON 的调试构建里，把 free-list 块的 render/kind/usr 写成
     * 哨兵，便于一眼识别「UAF 上跑旧回调」。
     *
     * 口径（2026-12-13 pf-bisect A/B 实测）：§5 的 #PF（eip 0x2612xxxx，PDE9
     * 用户区野指）不是毒化触发——关闭毒化后 menu/window 仍崩。毒化只是诊断手段，
     * 默认关可避免 kind=0xFF / 悬空 render 在任何遗漏路径上被误用；生产构建不打
     * 哨兵。需要用毒化暴露 UAF 时，在构建链追加 -DCATOS_GUI_POISON 打开。
     * 注意：本开关不是 §5 野指针的根因修复，写入源仍待阶段二定位。 */
#ifdef CATOS_GUI_POISON
    b->render = (void *)(uintptr_t)0xB10CDF00u;
    b->kind = 0xFF;
    b->usr = (void *)(uintptr_t)0xDEADBEEFu;
#endif
    b->free_next = free_head;
    free_head = b;
    if (n_live) n_live--;
}

void btable_reset(void) {
    free_head = 0;
    n_live = 0;
    memset(slots, 0, sizeof(slots));
}

uint32_t btable_live(void) { return n_live; }
uint32_t btable_capacity(void) { return GUI_MAX_BLOCKS; }
