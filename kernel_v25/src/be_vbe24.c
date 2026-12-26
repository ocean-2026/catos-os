/*
 * be_vbe24.c -- BACK-END D: Bochs/QEMU dispi 800x600x24bpp LFB + drawing.
 *
 * ABI v2.12.  Unlike be_vbe.c (800x600x32, text-only), this back-end is
 * BOTH a text-cell painter AND the owner of CatOS's first user-visible
 * drawing surface.  The drawing primitives in gfx24.h are non-static;
 * they are called by the shell's `gfx24` command and by the three new
 * ring3 syscalls (gfx_info / gfx_rect / gfx_blit).
 *
 * Why 24bpp and not another 32bpp mode:
 *   - 3 bytes/pixel, no wasted alpha byte, pitch 2400, 1,440,000 B total.
 *   - QEMU std VGA reports 24bpp through DISPI_BPP and routes each pixel
 *     through BGR triple writes; verified pixel-exact with screendump.
 *
 * Deliberately simple compared with be_vbe.c:
 *   - NO hardware panning (VIRT_HEIGHT == 600), so scroll is NULL and the
 *     front-end falls back to a write-only full re-render.  A virtual
 *     framebuffer would let a user rectangle persist off-screen and then
 *     appear after a scroll -- surprising and hard to reason about.
 *   - NO MTRR Write-Combining.  WC is a performance optimisation; mixing
 *     it with userspace-driven pixel writes needs more care than this
 *     first implementation should carry.  1.44 MB of UC writes is fine.
 *
 * The Bochs LFB is taken from PCI BAR0 (16 MiB prefetchable on QEMU std VGA,
 * 0xfd000000).  BAR2 is the 4 KiB MMIO window -- using it as the LFB is
 * the bug that kept the 32bpp path black until v2.12 (issue #83).
 * vbe_lfb_map() installs SUPERVISOR-ONLY PTEs, so ring3 still cannot see
 * the framebuffer; every user draw is copied and performed by the kernel.
 *
 * v2.20 -- VMware SVGA II (15AD:0405) fallback:
 *   VMware has no dispi ports, so `gfx24` / `vbe24` used to fail there.
 *   When the Bochs probe fails, svga_mode_set() supplies an 800x600
 *   32bpp XRGB framebuffer instead.  The RGB24 public API is unchanged;
 *   a runtime pitch / pixel stride / channel-offset table absorbs the
 *   3-byte (Bochs BGR) vs 4-byte (SVGA BGRX) difference.  svga_tick()
 *   keeps the host screen in sync through the SVGA command FIFO.
 */
#include "render.h"
#include "render_be.h"
#include "gfx24.h"
#include "display.h"

/* v2.83 R16 P1：本文件内几何运行时化。
 * v24_wv/v24_hv 由 v24_enter 的模式尝试写入，之后 gfx24 的名字在本文件里
 * 指向运行值（对外 gfx_info 走 render_be.pixel_w/h，同样在 enter 后写回）。 */
int g_disp_w = DISP_W;
static int g_force_w =
#ifdef CATOS_FORCE_W
    CATOS_FORCE_W;
#else
    0;
#endif
static int g_force_h =
#ifdef CATOS_FORCE_H
    CATOS_FORCE_H;
#else
    0;
#endif

void display_force_mode(int w, int h) { g_force_w = w; g_force_h = h; }
int g_disp_h = DISP_H;

static int v24_wv = DISP_W;
static int v24_hv = DISP_H;
static uint8_t v24_bpp_now = 24;
static uint8_t v24_stride_now_ = 3;
static uint8_t v24_stride_now(void) { return v24_stride_now_; }
#undef GFX24_W
#undef GFX24_H
#undef GFX24_PITCH
#undef GFX24_FB_BYTES
#define GFX24_W v24_wv
#define GFX24_H v24_hv
#define GFX24_PITCH ((uint32_t)v24_wv * v24_stride_now())
#define GFX24_FB_BYTES (GFX24_PITCH * (uint32_t)v24_hv)
#include "mouse.h"
#include "intr.h"
#include "svga.h"
#include "io.h"
#include "paging.h"
#include "kvheap.h"
#include "serial_log.h"
#ifdef CATOS_BENCH
#include "perf.h"
uint64_t g_sp_scroll_cycles;
uint32_t g_sp_scroll_calls, g_sp_scroll_bytes;
#endif

#define DISPI_INDEX_PORT 0x01CE
#define DISPI_DATA_PORT  0x01CF

enum {
    DISPI_ID = 0, DISPI_XRES, DISPI_YRES, DISPI_BPP, DISPI_ENABLE,
    DISPI_BANK, DISPI_VIRT_WIDTH, DISPI_VIRT_HEIGHT,
    DISPI_X_OFFSET, DISPI_Y_OFFSET
};
#define DISPI_ENABLED      0x01
#define DISPI_LFB_ENABLED  0x40
#define DISPI_NOCLEARMEM   0x80

static volatile uint8_t *lfb;
static uint32_t lfb_phys;
static uint32_t lfb_bar_bytes = 16u * 1024u * 1024u;
static int      active;
static int      svga_backend;

/* v2.92.7: last graphics-mode failure diagnosis.  Before this the desktop
 * entry returned a generic "gui: 进入图形块桌面失败" with no per-backend
 * reason, so a real VMware guest that rejected the mode could not tell
 * "PCI device missing" apart from "VRAM/FIFO too small" or "LFB map failed". */
static char     s_diag[96];
static char     s_bochs_fail[40];
static int      s_dispi_seen;

static void diag_copy(char *dst, int sz, const char *src) {
    int n = 0;
    while (*src && n < sz - 1) dst[n++] = *src++;
    dst[n] = 0;
}

/* Runtime pixel layout.  Bochs dispi: pitch 2400, 3-byte BGR.
 * VMware SVGA II: pitch from the device (3200 on QEMU), 4-byte BGRX. */
static uint32_t g_pitch  = DISP_W * 3u;
static uint8_t  g_stride = 3;
static uint8_t  g_r = 2, g_g = 1, g_b = 0, g_x = 3;

/* ---- 离屏合成影子缓冲（运行时堆分配，绝不进 .bss） -------------------------
 * g_shadow_mode: 0=未启用(legacy 直写 LFB) 1=800x600x3 2=降级 640x480x3。
 * 影子内固定 BGR 三字节、stride=w*3；sink 打开时所有绘制先落影子，帧末只把
 * 损伤矩形逐行拷回 LFB。分配失败显式返回 0，回退 legacy，不静默循环。 */
static uint8_t  *g_shadow;
static uint32_t  g_shadow_w, g_shadow_h, g_shadow_pitch;
static int       g_shadow_mode;
static int       g_sink_shadow;

/* A.1211 离屏窗口 surface 目标：非空时所有绘制原语改投该 surface（BGR 三字节，
 * 局部坐标由 g_surf_ox/oy 从绝对屏坐标换算）。surface 不由本模块分配/释放，
 * 生命周期由 compose 侧 surface 池管理。 */
static uint8_t  *g_surf;
static uint32_t  g_surf_w, g_surf_h, g_surf_pitch;
static int       g_surf_ox, g_surf_oy;

static int dst_is_shadow(void) { return g_sink_shadow && g_shadow != 0; }
static inline uint8_t  *dst_base(void)   { return g_surf ? g_surf : g_shadow; }
static inline uint32_t  dst_pitch(void)  { return g_surf ? g_surf_pitch : g_shadow_pitch; }
static inline uint32_t  dst_w(void)      { return g_surf ? g_surf_w : g_shadow_w; }
static inline uint32_t  dst_h(void)      { return g_surf ? g_surf_h : g_shadow_h; }
static inline int       dst_active(void) { return g_surf != 0 || (g_sink_shadow && g_shadow != 0); }
static void shadow_seed_from_lfb(void);
void vbe24_shadow_blit_rect(int x, int y, int w, int h);

/* v2.25 adjustable glyph scale (the ASCII font is natively 8x8; the
 * normal mode just stretches every row twice):
 *   0 compact  cell  8x8   grid 100x75  ASCII 8x8      CJK 16x8 squeezed
 *   1 normal   cell  8x16  grid 100x37  ASCII 8x16     CJK 16x16
 *   2 large    cell 16x32  grid  50x18  ASCII 16x32    CJK 32x32
 * A hanzi stays TWO columns x ONE row in every scale, so the grid-level
 * WIDE_L/WIDE_R invariant survives (dense mode vertically squeezes the
 * 16x16 glyph into 16x8 instead of re-flowing the grid). */
static int font_scale = 1;
static int v24_cw(void) { return (font_scale == 2) ? 16 : 8; }
static int v24_ch(void) { return 8 << font_scale; }

static void dispi_write(uint16_t idx, uint16_t val) {
    outw(DISPI_INDEX_PORT, idx);
    outw(DISPI_DATA_PORT, val);
}
static uint16_t dispi_read(uint16_t idx) {
    outw(DISPI_INDEX_PORT, idx);
    return inw(DISPI_DATA_PORT);
}

/* ---- minimal PCI config access (independent of net.c) ------------------ */
static uint32_t pci_read32(uint8_t bus, uint8_t dev, uint8_t fn,
                           uint8_t off) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)dev << 11) | ((uint32_t)fn << 8) |
                    (off & 0xFCu);
    outl(0x0CF8, addr);
    return inl(0x0CFC);
}
static void pci_write32(uint8_t bus, uint8_t dev, uint8_t fn,
                        uint8_t off, uint32_t v) {
    uint32_t addr = 0x80000000u | ((uint32_t)bus << 16) |
                    ((uint32_t)dev << 11) | ((uint32_t)fn << 8) |
                    (off & 0xFCu);
    outl(0x0CF8, addr);
    outl(0x0CFC, v);
}
static uint32_t pci_bar_size(uint8_t bus, uint8_t dev, uint8_t fn,
                             uint8_t off) {
    uint32_t orig = pci_read32(bus, dev, fn, off);
    pci_write32(bus, dev, fn, off, 0xFFFFFFF0u);
    uint32_t v = pci_read32(bus, dev, fn, off);
    pci_write32(bus, dev, fn, off, orig);
    if (v == 0) return 0;
    return (~(v & 0xFFFFFFF0u)) + 1u;
}
static uint32_t find_lfb(void) {
    for (uint8_t dev = 0; dev < 32; dev++) {
        uint32_t id = pci_read32(0, dev, 0, 0);
        if (id == 0xFFFFFFFFu) continue;
        uint16_t vend = (uint16_t)(id & 0xFFFFu);
        uint16_t did  = (uint16_t)(id >> 16);
        if ((vend == 0x1234u && did == 0x1111u) ||
            (vend == 0x1B36u && did == 0x0100u) ||
            (vend == 0x1AF4u && did == 0x1050u)) {
            uint32_t bar = pci_read32(0, dev, 0, 0x10) & 0xFFFFFFF0u;
            if (bar) {
                uint32_t sz = pci_bar_size(0, dev, 0, 0x10);
                if (sz) lfb_bar_bytes = sz;
                return bar;
            }
        }
    }
    return 0xE0000000u;                 /* old Bochs fixed LFB */
}

/* ---- pixel primitives -------------------------------------------------
 * Logical colour is always 0x00RRGGBB.  The physical byte order comes
 * from the active device: BGR (Bochs 24bpp) or BGRX (SVGA II 32bpp).
 * The 4th byte is forced opaque: QEMU's x8r8g8b8 ignores it, real
 * VMware's ARGB path would otherwise treat the pixel as transparent. */
/* v2.73 perf: the only machine seen in the bench/regress builds packs the
 * 32bpp channel in the canonical B,G,R,X slot order; when the active layout
 * matches that order we can store a whole pixel in one 32-bit write instead
 * of three (or four) byte stores.  Any non-canonical channel mask falls back
 * to the exact byte-indexed path, so output stays byte-for-byte identical. */
static inline int layout_packed4(void) {
    return g_stride == 4u && g_b == 0 && g_g == 1 && g_r == 2 && g_x == 3;
}

static inline void put3(int x, int y, uint32_t c) {
    uint8_t b = (uint8_t)(c), g = (uint8_t)(c >> 8), r = (uint8_t)(c >> 16);
    if (dst_active()) {
        int lx = g_surf ? x - g_surf_ox : x;
        int ly = g_surf ? y - g_surf_oy : y;
        if (lx < 0 || ly < 0 || lx >= (int)dst_w() || ly >= (int)dst_h()) return;
        uint8_t *p = dst_base() + (uint32_t)ly * dst_pitch()
                              + (uint32_t)lx * 3u;
        p[0] = b; p[1] = g; p[2] = r;
        return;
    }
    volatile uint8_t *p = lfb + (uint32_t)y * g_pitch
                              + (uint32_t)x * g_stride;
    if (layout_packed4()) {
        *(volatile uint32_t *)p = (uint32_t)b | ((uint32_t)g << 8)
                                | ((uint32_t)r << 16) | (0xFFu << 24);
    } else {
        p[g_b] = b;
        p[g_g] = g;
        p[g_r] = r;
        if (g_stride == 4u) p[g_x] = 0xFFu;
    }
}

static int clip(int *x, int *y, int *w, int *h) {
    if (g_surf) { *x -= g_surf_ox; *y -= g_surf_oy; }
    if (*x < 0) { *w += *x; *x = 0; }
    if (*y < 0) { *h += *y; *y = 0; }
    int W = dst_active() ? (int)dst_w() : GFX24_W;
    int H = dst_active() ? (int)dst_h() : GFX24_H;
    if (*x + *w > W) *w = W - *x;
    if (*y + *h > H) *h = H - *y;
    return (*w > 0 && *h > 0);
}

static void fill(int x, int y, int w, int h, uint32_t c) {
    if (dst_active()) {
        if (!clip(&x, &y, &w, &h)) return;
        uint8_t b = (uint8_t)c, g = (uint8_t)(c >> 8), r = (uint8_t)(c >> 16);
        uint8_t *base = dst_base(); uint32_t pitch = dst_pitch();
        for (int j = 0; j < h; j++) {
            uint8_t *p = base + (uint32_t)(y + j) * pitch
                                  + (uint32_t)x * 3u;
            for (int i = 0; i < w; i++) {
                p[(uint32_t)i * 3u]     = b;
                p[(uint32_t)i * 3u + 1] = g;
                p[(uint32_t)i * 3u + 2] = r;
            }
        }
        return;
    }
    if (!lfb || !clip(&x, &y, &w, &h)) return;
    uint8_t b = (uint8_t)(c), g = (uint8_t)(c >> 8), r = (uint8_t)(c >> 16);

    if (layout_packed4()) {
        /* 32bpp canonical layout: one u32 store per pixel. */
        uint32_t px = (uint32_t)b | ((uint32_t)g << 8)
                    | ((uint32_t)r << 16) | (0xFFu << 24);
        for (int j = 0; j < h; j++) {
            volatile uint32_t *p = (volatile uint32_t *)(lfb
                + (uint32_t)(y + j) * g_pitch + (uint32_t)x * 4u);
            for (int i = 0; i < w; i++) p[i] = px;
        }
        return;
    }

    if (g_stride == 3u) {
        /* Bochs 24bpp, BGR bytes.  Pair two pixels: a u32 holds
         * B0 G0 R0 B1 and a trailing u16 holds G1 R1, so two pixels go
         * out in two stores instead of six byte stores.  Odd trailing
         * pixel uses the exact byte path. */
        uint32_t lo = (uint32_t)b | ((uint32_t)g << 8) | ((uint32_t)r << 16)
                    | ((uint32_t)b << 24);
        uint16_t hi = (uint16_t)(g | ((uint32_t)r << 8));
        for (int j = 0; j < h; j++) {
            volatile uint8_t *p = lfb + (uint32_t)(y + j) * g_pitch
                                      + (uint32_t)x * 3u;
            int i = 0;
            for (; i + 2 <= w; i += 2) {
                volatile uint32_t *q = (volatile uint32_t *)(p + (uint32_t)i * 3u);
                *q = lo;
                *(volatile uint16_t *)(p + (uint32_t)i * 3u + 4u) = hi;
            }
            for (; i < w; i++) {
                p[(uint32_t)i * 3u]     = b;
                p[(uint32_t)i * 3u + 1] = g;
                p[(uint32_t)i * 3u + 2] = r;
            }
        }
        return;
    }

    /* Generic fallback (non-canonical channel mask, stride != 3): the
     * original byte-indexed stores, kept verbatim for output parity. */
    for (int j = 0; j < h; j++) {
        volatile uint8_t *p = lfb + (uint32_t)(y + j) * g_pitch
                                  + (uint32_t)x * g_stride;
        for (int i = 0; i < w; i++) {
            volatile uint8_t *q = p + (uint32_t)i * g_stride;
            q[g_b] = b; q[g_g] = g; q[g_r] = r;
            if (g_stride == 4u) q[g_x] = 0xFFu;
        }
    }
}

/* ---- v2.57: software pixel mouse cursor (dirty-rect save/restore) ------- */
/* v2.95: restored real pointer sprites (the v2.91 downgrade to a 10x10 solid
 * block is gone).  Five 16x16 shapes: arrow / move (4-way) / h-resize /
 * v-resize / diagonal resize.  Ink pixels are painted as the background
 * complement (XOR-style inverse) plus a contrasting outline, so the pointer
 * stays legible on any theme or background.  Fast side-to-side shaking
 * enlarges the sprite 2x; it shrinks back once the pointer settles.
 *
 * Shape contract (mirrored in render_be.h mouse_cursor_shape):
 *   0 CURSOR_ARROW  default, hotspot (0,0)
 *   1 CURSOR_MOVE   4-way, hotspot centre (8,8)
 *   2 CURSOR_HRES   E-W resize, hotspot centre
 *   3 CURSOR_VRES   N-S resize, hotspot centre
 *   4 CURSOR_DRES   NW-SE diagonal resize, hotspot centre
 */
#define CURSOR_ARROW 0
#define CURSOR_MOVE  1
#define CURSOR_HRES  2
#define CURSOR_VRES  3
#define CURSOR_DRES  4
#define CURSOR_N     5

#define MC_SPR_W 16
#define MC_SPR_H 16
#define MC_ZOOM  2
#define MC_MAX_W (MC_SPR_W * MC_ZOOM)
#define MC_MAX_H (MC_SPR_H * MC_ZOOM)
#define MC_SAVE_BYTES (MC_MAX_W * MC_MAX_H * 4)

/* 16x16 masks, bit 15 = leftmost pixel. */
static const uint16_t spr_arrow[16] = {
    0x8000, 0xC000, 0xA000, 0x9000,
    0x8800, 0x8400, 0x8200, 0x8100,
    0x8080, 0x8040, 0x8020, 0x8110,
    0x8090, 0x8060, 0x0000, 0x0000,
};
static const uint16_t spr_move[16] = {
    0x0100, 0x0380, 0x0100, 0x0100,
    0x0100, 0x0100, 0x0100, 0xE28E,
    0xFABE, 0xE28E, 0x0100, 0x0100,
    0x0100, 0x0100, 0x0380, 0x0100,
};
static const uint16_t spr_hres[16] = {
    0x0000, 0x0000, 0x2004, 0x700E,
    0xF81F, 0x700E, 0x2004, 0x07F8,
    0x07F8, 0x0000, 0x0000, 0x0000,
    0x0000, 0x0000, 0x0000, 0x0000,
};
static const uint16_t spr_vres[16] = {
    0x0000, 0x0100, 0x0380, 0x0100,
    0x0100, 0x0100, 0x0100, 0x0100,
    0x0100, 0x0100, 0x0100, 0x0100,
    0x0380, 0x0100, 0x0000, 0x0000,
};
static const uint16_t spr_dres[16] = {
    0x8000, 0xC000, 0xA000, 0x2000,
    0x1000, 0x0800, 0x0400, 0x0200,
    0x0100, 0x0080, 0x0040, 0x0020,
    0x0010, 0x000C, 0x0005, 0x0003,
};

/* Hotspot in base-sprite pixels. */
static const int mc_hot_x[CURSOR_N] = { 0, 8, 8, 8, 8 };
static const int mc_hot_y[CURSOR_N] = { 0, 8, 8, 8, 8 };

static int      mc_valid, mc_x, mc_y;
static int      mc_w, mc_h;            /* current drawn rect size */
static int      mc_visible;            /* arrow is currently shown (retained across restore) */
static int      mc_suppressed;         /* v2.89: persistent pointer suppress (boot anim) */
static int      mc_shape = CURSOR_ARROW;
static int      mc_zoom;               /* shake-enlarged 2x */
static uint32_t mc_zoom_until;
static uint8_t  mc_save[MC_SAVE_BYTES];

/* v2.66: registered by render.c -- force-repaints the CELLS under a pixel
 * rect from the cell grid.  The arrow is raw LFB pixels and is invisible
 * to the dirty-cell tracker, so every LFB mutation that is not a paint()
 * (pixel-shift scroll) must heal the sprite rect this way, or stale
 * save/restore bytes smear over the text and characters look "eaten". */
static void (*mc_dirty_cb)(int px, int py, int pw, int ph) = 0;
void vbe24_set_mouse_dirty_cb(void (*cb)(int, int, int, int)) { mc_dirty_cb = cb; }

static void mc_shape_set(int shape) {
    if (shape < 0 || shape >= CURSOR_N) shape = CURSOR_ARROW;
    mc_shape = shape;
}

static const uint16_t *mc_sprite(int shape) {
    switch (shape) {
    case CURSOR_MOVE: return spr_move;
    case CURSOR_HRES: return spr_hres;
    case CURSOR_VRES: return spr_vres;
    case CURSOR_DRES: return spr_dres;
    default:           return spr_arrow;
    }
}

static void mc_read_px(int dx, int dy, uint8_t *b, uint8_t *g, uint8_t *r) {
    if (dst_is_shadow()) {
        const uint8_t *p = g_shadow + (uint32_t)dy * g_shadow_pitch
                                   + (uint32_t)dx * 3u;
        *b = p[0]; *g = p[1]; *r = p[2];
    } else {
        volatile uint8_t *p = lfb + (uint32_t)dy * g_pitch + (uint32_t)dx * g_stride;
        *b = p[g_b]; *g = p[g_g]; *r = p[g_r];
    }
}

static void mc_write_px(int dx, int dy, uint8_t b, uint8_t g, uint8_t r) {
    if (dst_is_shadow()) {
        uint8_t *p = g_shadow + (uint32_t)dy * g_shadow_pitch
                               + (uint32_t)dx * 3u;
        p[0] = b; p[1] = g; p[2] = r;
    } else {
        volatile uint8_t *p = lfb + (uint32_t)dy * g_pitch + (uint32_t)dx * g_stride;
        p[g_b] = b; p[g_g] = g; p[g_r] = r;
        if (g_stride == 4u) p[g_x] = 0xFFu;
    }
}

static int mc_in_bounds(int dx, int dy) {
    int wlim = dst_is_shadow() ? (int)g_shadow_w : GFX24_W;
    int hlim = dst_is_shadow() ? (int)g_shadow_h : GFX24_H;
    return dx >= 0 && dy >= 0 && dx < wlim && dy < hlim;
}

static void mc_restore(void) {
    if (!mc_valid) return;
    int shadow = dst_is_shadow();
    if (!shadow && !lfb) return;
    /* 影子降级到 640x480 时，鼠标坐标仍可能落在 1024x768 的显示范围内：
     * 边界必须按“实际目标缓冲”的尺寸算，不能一律用 GFX24_W/H。 */
    int wlim = shadow ? (int)g_shadow_w : GFX24_W;
    int hlim = shadow ? (int)g_shadow_h : GFX24_H;
    for (int j = 0; j < mc_h; j++) {
        int dy = mc_y + j;
        if (dy < 0 || dy >= hlim) continue;
        for (int i = 0; i < mc_w; i++) {
            int dx = mc_x + i;
            if (dx < 0 || dx >= wlim) continue;
            const uint8_t *s = mc_save + (j * mc_w + i) * 4;
            if (shadow) {
                uint8_t *p = g_shadow + (uint32_t)dy * g_shadow_pitch
                                        + (uint32_t)dx * 3u;
                p[0] = s[0]; p[1] = s[1]; p[2] = s[2];
            } else {
                volatile uint8_t *p = lfb + (uint32_t)dy * g_pitch
                                      + (uint32_t)dx * g_stride;
                p[g_b] = s[0]; p[g_g] = s[1]; p[g_r] = s[2];
                if (g_stride == 4u) p[g_x] = s[3];
            }
        }
    }
    mc_valid = 0;
}

static void mc_invalidate(void) { mc_valid = 0; }

/* ---- shake (wobble-to-enlarge) detection ------------------------------- */
#define MC_HIST   8
#define MC_SHAKE_WINDOW_MS 600   /* samples older than this are ignored */
#define MC_SHAKE_IDLE_MS   900   /* zoom persists this long after the last shake */
#define MC_SHAKE_REVERSALS 3     /* >=3 horizontal direction reversals */
#define MC_SHAKE_PATH      36    /* total path (px) inside the window */
static int      mc_hx[MC_HIST], mc_hy[MC_HIST];
static uint32_t mc_ht[MC_HIST];
static int      mc_hist_n;

static void mc_note_motion(int x, int y) {
    uint32_t now = uptime_ms();
    mc_hx[mc_hist_n % MC_HIST] = x;
    mc_hy[mc_hist_n % MC_HIST] = y;
    mc_ht[mc_hist_n % MC_HIST] = now;
    mc_hist_n++;

    int n = mc_hist_n < MC_HIST ? mc_hist_n : MC_HIST;
    int reversals = 0, last_dx = 0, path = 0;
    for (int k = n - 1; k > 0; k--) {
        int i = (mc_hist_n - k) % MC_HIST;
        int p = (mc_hist_n - (k - 1)) % MC_HIST;
        if (mc_ht[p] - mc_ht[i] > MC_SHAKE_WINDOW_MS) break;
        int dx = mc_hx[p] - mc_hx[i];
        int adx = dx < 0 ? -dx : dx;
        int ady = (mc_hy[p] - mc_hy[i]); ady = ady < 0 ? -ady : ady;
        path += adx + ady;
        int dxs = dx > 0 ? 1 : (dx < 0 ? -1 : 0);
        if (dxs && last_dx && dxs != last_dx) reversals++;
        if (dxs) last_dx = dxs;
    }
    if (reversals >= MC_SHAKE_REVERSALS && path >= MC_SHAKE_PATH) {
        mc_zoom_until = now + MC_SHAKE_IDLE_MS;
        mc_zoom = 1;
    } else if (now >= mc_zoom_until) {
        mc_zoom = 0;
    }
}

/* ---- sprite painting ---------------------------------------------------- */
static int mc_mask_bit(const uint16_t *spr, int u, int v) {
    if (u < 0 || u >= MC_SPR_W || v < 0 || v >= MC_SPR_H) return 0;
    return (spr[v] & (1u << (15 - u))) != 0;
}

static void mc_draw_sprite(int hot_x, int hot_y) {
    const uint16_t *spr = mc_sprite(mc_shape);
    int s = mc_zoom ? MC_ZOOM : 1;
    int w = MC_SPR_W * s, h = MC_SPR_H * s;
    int ox = hot_x - mc_hot_x[mc_shape] * s;
    int oy = hot_y - mc_hot_y[mc_shape] * s;
    for (int v = 0; v < MC_SPR_H; v++) {
        for (int u = 0; u < MC_SPR_W; u++) {
            if (!mc_mask_bit(spr, u, v)) continue;
            /* Outline: any 4-neighbour in the mask is non-ink. */
            int outline = !mc_mask_bit(spr, u - 1, v) || !mc_mask_bit(spr, u + 1, v)
                       || !mc_mask_bit(spr, u, v - 1) || !mc_mask_bit(spr, u, v + 1);
            for (int sy = 0; sy < s; sy++) {
                for (int sx = 0; sx < s; sx++) {
                    int dx = ox + u * s + sx, dy = oy + v * s + sy;
                    if (!mc_in_bounds(dx, dy)) continue;
                    uint8_t b, g, r;
                    mc_read_px(dx, dy, &b, &g, &r);
                    uint8_t ib = (uint8_t)(255 - b), ig = (uint8_t)(255 - g),
                            ir = (uint8_t)(255 - r);
                    if (outline) {
                        int lum = (r + g + b) / 3;
                        if (lum < 128) { ib = ig = ir = 255; }
                        else           { ib = ig = ir = 0; }
                    }
                    mc_write_px(dx, dy, ib, ig, ir);
                }
            }
        }
    }
    mc_w = w; mc_h = h; mc_x = ox; mc_y = oy;
}

/* Save the pixels under the sprite and draw it (no restore first). */
static void mc_save_and_draw(int hot_x, int hot_y) {
    mc_note_motion(hot_x, hot_y);
    const uint16_t *spr = mc_sprite(mc_shape);
    int s = mc_zoom ? MC_ZOOM : 1;
    int w = MC_SPR_W * s, h = MC_SPR_H * s;
    int ox = hot_x - mc_hot_x[mc_shape] * s;
    int oy = hot_y - mc_hot_y[mc_shape] * s;
    int shadow = dst_is_shadow();
    int wlim = shadow ? (int)g_shadow_w : GFX24_W;
    int hlim = shadow ? (int)g_shadow_h : GFX24_H;
    if (ox < 0) ox = 0; if (oy < 0) oy = 0;
    if (ox + w > wlim) ox = wlim - w;
    if (oy + h > hlim) oy = hlim - h;
    mc_x = ox; mc_y = oy; mc_w = w; mc_h = h;

    for (int j = 0; j < h; j++) {
        int dy = oy + j;
        if (dy < 0 || dy >= hlim) continue;
        for (int i = 0; i < w; i++) {
            int dx = ox + i;
            if (dx < 0 || dx >= wlim) continue;
            uint8_t *sp = mc_save + (j * w + i) * 4;
            if (shadow) {
                const uint8_t *p = g_shadow + (uint32_t)dy * g_shadow_pitch
                                            + (uint32_t)dx * 3u;
                sp[0] = p[0]; sp[1] = p[1]; sp[2] = p[2]; sp[3] = 0xFFu;
            } else {
                volatile uint8_t *p = lfb + (uint32_t)dy * g_pitch
                                      + (uint32_t)dx * g_stride;
                sp[0] = p[g_b]; sp[1] = p[g_g]; sp[2] = p[g_r];
                sp[3] = (g_stride == 4u) ? p[g_x] : 0xFFu;
            }
        }
    }
    mc_draw_sprite(hot_x, hot_y);
    mc_valid = 1;
}

/* v2.66: called by the front-end after repainting a cell.  If the mouse
 * sprite overlaps it, refresh the arrow over the new pixels (the cell
 * paint just overwrote part of the sprite).  Cheap: rect check. */
static void v24_mouse_over_repaint(int gx, int gy) {
    if (!mc_valid || !lfb) return;
    int ox = gx * v24_cw(), oy = gy * v24_ch();
    if (ox > mc_x + mc_w || ox + v24_cw() < mc_x ||
        oy > mc_y + mc_h || oy + v24_ch() < mc_y) return;
    mc_save_and_draw(mc_x + mc_hot_x[mc_shape] * (mc_zoom ? MC_ZOOM : 1),
                     mc_y + mc_hot_y[mc_shape] * (mc_zoom ? MC_ZOOM : 1));
}

static void v24_mouse_cursor(int x, int y, int visible) {
    if (!lfb && !dst_is_shadow()) return;
    int ox = mc_x, oy = mc_y, had = mc_valid;
    mc_restore();
    mc_visible = visible;
    if (!visible) {
        if (dst_is_shadow() && had)
            vbe24_shadow_blit_rect(ox, oy, mc_w, mc_h);
        return;
    }
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    mc_save_and_draw(x, y);
    if (dst_is_shadow()) {
        if (had) vbe24_shadow_blit_rect(ox, oy, mc_w, mc_h);
        vbe24_shadow_blit_rect(mc_x, mc_y, mc_w, mc_h);
    }
}

/* 帧前 hide：还原上一帧存底。此帧点 g_sink_shadow 仍为 0（compose 在隐藏之后才开
 * 影子沉降），故 mc_restore 走 LFB 直写分支，上一帧箭头所在矩形直接被干净底色覆盖
 * ——这就是光标移动不留白轨迹的实际保证（自证：整段跳过 mc_restore 则
 * corridor_white=168 result=0，恢复后 0/28 result=1）。
 * 其后的显式 blit 仅在 hide 处于影子沉降态时才生效，是同语义的零成本防御：旧位置在
 * 本帧合成之前擦，随后被本帧合成覆盖。有毒的是"合成之后回拷旧存底"，那是 #229 原病。
 * mc_restore 清 mc_valid，但保留 mc_x/mc_y 供帧后 show 重采。 */
static void v24_mouse_cursor_hide(void) {
    if (!mc_visible) return;
    if (!lfb && !dst_is_shadow()) return;
    int ox = mc_x, oy = mc_y;
    mc_restore();
    if (dst_is_shadow())
        vbe24_shadow_blit_rect(ox, oy, mc_w, mc_h);
}

/* 帧后 show：从影子重采最新底色、重画指针，仅回拷指针矩形（dmg 矩形已先到）。
 * GUI 产品路径不经 legacy mouse_cursor，指针坐标在此帧末从鼠标状态取回。
 * v2.89：mc_suppressed 期间不重绘指针，先把现存指针从帧缓冲擦干净。 */
static void v24_mouse_cursor_show(void) {
    if (mc_suppressed) {
        if (mc_valid) mc_restore();
        mc_visible = 0;
        return;
    }
    if (!lfb && !dst_is_shadow()) return;
    int x, y; uint8_t bt;
    mouse_get_state(&x, &y, &bt);
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    mc_visible = 1;
    mc_save_and_draw(x, y);
    if (dst_is_shadow())
        vbe24_shadow_blit_rect(mc_x, mc_y, mc_w, mc_h);
}

/* v2.90：静止光标查询。指针已按当前鼠标坐标完整画在屏上时返回 1，供合成器
 * 在“指针未动且本帧损伤不碰指针”的帧上跳过 hide/show，消除静止闪烁。 */
static int v24_mouse_cursor_still(int *x, int *y, int *w, int *h) {
    if (mc_suppressed || !mc_visible || !mc_valid) return 0;
    if (!lfb && !dst_is_shadow()) return 0;
    int mx, my; uint8_t bt;
    mouse_get_state(&mx, &my, &bt);
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;
    int s = mc_zoom ? MC_ZOOM : 1;
    int ox = mx - mc_hot_x[mc_shape] * s;
    int oy = my - mc_hot_y[mc_shape] * s;
    int wlim = dst_is_shadow() ? (int)g_shadow_w : GFX24_W;
    int hlim = dst_is_shadow() ? (int)g_shadow_h : GFX24_H;
    if (ox < 0) ox = 0; if (oy < 0) oy = 0;
    if (ox + mc_w > wlim) ox = wlim - mc_w;
    if (oy + mc_h > hlim) oy = hlim - mc_h;
    if (ox != mc_x || oy != mc_y) return 0;
    if (x) *x = mc_x;
    if (y) *y = mc_y;
    if (w) *w = mc_w;
    if (h) *h = mc_h;
    return 1;
}

/* v2.95: shape selector invoked by the GUI input layer on hover. */
static void v24_mouse_cursor_shape(int shape) { mc_shape_set(shape); }

/* v2.89: 持久抑制软件指针箭头（开机动画/停帧阶段隐藏）。on=1 隐藏并擦除现存箭头；
 * on=0 解除，下一帧由 show 钩子按最新鼠标状态重绘。非 vbe24 后端为 no-op（声明在 gfx24.h）。 */
void gfx24_pointer_suppress(int on) {
    mc_suppressed = on ? 1 : 0;
    if (mc_suppressed) {
        if (mc_valid) mc_restore();
        mc_visible = 0;
    }
}

/* ---- public drawing API (gfx24.h) -------------------------------------- */
int gfx24_active(void) { return active; }
uint32_t gfx24_lfb_phys(void) { return lfb_phys; }

int gfx24_info(int what) {
    switch (what) {
    case GFX_INFO_ACTIVE:   return active;
    case GFX_INFO_WIDTH:    return GFX24_W;
    case GFX_INFO_HEIGHT:   return GFX24_H;
    case GFX_INFO_BPP:      return GFX24_BPP;  /* logical RGB24 colour */
    case GFX_INFO_PITCH:    return (int)g_pitch;
    case GFX_INFO_FB_BYTES: return (int)(g_pitch * GFX24_H);
    case GFX_INFO_LFB_PHYS: return (int)lfb_phys;
    /* v2.20 append-only selectors (see gfx24.h). */
    case GFX_INFO_BACKEND:  return svga_backend ? 1 : 0;
    case GFX_INFO_HW_BPP:   return svga_backend ? (int)svga_info(SVGA_INFO_BPP)
                                                : GFX24_BPP;
    case GFX_INFO_STRIDE:   return g_stride;
    default:                return -8;          /* ENOSYS */
    }
}

void gfx24_clear(uint32_t rgb) { fill(0, 0, GFX24_W, GFX24_H, rgb); }
void gfx24_pixel(int x, int y, uint32_t rgb) { fill(x, y, 1, 1, rgb); }
void gfx24_rect(int x, int y, int w, int h, uint32_t rgb) {
    fill(x, y, w, h, rgb);
}

void gfx24_blit_stride(const uint8_t *src, int x, int y, int w, int h,
                       int src_stride) {
    if (!src || w <= 0 || h <= 0 || src_stride <= 0) return;
    if (dst_active()) {
        if (g_surf) { x -= g_surf_ox; y -= g_surf_oy; }
        if (x < 0) { w += x; x = 0; }
        if (y < 0) { h += y; y = 0; }
        if (x + w > (int)dst_w()) w = (int)dst_w() - x;
        if (y + h > (int)dst_h()) h = (int)dst_h() - y;
        if (w <= 0 || h <= 0) return;
        uint8_t *base = dst_base(); uint32_t pitch = dst_pitch();
        for (int j = 0; j < h; j++) {
            uint8_t *d = base + (uint32_t)(y + j) * pitch
                                  + (uint32_t)x * 3u;
            for (int i = 0; i < w; i++) {
                const uint8_t *s = src +
                    ((uint32_t)j * (uint32_t)src_stride + (uint32_t)i) * 3u;
                d[(uint32_t)i * 3u]     = s[2];   /* B */
                d[(uint32_t)i * 3u + 1] = s[1];   /* G */
                d[(uint32_t)i * 3u + 2] = s[0];   /* R */
            }
        }
        return;
    }
    if (!lfb) return;
    for (int j = 0; j < h; j++) {
        int dy = y + j;
        if (dy < 0 || dy >= GFX24_H) continue;
        for (int i = 0; i < w; i++) {
            int dx = x + i;
            if (dx < 0 || dx >= GFX24_W) continue;
            const uint8_t *s = src +
                ((uint32_t)j * (uint32_t)src_stride + (uint32_t)i) * 3u;
            volatile uint8_t *p = lfb + (uint32_t)dy * g_pitch
                                      + (uint32_t)dx * g_stride;
            if (layout_packed4()) {
                /* src is RGB24: R=s[0] G=s[1] B=s[2]; device BGRX. */
                *(volatile uint32_t *)p = (uint32_t)s[2] | ((uint32_t)s[1] << 8)
                    | ((uint32_t)s[0] << 16) | (0xFFu << 24);
            } else {
                p[g_r] = s[0]; p[g_g] = s[1]; p[g_b] = s[2];
                if (g_stride == 4u) p[g_x] = 0xFFu;   /* RGB24 -> device */
            }
        }
    }
}

void gfx24_blit(const uint8_t *src, int x, int y, int w, int h) {
    gfx24_blit_stride(src, x, y, w, h, w);
}

volatile uint8_t *gfx24_lfb_ptr(void) { return lfb; }
uint32_t gfx24_pitch(void)            { return g_pitch; }
uint8_t  gfx24_stride(void)           { return g_stride; }

/* ---- 离屏影子缓冲公共内部接口（kernel 内部，不进 CE ABI） ------------------ */
static void shadow_ser_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(b[--n]);
}

int vbe24_shadow_init(void) {
    if (g_shadow) return g_shadow_mode;
    uint32_t ftot = 0, fused = 0; frame_stats(&ftot, &fused);
    uint32_t before = kvheap_inuse_bytes();
    ser_write("GUI:shadow init free_frames="); shadow_ser_dec(ftot - fused);
    ser_write(" need_full="); shadow_ser_dec((uint32_t)GFX24_W * GFX24_H * 3u / 4096u + 1u);
    ser_write("\n");
    uint32_t full = (uint32_t)GFX24_W * GFX24_H * 3u;
    g_shadow = kvmalloc(full, 0);
    if (g_shadow) {
        g_shadow_w = GFX24_W; g_shadow_h = GFX24_H;
        /* P0 (2026-12-05): the shadow buffer is ALWAYS 3 B/px, whatever the
         * device stride is.  GFX24_PITCH is the *device* pitch and is 4 B/px
         * on the 32bpp SVGA path (and on Bochs when dispi picks 32bpp): using
         * it here made row y start at y*W*4 inside a W*H*3 allocation, so the
         * seed loop wrote past the extent into unmapped KVHEAP slots
         * (#PF cr2=0x183ce41x).  Shadow pitch must derive from 3 B/px only. */
        g_shadow_pitch = (uint32_t)GFX24_W * 3u; g_shadow_mode = 1;
    } else {
        ser_write("GUI:shadow full-alloc failed, try half\n");
        uint32_t half = 640u * 480u * 3u;
        g_shadow = kvmalloc(half, 0);
        if (g_shadow) {
            g_shadow_w = 640; g_shadow_h = 480;   /* P0 降级档保持 640×480 */
            g_shadow_pitch = 640u * 3u; g_shadow_mode = 2;
        } else {
            g_shadow = 0; g_shadow_mode = 0;
        }
    }
    shadow_seed_from_lfb();
    uint32_t after = kvheap_inuse_bytes();
    ser_write("GUI:shadow mode="); shadow_ser_dec((uint32_t)g_shadow_mode);
    ser_write(" w="); shadow_ser_dec(g_shadow_w);
    ser_write(" h="); shadow_ser_dec(g_shadow_h);
    ser_write(" bytes="); shadow_ser_dec(g_shadow ? g_shadow_w * g_shadow_h * 3u : 0u);
    ser_write(" heap_before="); shadow_ser_dec(before);
    ser_write(" heap_after="); shadow_ser_dec(after);
    ser_write("\n");
    return g_shadow_mode;
}

void vbe24_shadow_sink(int on) { g_sink_shadow = on && g_shadow; }

uint8_t *vbe24_shadow_ptr(void)     { return g_shadow; }
uint32_t vbe24_shadow_pitch_get(void) { return g_shadow_pitch; }

int vbe24_shadow_mode(void) { return g_shadow_mode; }

/* 把影子缓冲里的一条矩形逐行拷回 LFB（损伤矩形 / 光标精灵区）。 */
void vbe24_shadow_blit_rect(int x, int y, int w, int h) {
    if (!g_shadow || !lfb) return;
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    /* 裁剪上界取“影子实际尺寸”，不是显示尺寸：shadow_mode=2 时影子只有
     * 640x480，按 GFX24_W/H 裁会读出 g_shadow 末尾之外。 */
    if (x + w > (int)g_shadow_w) w = (int)g_shadow_w - x;
    if (y + h > (int)g_shadow_h) h = (int)g_shadow_h - y;
    if (x + w > GFX24_W) w = GFX24_W - x;
    if (y + h > GFX24_H) h = GFX24_H - y;
    if (w <= 0 || h <= 0) return;
    for (int j = 0; j < h; j++) {
        int dy = y + j;
        const uint8_t *s = g_shadow + (uint32_t)dy * g_shadow_pitch
                                     + (uint32_t)x * 3u;
        volatile uint8_t *p = lfb + (uint32_t)dy * g_pitch
                                  + (uint32_t)x * g_stride;
        for (int i = 0; i < w; i++) {
            if (layout_packed4()) {
                *(volatile uint32_t *)p = (uint32_t)s[0] | ((uint32_t)s[1] << 8)
                    | ((uint32_t)s[2] << 16) | (0xFFu << 24);
            } else {
                p[g_b] = s[0]; p[g_g] = s[1]; p[g_r] = s[2];
                if (g_stride == 4u) p[g_x] = 0xFFu;
            }
            s += 3u; p += g_stride;
        }
    }
}
/* ---- A.1211 离屏 surface 目标 / 后台缓冲采样 / 回扫等待（kernel 内部） -------- */

void vbe24_surf_target(const uint8_t *buf, uint32_t pitch,
                       int ox, int oy, int w, int h) {
    g_surf = (uint8_t *)buf;
    g_surf_pitch = pitch; g_surf_w = (uint32_t)w; g_surf_h = (uint32_t)h;
    g_surf_ox = ox; g_surf_oy = oy;
}
void vbe24_surf_off(void) { g_surf = 0; }

/* 把 surface 局部矩形 (sx,sy,sw,sh) 合成进整屏后台缓冲的 (dx,dy)。 */
void vbe24_surf_blit_to_back(int sx, int sy, int sw, int sh, int dx, int dy) {
    if (!g_surf || !g_shadow) return;
    /* 源矩形也必须夹到 surface 实际尺寸：调用方传错尺寸时不能读穿 g_surf。 */
    if (sx < 0) { sw += sx; sx = 0; }
    if (sy < 0) { sh += sy; sy = 0; }
    if (sx + sw > (int)g_surf_w) sw = (int)g_surf_w - sx;
    if (sy + sh > (int)g_surf_h) sh = (int)g_surf_h - sy;
    if (dx < 0) { sw += dx; dx = 0; }
    if (dy < 0) { sh += dy; dy = 0; }
    if (dx + sw > (int)g_shadow_w) sw = (int)g_shadow_w - dx;
    if (dy + sh > (int)g_shadow_h) sh = (int)g_shadow_h - dy;
    if (sw <= 0 || sh <= 0) return;
    for (int j = 0; j < sh; j++) {
        const uint8_t *s = g_surf + (uint32_t)(sy + j) * g_surf_pitch
                                 + (uint32_t)sx * 3u;
        uint8_t *d = g_shadow + (uint32_t)(dy + j) * g_shadow_pitch
                               + (uint32_t)dx * 3u;
        for (int i = 0; i < sw; i++) {
            d[(uint32_t)i * 3u]     = s[(uint32_t)i * 3u];
            d[(uint32_t)i * 3u + 1] = s[(uint32_t)i * 3u + 1];
            d[(uint32_t)i * 3u + 2] = s[(uint32_t)i * 3u + 2];
        }
    }
}

/* 只读后台缓冲（影子）像素；影子未启用时回读 LFB。供玻璃背景采样。 */
uint32_t vbe24_back_getpx(int x, int y) {
    if (g_shadow) {
        if (x < 0 || x >= (int)g_shadow_w || y < 0 || y >= (int)g_shadow_h) return 0;
        const uint8_t *p = g_shadow + (uint32_t)y * g_shadow_pitch
                                   + (uint32_t)x * 3u;
        return ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[0];
    }
    if (!lfb || x < 0 || x >= GFX24_W || y < 0 || y >= GFX24_H) return 0;
    volatile uint8_t *p = lfb + (uint32_t)y * g_pitch + (uint32_t)x * g_stride;
    return ((uint32_t)p[g_r] << 16) | ((uint32_t)p[g_g] << 8) | (uint32_t)p[g_b];
}

/* 等待垂直回扫窗口。返回 1 = 读到真实回扫状态并等到回扫；0 = 端口状态静态
 * （无 VGA 回扫寄存器），调用方改用固定节拍。QEMU std VGA 下 0x3DA bit3
 * 随扫描期翻转；两次采样同值即判为不可读。 */
int vbe24_wait_retrace(void) {
    uint8_t a = inb(0x3DA), b = inb(0x3DA);
    if ((a & 0x08u) == (b & 0x08u)) return 0;
    int spins = 200000;
    while ((inb(0x3DA) & 0x08u) == 0 && --spins) ;
    if (!spins) return 0;
    return 1;
}

void     gfx24_putpx(int x, int y, uint32_t rgb) {
    if (!lfb || x < 0 || x >= GFX24_W || y < 0 || y >= GFX24_H) return;
    put3(x, y, rgb);
}

uint32_t gfx24_getpx(int x, int y) {
    if (dst_active()) {
        int lx = g_surf ? x - g_surf_ox : x;
        int ly = g_surf ? y - g_surf_oy : y;
        if (lx < 0 || lx >= (int)dst_w() || ly < 0 || ly >= (int)dst_h()) return 0;
        const uint8_t *p = dst_base() + (uint32_t)ly * dst_pitch()
                                   + (uint32_t)lx * 3u;
        return ((uint32_t)p[2] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[0];
    }
    if (!lfb || x < 0 || x >= GFX24_W || y < 0 || y >= GFX24_H) return 0;
    volatile uint8_t *p = lfb + (uint32_t)y * g_pitch
                              + (uint32_t)x * g_stride;
    return ((uint32_t)p[g_r] << 16) | ((uint32_t)p[g_g] << 8) | (uint32_t)p[g_b];
}

/* 影子种子：分配后把当前 LFB 左上角区域拷进影子。kvmalloc 复用空闲 extent
 * 时不清零（新帧才逐字节清零），影子若留旧堆数据，后续被遮挡区一旦露出会
 * 烙上与本屏无关的杂色；首帧先与屏幕对齐。sink 关闭时 getpx 读 LFB。 */
static void shadow_seed_from_lfb(void) {
    if (!g_shadow) return;
    /* v2.91.1 P3 (#243/"重启仍花屏"): 旧实现把当前 LFB 整屏拷进影子。热重启
     * / VMware 关 CPU 后 VRAM 里残留的是上次崩溃帧的彩色噪声，拷贝等于把
     * 脏数据当成"已绘制内容"：本帧 damage 未覆盖的区域会永久沿用这些噪声
     * （开始菜单左上角、任务栏条带等）。改为种子清成纯黑，未重绘区域只可能
     * 是干净底色，绝不再继承 LFB 残留。 */
    int sh = (int)g_shadow_h;
    uint32_t bytes = (uint32_t)sh * g_shadow_pitch;
    volatile uint8_t *p = (volatile uint8_t *)g_shadow;
    for (uint32_t i = 0; i < bytes; i++) p[i] = 0;
    ser_write("GUI:shadow seed=zero (lfb inherit disabled)\n");
}

/* Fixed picture.  Coordinates/colours are asserted byte-for-byte by
 * tests/gfx24_regress.py; changing anything here requires updating that
 * suite.  Everything is at y >= 120 so the shell's top-row prompt and
 * the software cursor cannot disturb the sampled pixels. */
void gfx24_demo(void) {
    static const uint32_t bars[8] = {
        0x000000, 0xFF0000, 0x00FF00, 0xFFFF00,
        0x0000FF, 0xFF00FF, 0x00FFFF, 0xFFFFFF
    };
    gfx24_clear(0x0C0C0C);                      /* v2.37 unified theme backdrop */
    gfx24_rect(100, 120, 100, 100, 0xFF0000);  /* red   */
    gfx24_rect(250, 120, 100, 100, 0x00FF00);  /* green */
    gfx24_rect(100, 270, 100, 100, 0x0000FF);  /* blue  */
    gfx24_rect(250, 270, 100, 100, 0xFFFFFF);  /* white */
    /* 256-step red/blue ramp: proves all 8 bits of R and B survive. */
    for (int x = 0; x < GFX24_W; x++) {
        uint32_t r = (uint32_t)(x * 255 / (GFX24_W - 1));
        gfx24_rect(x, 420, 1, 40, CON_RGB(r, 0, 255 - r));
    }
    for (int i = 0; i < 8; i++)
        gfx24_rect(i * 100, 500, 100, 80, bars[i]);
}

/* ---- render back-end (text cells) -------------------------------------- */
static void bochs_layout(void) {
    g_pitch = GFX24_PITCH;
    g_stride = 3;
    g_b = 0; g_g = 1; g_r = 2; g_x = 3;
    svga_backend = 0;
}

/* QEMU's -vga vmware is built on the common VGA core and STILL answers
 * the Bochs dispi ID port, but its LFB is in BAR1, not at the legacy
 * 0xE0000000 fallback.  Choose by PCI identity first: if a VMware SVGA II
 * function exists it wins, otherwise dispi (QEMU -vga std / Bochs). */
static int v24_enter_bochs(int w, int h, int bpp) {
    uint16_t id = dispi_read(DISPI_ID);

    if (id >= 0xB0C0u && id <= 0xB0C5u) {
        s_dispi_seen = 1;
        /* QEMU -vga std / Bochs: native 24bpp BGR LFB. */
        bochs_layout();
        lfb_phys = find_lfb();
        v24_bpp_now = (uint8_t)bpp;
        v24_stride_now_ = (uint8_t)(bpp == 32 ? 4 : 3);
        g_stride = v24_stride_now_;
        g_pitch  = (uint32_t)w * g_stride;
        {
            uint32_t need = g_pitch * (uint32_t)h;
            if (lfb_bar_bytes < need) {
                diag_copy(s_bochs_fail, sizeof s_bochs_fail, "dispi VRAM bar too small");
                return -2;    /* 长度按 pitch*h，不写死 3 MiB */
            }
            if (!vbe_lfb_map(lfb_phys, need)) {
                diag_copy(s_bochs_fail, sizeof s_bochs_fail, "dispi LFB map failed");
                return -2;
            }
        }
        lfb = (volatile uint8_t *)lfb_phys;

        dispi_write(DISPI_ENABLE, 0);
        dispi_write(DISPI_XRES, (uint16_t)w);
        dispi_write(DISPI_YRES, (uint16_t)h);
        dispi_write(DISPI_BPP, (uint16_t)bpp);
        dispi_write(DISPI_VIRT_WIDTH, (uint16_t)w);
        dispi_write(DISPI_VIRT_HEIGHT, (uint16_t)h);   /* 虚拟高跟随实际高度 */
        dispi_write(DISPI_X_OFFSET, 0);
        dispi_write(DISPI_Y_OFFSET, 0);
        dispi_write(DISPI_ENABLE,
                    DISPI_ENABLED | DISPI_LFB_ENABLED | DISPI_NOCLEARMEM);

        if (dispi_read(DISPI_XRES) != (uint16_t)w ||
            dispi_read(DISPI_YRES) != (uint16_t)h ||
            dispi_read(DISPI_BPP) != (uint16_t)bpp) {
            dispi_write(DISPI_ENABLE, 0);
            diag_copy(s_bochs_fail, sizeof s_bochs_fail, "dispi readback mismatch");
            return -3;
        }
        active = 1;
        return 0;
    }
    diag_copy(s_bochs_fail, sizeof s_bochs_fail, "dispi ID port absent");
    return -1;
}

/* VMware Workstation / QEMU -vga vmware: SVGA II, 32bpp XRGB.
 * The RGB24 drawing API is unchanged; only the pixel layout differs. */
static int v24_enter_svga(int w, int h) {
    svga_surface_t s;
    if (svga_mode_set(w, h, &s) != 0) return -2;
    lfb_phys      = s.phys;
    lfb_bar_bytes = s.bytes;
    lfb           = (volatile uint8_t *)s.phys;
    g_pitch   = s.pitch;
    g_stride  = s.stride;
    g_r = s.off_r; g_g = s.off_g; g_b = s.off_b; g_x = s.off_x;
    svga_backend = 1;
    active = 1;
    /* v2.72: no clear here -- render.c's switch_backend() calls
     * be->clear(clear_bg) + a full repaint immediately after enter(), and
     * doing it twice is a visible full-screen flash on the SVGA path
     * (the host re-blits the whole surface at 25 Hz). */
    return 0;
}

static void v24_dec(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(b[--n]);
}

static void v24_apply_geom(int w, int h, int bpp, const char *src) {
    int cw = (font_scale == 0) ? 8 : (font_scale == 2 ? 16 : 8);
    int ch = (font_scale == 2) ? 32 : (font_scale == 0 ? 8 : 16);
    be_vbe24.pixel_w = (uint16_t)w;
    be_vbe24.pixel_h = (uint16_t)h;
    be_vbe24.bpp     = (uint16_t)bpp;
    be_vbe24.cols    = (uint16_t)(w / cw);
    be_vbe24.rows    = (uint16_t)(h / ch);
    disp_set_mode(w, h);
    ser_write("GFX:mode="); v24_dec((uint32_t)w);
    ser_write("x"); v24_dec((uint32_t)h);
    ser_write("x"); v24_dec((uint32_t)bpp);
    ser_write(" src="); ser_write(src); ser_write("\n");
}

static int v24_enter(void) {
    /* v2.83 R16 P3 六级回退：1280×1024×32(SVGA) → 1280×1024×24(dispi)
     * → 1024×768×32(SVGA) → 1024×768×24(dispi) → 800×600×24 → 640×480×24。
     * svga_mode_set 非 0 即该级失败，直接下一级；1024/800 档不得回归。
     * display_force_mode() 可把首选级钉到指定尺寸（验收两种分辨率用）。 */
    typedef struct { int w, h, bpp; } v24_mode_t;
    v24_mode_t cand[8] = {
        {1280, 1024, 32}, {1280, 1024, 24},
        {1024,  768, 32}, {1024,  768, 24},
        { 800,  600, 32}, { 800,  600, 24},
        { 640,  480, 32}, { 640,  480, 24}
    };
    int nc = 8;
    s_diag[0] = 0; s_bochs_fail[0] = 0; s_dispi_seen = 0;
    int svga_seen = svga_probe();
    if (g_force_w && g_force_h) {
        cand[6].w = g_force_w; cand[6].h = g_force_h; cand[6].bpp = 32;
        cand[7].w = g_force_w; cand[7].h = g_force_h; cand[7].bpp = 24;
        /* 强制级排最前：把 [6],[7] 与 [0],[1] 交换 */
        for (int k = 0; k < 2; k++) {
            v24_mode_t t = cand[k];
            cand[k] = cand[6 + k];
            cand[6 + k] = t;
        }
    }
    for (int i = 0; i < nc; i++) {
        v24_wv = cand[i].w;
        v24_hv = cand[i].h;
        const char *src = (i < 2) ? "bochs" : "fallback-bochs";
        ser_write("GFX:try "); v24_dec((uint32_t)cand[i].w);
        ser_write("x"); v24_dec((uint32_t)cand[i].h);
        ser_write("x"); v24_dec((uint32_t)cand[i].bpp); ser_write("\n");
        if (svga_seen && cand[i].bpp == 32) {
            if (v24_enter_svga(cand[i].w, cand[i].h) == 0) {
                v24_apply_geom(cand[i].w, cand[i].h, 32, "svga");
                return 0;
            }
            svga_mode_off();
            bochs_layout();
        }
        if (v24_enter_bochs(cand[i].w, cand[i].h, cand[i].bpp) == 0) {
            v24_apply_geom(cand[i].w, cand[i].h, cand[i].bpp, src);
            return 0;
        }
    }
    v24_wv = DISP_W; v24_hv = DISP_H;
    /* 汇总失败原因供桌面入口打印 / 串口取证（v2.92.7）。 */
    if (svga_seen) {
        diag_copy(s_diag, sizeof s_diag, "SVGA II: ");
        int n = 0;
        while (s_diag[n]) n++;
        const char *why = svga_last_fail();
        int m = 0;
        while (why[m] && n < (int)sizeof(s_diag) - 1) s_diag[n++] = why[m++];
        s_diag[n] = 0;
    } else if (!s_dispi_seen) {
        diag_copy(s_diag, sizeof s_diag,
                  "no SVGA II PCI device and no Bochs dispi ID port");
    } else {
        diag_copy(s_diag, sizeof s_diag,
                  s_bochs_fail[0] ? s_bochs_fail : "dispi mode failed");
    }
    return -1;
}

/* v2.92.7: human-readable last mode-set failure for the desktop entry. */
const char *vbe24_last_diag(void) {
    return s_diag[0] ? s_diag : "vbe24 backend not probed yet";
}

static void v24_leave(void) {
    if (svga_backend) svga_mode_off();
    else              dispi_write(DISPI_ENABLE, 0);
    mc_valid = 0;
    active = 0;
    lfb = (volatile uint8_t *)0;
    /* Keep the last pixel layout: `display` and gfx_info(BACKEND) can
     * still tell the user which device supplied the surface.  enter()
     * always resets the layout before the next switch. */
}

static void v24_clear(uint32_t bg_rgb) {
    mc_invalidate();
    fill(0, 0, GFX24_W, GFX24_H, bg_rgb);
}

static uint32_t dim_rgb(uint32_t c) {
    return CON_RGB(CON_RGB_R(c) >> 1, CON_RGB_G(c) >> 1,
                   CON_RGB_B(c) >> 1);
}
static void resolve_colors(const con_cell_t *c, uint32_t *f, uint32_t *b) {
    uint32_t fi = c->fg, bi = c->bg;
    if (c->attrs & CON_ATTR_INVERSE) { uint32_t t = fi; fi = bi; bi = t; }
    if (c->attrs & CON_ATTR_HIDDEN)  fi = bi;
    if (c->attrs & CON_ATTR_DIM)     fi = dim_rgb(fi);
    *f = fi & 0x00FFFFFFu;
    *b = bi & 0x00FFFFFFu;
}

static void draw_narrow(int ox, int oy, const con_cell_t *c,
                        uint32_t f, uint32_t b) {
    /* #58: inked box inside the cell with blank spacing, at every scale.
     * Source glyph is 8x8; dest cell = cw x ch = (8 or 16) x (8/16/32). */
    int cw = v24_cw(), ch = v24_ch();
    int hx = cw / 8;               /* horizontal stretch factor          */
    fill(ox, oy, cw, ch, b);
    if (c->cp) {
        const unsigned char *g = render_font_glyph((unsigned char)c->cp);
        /* The 16-byte glyph already fills a scale-1 cell (8×16px).
         * To keep the scaling invariant we subtract 1 from font_scale when
         * indexing into the new font, so that font_scale==1 means "no stretch"
         * (each output pixel reads exactly one font byte).                  */
        int vshift = font_scale > 1 ? font_scale - 1 : 0;
        int bold   = (c->attrs & CON_ATTR_BOLD) ? 1 : 0;
        for (int j = 0; j < ch; j++) {
            unsigned row = g[j >> vshift];
            int italic_off = (c->attrs & CON_ATTR_ITALIC) &&
                        (j >> vshift) < 5 ? hx : 0;
            for (int i = 0; i < 7; i++) {
                if (!(row & (1u << (7 - i)))) continue;
                for (int sx = 0; sx < hx; sx++) {
                    int dx = i * hx + sx + italic_off;
                    if (dx >= 7 * hx) continue;
                    put3(ox + dx, oy + j, f);
                    if (bold && dx + 1 < 7 * hx)
                        put3(ox + dx + 1, oy + j, f);
                }
            }
        }
    }
    if (c->attrs & CON_ATTR_UNDERLINE) fill(ox, oy + ch - 1, cw, 1, f);
    if (c->attrs & CON_ATTR_STRIKE)
        fill(ox, oy + (ch * 10) / 16, cw, 1, f);
}

static void draw_wide(int ox, int oy, const con_cell_t *c,
                      uint32_t f, uint32_t b) {
    const uint8_t *g = render_font_hz(c->cp);
    /* Cell footprint is ALWAYS 2 cols x 1 row.  Scale 0 squeezes the
     * 16x16 glyph vertically to 16x8; scale 2 doubles both axes. */
    int cw = v24_cw(), ch = v24_ch();
    int w = cw * 2, hx = cw / 8;
    fill(ox, oy, w, ch, b);
    int bold = (c->attrs & CON_ATTR_BOLD) ? 1 : 0;
    if (g) {
        for (int j = 0; j < ch; j++) {
            int src = (font_scale == 0) ? j * 2 : j >> (font_scale - 1);
            unsigned row = ((unsigned)g[2 * src] << 8) | g[2 * src + 1];
            for (int i = 0; i < 16; i++) {
                if (!(row & (1u << (15 - i)))) continue;
                for (int sx = 0; sx < hx; sx++) {
                    put3(ox + i * hx + sx, oy + j, f);
                    if (bold && i * hx + sx + 1 < w)
                        put3(ox + i * hx + sx + 1, oy + j, f);
                }
            }
        }
    }
    if (c->attrs & CON_ATTR_UNDERLINE) fill(ox, oy + ch - 1, w, 1, f);
    if (c->attrs & CON_ATTR_STRIKE)    fill(ox, oy + ch / 2, w, 1, f);
}

static void v24_draw_cell(int gx, int gy, const con_cell_t *c) {
    if (!lfb) return;
    if (gx < 0 || gx * v24_cw() >= GFX24_W ||
        gy < 0 || gy * v24_ch() >= GFX24_H) return;
    if (c->flags == CELL_F_WIDE_R) return;
    uint32_t f, b;
    resolve_colors(c, &f, &b);
    int ox = gx * v24_cw(), oy = gy * v24_ch();
    if (c->flags == CELL_F_WIDE_L) draw_wide(ox, oy, c, f, b);
    else                           draw_narrow(ox, oy, c, f, b);
}

static void v24_set_cursor(int x, int y) { (void)x; (void)y; }

/* Shift framebuffer pixels up by n cell-rows; fill scrolled-in area with bg.
 *
 * The move is a verbatim byte copy (no channel reordering), so it can run
 * word-at-a-time regardless of the 3-byte Bochs BGR vs 4-byte SVGA BGRX
 * layout.  Both `shift` and `keep` are multiples of the line pitch, and the
 * LFB base is page-aligned, so every word access is aligned.  Upward scroll
 * is an overlapping move with dest < src; a forward copy is safe.
 *
 * perf: under TCG every volatile MMIO byte access exits the translator to
 * the VGA emulation; the old byte loop paid one trap per byte for a 1.38 MiB
 * shift.  Copying 4 bytes per access cuts the trap count ~4x. */
static void lfb_move_up(uint32_t dst, uint32_t src, uint32_t len) {
    uint32_t i = 0;
    for (; i + 4u <= len; i += 4u) {
        *(volatile uint32_t *)(lfb + dst + i) =
            *(volatile uint32_t *)(lfb + src + i);
    }
    for (; i < len; i++)
        lfb[dst + i] = lfb[src + i];
}

static int v24_scroll(int n, uint32_t bg_rgb) {
    if (n <= 0 || n >= be_vbe24.rows) return -1;
    int ch = v24_ch();
    /* v2.66: the mouse arrow is raw LFB pixels that no dirty tracking
     * sees.  A pixel-shift scroll would carry the arrow pixels up with
     * the text and leave the save buffer stale (restore then smears old
     * rows over the glyphs -- "characters eaten by the cursor").  Wipe
     * the arrow by force-repainting its cell rect from the grid, shift
     * clean pixels, then redraw the arrow at the SAME screen position. */
    int had = mc_valid;
    if (had) {
        mc_valid = 0;                       /* suppress sprite during heal */
        if (mc_dirty_cb) mc_dirty_cb(mc_x, mc_y, mc_w, mc_h);
    }
    uint32_t shift = (uint32_t)n * ch * g_pitch;
    uint32_t keep   = (uint32_t)(be_vbe24.rows - n) * ch * g_pitch;
#ifdef CATOS_BENCH
    uint64_t _s0 = perf_now();
#endif
    /* Word-wide forward move: source sits above the destination (shift > 0),
     * so a low-to-high walk never reads a byte that was already written. */
    lfb_move_up(0, shift, keep);
    fill(0, (be_vbe24.rows - n) * ch, GFX24_W, n * ch, bg_rgb);
#ifdef CATOS_BENCH
    g_sp_scroll_cycles += perf_now() - _s0;
    g_sp_scroll_calls++;
    g_sp_scroll_bytes += keep;
#endif
    if (had) mc_save_and_draw(mc_x, mc_y);
    return 0;
}
static void v24_draw_cursor(int x, int y, uint32_t fg_rgb) {
    /* v2.21: EMPTY cell -> 1 px UNDERLINE on the cell's last scanline
     * (not the old #58 8x8 block).  render.c draws a glyph cell as
     * reverse video instead, and blinks this underline every 0.5 s. */
    fill(x * v24_cw(), y * v24_ch() + v24_ch() - 1, v24_cw(), 1,
         fg_rgb & 0x00FFFFFFu);
}

/* v2.25: change the glyph scale at runtime.  Updates this backend's
 * grid metrics; render.c does the reflow and full redraw. */
static int v24_set_scale(int s) {
    if (s < 0 || s > 2) return CON_EINVAL;
    font_scale = s;
    be_vbe24.cols = (uint16_t)(GFX24_W / v24_cw());
    be_vbe24.rows = (uint16_t)(GFX24_H / v24_ch());
    be_vbe24.cell_w = (uint16_t)v24_cw();
    be_vbe24.cell_h = (uint16_t)v24_ch();
    /* v2.72: no gfx24_clear() here.  At boot `size_restore()` runs right
     * after the mode switch, which already cleared the frame once; a third
     * full-frame write to a VMware SVGA surface that the host re-blits at
     * 25 Hz is one of the visible "flashes" during the first seconds.
     * The caller (render.c) owns the frame: it repaints every cell at the
     * new scale anyway, and every cell writes its own background. */
    return 0;
}
static void v24_set_palette(uint8_t idx, uint32_t rgb) {
    (void)idx; (void)rgb;          /* truecolour: no hardware CLUT */
}

static void v24_diag(void) {
    char dim[16]; int n = 0;
    { uint32_t w = (uint32_t)be_vbe24.pixel_w, h = (uint32_t)be_vbe24.pixel_h;
      char t[12]; int m = 0;
      if (!w) w = 1; while (w) { t[m++] = (char)('0' + w % 10); w /= 10; }
      while (m) dim[n++] = t[--m];
      dim[n++] = 'x';
      if (!h) h = 1; m = 0; while (h) { t[m++] = (char)('0' + h % 10); h /= 10; }
      while (m) dim[n++] = t[--m];
      m = 0; { uint32_t b = (uint32_t)v24_bpp_now;
        if (!b) b = 24; while (b) { t[m++] = (char)('0' + b % 10); b /= 10; }
        while (m) dim[n++] = t[--m]; }
      dim[n] = 0; }
    if (svga_backend) {
        con_write("vbe24 backend: VMware SVGA II "); con_write(dim);
        con_write("bpp XRGB (RGB24 API)\n"
                  "4 B/px, host FIFO UPDATE at 25 Hz, no pan / no MTRR\n");
    } else {
        con_write("vbe24 backend: Bochs dispi "); con_write(dim);
        con_write("bpp LFB\n"
                  "B/px BGR, pitch/fb 随模式重算, no pan / no MTRR\n");
    }
    con_write("vbe24 text cells: scale 0=8x8, 1=8x16, 2=16x32 (`size small|normal|large`); gfx_info/gfx_rect/gfx_blit (kernel writes)\n");
    con_write("pitch=0x");
    char b[2];
    for (int i = 7; i >= 0; i--) {
        b[0] = "0123456789ABCDEF"[(g_pitch >> (i * 4)) & 15];
        b[1] = 0;
        con_write(b);
    }
    con_write(" stride=");
    b[0] = (char)('0' + g_stride); b[1] = 0;
    con_write(b);
    con_write("\nlfb=0x");
    for (int i = 7; i >= 0; i--) {
        b[0] = "0123456789ABCDEF"[(lfb_phys >> (i * 4)) & 15];
        b[1] = 0;
        con_write(b);
    }
    con_write(" bar=0x");
    for (int i = 7; i >= 0; i--) {
        b[0] = "0123456789ABCDEF"[(lfb_bar_bytes >> (i * 4)) & 15];
        b[1] = 0;
        con_write(b);
    }
    con_write("\n");
}

render_be_t be_vbe24 = {
    .name       = "vbe24",
    .cols = DISP_COLS, .rows = DISP_ROWS,
    .pixel_w = DISP_W, .pixel_h = DISP_H,
    .colors = 16777216u, .bpp = 24,
    .attr_mask  = CON_ATTR_ALL,
    .cjk        = 1,
    .sw_blink   = 1,
    .wc_mode    = 0,
    .hw_scroll  = 0,
    .mode       = CON_MODE_VBE24,
    .enter      = v24_enter,
    .leave      = v24_leave,
    .clear      = v24_clear,
    .draw_cell  = v24_draw_cell,
    .set_cursor = v24_set_cursor,
    .set_palette= v24_set_palette,
    .scroll     = v24_scroll,                 /* fast pixel-shift, no full redraw */
    .draw_cursor= v24_draw_cursor,
    .mouse_cursor = v24_mouse_cursor,
    .mouse_over_repaint = v24_mouse_over_repaint,
    .mouse_cursor_hide = v24_mouse_cursor_hide,
    .mouse_cursor_show = v24_mouse_cursor_show,
    .mouse_cursor_still = v24_mouse_cursor_still,
    .mouse_cursor_shape = v24_mouse_cursor_shape,
    .diag       = v24_diag,
    .cell_w     = 8, .cell_h = 16,
    .set_scale  = v24_set_scale
};
