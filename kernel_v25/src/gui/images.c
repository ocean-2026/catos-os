/*
 * images.c -- 图片查看器（BLK_CANVAS 承载，规格 §7 组件层）。
 *
 * 解码器：BMP BI_RGB 未压缩 24/32bpp（bottom-up / top-down，32 位丢 alpha
 * 按不透明）、PPM P6、PNG 8 位 color type 0/2/3/6（组件级原生解码，alpha
 * 直通丢弃同 BMP32 口径；回落链 bmp → ppm → png，各自先认魔数再解，不误判）。
 * RLE / 调色板 BMP 压缩明确报不支持。画面 1:1 不缩放、居中、超出按裁剪栈裁；
 * 方向键平移。缓冲运行时帧分配，不入 .bss。不新增进程 / IPC；大文件走
 * fs_read_at 流式读取，不经 fs_entry::data。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "fs.h"
#include "fat.h"
#include "gfx24.h"
#include "png.h"
#include "keyboard.h"
#include "paging.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>
#include "kstring.h"
#include "lang.h"       /* i18n 第一刀：标题/状态 trs 内联对 */

/* 毫秒级启动计时（intr.c 提供；本地声明避免拉入中断帧结构）。 */
extern uint32_t uptime_ms(void);

#define VP_W        560
#define IM_VP_MIN_H  120
#define VP_H        400
#define IM_MAX_PAGES 400
#define IM_ROWBUF   3204

static char        im_path[FS_PATH_MAX];
static char        im_name[FS_NAME_MAX];
static char        im_status[140];
static int         im_w, im_h;
static int         im_ok;
static int         im_rc;               /* 最近一次开图分类结果（IM_*） */
static char        im_ext[8];           /* 拒绝时记录的扩展名（大写） */
static int         im_off_x, im_off_y;
static uint32_t    im_dec_us;
static uint32_t    im_inst_id;         /* registry 登记句柄，0 = 未登记（P4-c） */
static int         im_key(int code, void *ud);

static block_id    im_root;
static block_id    im_vp;              /* 视口容器：声明式 grow=1，裁剪交给裁剪栈 */
static block_id    im_img_blk;
static block_id    im_status_blk;
static uint8_t    *im_buf;
static uint32_t    im_phys[IM_MAX_PAGES];
static int         im_pages;

/* 在开判定：活跃身份只认 registry 登记句柄（04-C3.3 F-1），不另存私有 active。 */
static int im_is_open(void) { return im_inst_id != 0; }

/* ---- 小字符串助手 ------------------------------------------------------- */

static int xlen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
static void xcopy(char *d, int cap, const char *s) {
    int n = xlen(s); if (n > cap - 1) n = cap - 1;
    for (int i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
}
static void xcat(char *d, int cap, const char *s) {
    int o = xlen(d); int n = xlen(s);
    for (int i = 0; i < n && o < cap - 1; i++) d[o++] = s[i];
    d[o] = 0;
}
static void xnum(char *d, int cap, uint32_t v) {
    char tmp[12]; int m = 0;
    if (v == 0) tmp[m++] = '0';
    while (v) { tmp[m++] = (char)('0' + v % 10); v /= 10; }
    int o = xlen(d);
    while (m && o < cap - 1) d[o++] = tmp[--m];
    d[o] = 0;
}

/* 有符号十进制（平移偏移可为负；xnum 只收 uint32，先加符号再走无符号路径）。 */
static void xsnum(char *d, int cap, int v) {
    if (v < 0) { xcat(d, cap, "-"); v = -v; }
    xnum(d, cap, (uint32_t)v);
}

static int im_ext_ok(const char *name) {
    int dot = -1;
    for (int k = 0; k < xlen(name); k++) if (name[k] == '.') dot = k;
    if (dot < 0) return 0;
    const char *e = name + dot;
    if ((e[1] == 'b' || e[1] == 'B') && (e[2] == 'm' || e[2] == 'M') &&
        (e[3] == 'p' || e[3] == 'P') && e[4] == 0) return 1;
    if ((e[1] == 'p' || e[1] == 'P') && (e[2] == 'p' || e[2] == 'P') &&
        (e[3] == 'm' || e[3] == 'M') && e[4] == 0) return 1;
    if ((e[1] == 'p' || e[1] == 'P') && (e[2] == 'n' || e[2] == 'N') &&
        (e[3] == 'g' || e[3] == 'G') && e[4] == 0) return 1;
    return 0;
}

/* 取扩展名（大写），用于"格式 GIF 不支持（支持 BMP/PPM/PNG）"这类提示。 */
static void im_extract_ext(const char *name, char *out, int cap) {
    out[0] = 0;
    const char *dot = 0;
    for (const char *q = name; *q; q++) if (*q == '.') dot = q;
    if (!dot) return;
    const char *e = dot + 1; int i = 0;
    while (*e && i < cap - 1) {
        char c = *e++;
        out[i++] = (c >= 'a' && c <= 'z') ? (char)(c - 32) : c;
    }
    out[i] = 0;
}

/* ---- 帧缓冲 ------------------------------------------------------------- */

static void im_free_buf(void) {
    for (int p = 0; p < im_pages; p++) frame_free(im_phys[p]);
    im_pages = 0; im_buf = 0;
}

static int im_alloc_buf(int w, int h) {
    int bytes = w * h * 3;
    int pages = (bytes + 4095) / 4096;
    if (pages > IM_MAX_PAGES) return -1;
    for (int p = 0; p < pages; p++) {
        uint32_t pa = frame_alloc();
        if (!pa) { im_free_buf(); return -1; }
        im_phys[p] = pa;
    }
    im_pages = pages;
    im_buf = (uint8_t *)im_phys[0];
    memset(im_buf, 0, bytes);
    return 0;
}

/* 可区分的解码结果：便于把"文件不存在 / 扩展名不在白名单 / 解码失败"分开提示，
 * 不再统一落到笼统的"不支持的格式"。 */
enum {
    IM_OK = 0,
    IM_OPEN_FAIL = -1,     /* 文件不存在 / 读不到头 */
    IM_EXT_UNSUPPORTED = -2,
    IM_BMP_RLE = -3,
    IM_BMP_BPP = -4,
    IM_BMP_BAD = -5,
    IM_PPM_BAD = -6,
    IM_PNG_BAD = -7,
    IM_NO_SAMPLE = -8,
};

static char im_reason[120];      /* 最近一次失败的具体原因（带 bpp/comp） */

static uint16_t rd_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static int32_t rd_i32(const uint8_t *p) {
    return (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24));
}

static int im_decode_ppm(const char *path) {
    char hdr[256];
    int n = fs_read_at(path, hdr, 0, sizeof(hdr) - 1);
    if (n <= 0) { xcopy(im_reason, sizeof(im_reason), "open failed"); return IM_OPEN_FAIL; }
    hdr[n] = 0;
    if (hdr[0] != 'P' || hdr[1] != '6') { xcopy(im_reason, sizeof(im_reason), "ppm header bad"); return IM_PPM_BAD; }

    int p = 2;
    int vals[3] = { 0, 0, 0 };
    for (int v = 0; v < 3; v++) {
        while (hdr[p] == ' ' || hdr[p] == '\t' || hdr[p] == '\n' || hdr[p] == '\r' || hdr[p] == '#') {
            if (hdr[p] == '#') while (hdr[p] && hdr[p] != '\n') p++;
            else p++;
        }
        while (hdr[p] >= '0' && hdr[p] <= '9') {
            vals[v] = vals[v] * 10 + (hdr[p] - '0'); p++;
        }
    }
    int w = vals[0], h = vals[1];
    if (w <= 0 || h <= 0 || w > 800 || h > 600) { xcopy(im_reason, sizeof(im_reason), "ppm dims bad"); return IM_PPM_BAD; }
    int data_off = p;

    if (im_alloc_buf(w, h) < 0) return IM_PPM_BAD;
    static uint8_t row[3204];
    for (int y = 0; y < h; y++) {
        int got = fs_read_at(path, (char *)row, data_off + y * w * 3, w * 3);
        if (got < w * 3) { xcopy(im_reason, sizeof(im_reason), "ppm truncated"); return IM_PPM_BAD; }
        for (int x = 0; x < w; x++) {
            uint8_t *d = im_buf + (y * w + x) * 3;
            d[0] = row[x * 3]; d[1] = row[x * 3 + 1]; d[2] = row[x * 3 + 2];
        }
    }
    im_w = w; im_h = h;
    return IM_OK;
}

static int im_decode_bmp(const char *path) {
    uint8_t hdr[64];
    int n = fs_read_at(path, (char *)hdr, 0, sizeof(hdr));
    if (n <= 0) { xcopy(im_reason, sizeof(im_reason), "open failed"); return IM_OPEN_FAIL; }
    if (n < 34) { xcopy(im_reason, sizeof(im_reason), "bmp header truncated"); return IM_BMP_BAD; }
    if (hdr[0] != 'B' || hdr[1] != 'M') { xcopy(im_reason, sizeof(im_reason), "not a bmp"); return IM_BMP_BAD; }
    uint32_t data_off = rd_u16(hdr + 10);
    int32_t info = rd_i32(hdr + 14);
    if (info < 40) { xcopy(im_reason, sizeof(im_reason), "bmp info<40"); return IM_BMP_BAD; }
    int32_t wh = rd_i32(hdr + 22);
    int32_t w = rd_i32(hdr + 18);
    int bpp = rd_u16(hdr + 28);
    uint32_t comp = (uint32_t)rd_i32(hdr + 30);
    if (comp != 0) { xcopy(im_reason, sizeof(im_reason), "bmp RLE compressed"); return IM_BMP_RLE; }
    if (bpp != 24 && bpp != 32) {
        char nb[8]; xnum(nb, sizeof(nb), (uint32_t)bpp);
        xcopy(im_reason, sizeof(im_reason), "bmp bpp=");
        xcat(im_reason, sizeof(im_reason), nb);
        xcat(im_reason, sizeof(im_reason), " unsupported (24/32)");
        return IM_BMP_BPP;
    }
    if (w <= 0 || w > 800) { xcopy(im_reason, sizeof(im_reason), "bmp width bad"); return IM_BMP_BAD; }
    int topdown = wh < 0;
    int h = topdown ? -wh : wh;
    if (h <= 0 || h > 600) { xcopy(im_reason, sizeof(im_reason), "bmp height bad"); return IM_BMP_BAD; }

    int bpc = bpp / 8;
    int stride = ((w * bpc + 3) & ~3);
    if (stride > IM_ROWBUF) { xcopy(im_reason, sizeof(im_reason), "bmp stride too wide"); return IM_BMP_BAD; }

    if (im_alloc_buf(w, h) < 0) return IM_BMP_BAD;
    static uint8_t row[IM_ROWBUF];
    for (int y = 0; y < h; y++) {
        int got = fs_read_at(path, (char *)row, data_off + y * stride, stride);
        if (got < bpc * w) { xcopy(im_reason, sizeof(im_reason), "bmp truncated"); return IM_BMP_BAD; }
        int dst = topdown ? y : (h - 1 - y);
        for (int x = 0; x < w; x++) {
            uint8_t B = row[x * bpc];
            uint8_t G = row[x * bpc + 1];
            uint8_t R = row[x * bpc + 2];
            uint8_t *d = im_buf + (dst * w + x) * 3;
            d[0] = R; d[1] = G; d[2] = B;
        }
    }
    im_w = w; im_h = h;
    return IM_OK;
}

/* ---- PNG 解码（v1：8 位，color type 0/2/3/6；alpha 直通丢弃，同 BMP32 口径） ---- */

/* png_src 适配：把 fs_read_at 的 (path,off,len) 包成随机读回调。
 * PNG 层只顺序推进偏移，按 chunk 分段读；不整文件入内存。 */
static int im_png_read(void *ctx, uint32_t off, void *dst, uint32_t len) {
    return fs_read_at((const char *)ctx, (char *)dst, (int)off, (int)len);
}

/* 逐行落帧：解码器给紧凑 RGB 行，直接按 w*3 步进写进 im_buf（帧已清零）。 */
static int im_png_row(void *ctx, int y, const uint8_t *rgb, int w) {
    (void)ctx;
    uint32_t n = (uint32_t)w * 3u;
    uint8_t *d = im_buf + (uint32_t)y * n;
    for (uint32_t i = 0; i < n; i++) d[i] = rgb[i];
    return 0;
}

static int im_decode_png(const char *path) {
    png_src  src;
    png_info info;
    src.ctx = (void *)path; src.read = im_png_read;
    info.w = 0; info.h = 0; info.color_type = -1; info.bit_depth = 0; info.palette_n = 0;
    int prc = png_probe(&src, &info);
    if (prc != PNG_OK) {
        char nb[8]; xnum(nb, sizeof(nb), (uint32_t)(prc < 0 ? -prc : prc));
        xcopy(im_reason, sizeof(im_reason), "png probe rc=");
        xcat(im_reason, sizeof(im_reason), nb);
        return IM_PNG_BAD;
    }
    if (im_alloc_buf(info.w, info.h) < 0) { xcopy(im_reason, sizeof(im_reason), "png oom"); return IM_PNG_BAD; }
    int drc = png_decode(&src, &info, im_png_row, 0);
    if (drc != PNG_OK) {
        im_free_buf();                 /* 中途失败：帧立即归还，不留半张图 */
        char nb[8]; xnum(nb, sizeof(nb), (uint32_t)(drc < 0 ? -drc : drc));
        xcopy(im_reason, sizeof(im_reason), "png decode rc=");
        xcat(im_reason, sizeof(im_reason), nb);
        return IM_PNG_BAD;
    }
    im_w = info.w; im_h = info.h;
    return IM_OK;
}

/* 默认样例：枚举 /samples 第一个合法扩展名条目；都找不到时留空路径，
 * 由状态行报"未找到示例图片"，不混成格式不支持。 */
static void im_pick_default(char *out, int cap) {
    out[0] = 0;
    char names[32][FS_NAME_MAX];
    int nn = fs_enum_entries("/samples", names, 32);
    for (int i = 0; i < nn; i++) {
        if (im_ext_ok(names[i])) {
            xcopy(out, cap, "/samples/");
            xcat(out, cap, names[i]);
            return;
        }
    }
}

static void im_update_status(void) {
    if (!im_ok) {
        im_status[0] = 0;
        switch (im_rc) {
        case IM_NO_SAMPLE:
            xcopy(im_status, sizeof(im_status), "未找到示例图片（/samples 为空）");
            break;
        case IM_EXT_UNSUPPORTED:
            xcopy(im_status, sizeof(im_status), "格式 ");
            xcat(im_status, sizeof(im_status), im_ext);
            xcat(im_status, sizeof(im_status), " 不支持（支持 BMP/PPM/PNG）");
            break;
        case IM_BMP_RLE:
            xcat(im_status, sizeof(im_status), im_name);
            xcat(im_status, sizeof(im_status), ": BMP RLE 压缩不支持");
            break;
        case IM_BMP_BPP:
            xcat(im_status, sizeof(im_status), im_name);
            xcat(im_status, sizeof(im_status), ": ");
            xcat(im_status, sizeof(im_status), im_reason);
            break;
        case IM_BMP_BAD:
        case IM_PPM_BAD:
        case IM_PNG_BAD:
            xcat(im_status, sizeof(im_status), im_name);
            xcat(im_status, sizeof(im_status), ": ");
            xcat(im_status, sizeof(im_status), im_reason);
            break;
        case IM_OPEN_FAIL:
        default:
            xcat(im_status, sizeof(im_status), im_name);
            xcat(im_status, sizeof(im_status), ": open failed（文件不存在/读不到）");
            break;
        }
    } else {
        xcopy(im_status, sizeof(im_status), im_name);
        xcat(im_status, sizeof(im_status), "  ");
        xnum(im_status, sizeof(im_status), (uint32_t)im_w);
        xcat(im_status, sizeof(im_status), "x");
        xnum(im_status, sizeof(im_status), (uint32_t)im_h);
        xcat(im_status, sizeof(im_status), trs("  off=", "  偏移="));
        xsnum(im_status, sizeof(im_status), im_off_x);
        xcat(im_status, sizeof(im_status), ",");
        xsnum(im_status, sizeof(im_status), im_off_y);
        xcat(im_status, sizeof(im_status), trs("  decode=", "  解码="));
        xnum(im_status, sizeof(im_status), im_dec_us);
        xcat(im_status, sizeof(im_status), "us");
    }
    block *st = btable_get(im_status_blk);
    /* 文本变更：状态行固定 VP_W×16 矩形容器，整行标脏让底色补齐旧尾。 */
    if (st) { st->text = im_status; gui_mark_dirty(st->id); }
}

static blk_spec im_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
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

/* 点击窗口任意位置：raise 置前 + 切回图片查看器自己的键盘钩子。 */
static void im_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    if (!im_is_open()) return;
    gui_focus_set(im_inst_id);
    ser_write("FOCUS:kind=images idx=0\n");
}

/* 2026-12-10：标题条红点的 on_close。原实现把 im_root_click（只 raise+聚焦）
 * 当关闭钮传入，点红点等于什么都没做。 */
static void im_close_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    gui_images_close();
}

void gui_images_close(void) {
    if (!im_is_open()) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(im_root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    uint32_t iid = im_inst_id;
    if (im_root) { b_remove(im_root); im_root = 0; }
    im_vp = im_img_blk = im_status_blk = 0;
    im_free_buf();
    im_inst_id = 0;
    if (iid) inst_unregister(iid);
    /* focus 移交由唯一入口统一完成（04-C3.3 F-4）：跨 kind 取在跑最靠前实例接管；
     * 全表空才清钩子。图片查看器不再私有扫描补位。 */
    gui_focus_set(inst_focus_topmost());
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

static int im_key(int code, void *ud) {
    (void)ud;
    if (!im_is_open()) return 0;
    if (code == 27) { gui_images_close(); return 1; }
    if (!im_ok) return 1;
    switch (code) {
    case KB_LEFT:  im_off_x -= 8; break;
    case KB_RIGHT: im_off_x += 8; break;
    case KB_UP:    im_off_y -= 8; break;
    case KB_DOWN:  im_off_y += 8; break;
    default: return 0;
    }
    block *b = btable_get(im_img_blk);
    if (b) {
        /* 图像平移只改声明偏移 px_x/px_y（相对视口锚点），不落绝对 x/y：
         * 窗口拉高/改宽后偏移语义仍然成立，绝对几何由下一帧 layout 落。 */
        b->px_x = (int16_t)im_off_x;
        b->px_y = (int16_t)im_off_y;
        b->dirty_layout = 1;
        if (im_vp) { btable_get(im_vp)->dirty_layout = 1; gui_mark_dirty(im_vp); }
    }
    im_update_status();
    return 1;
}

void gui_images_open(const char *path) {
    gui_images_close();
    if (!path || !*path) im_pick_default(im_path, sizeof(im_path));
    else                 xcopy(im_path, sizeof(im_path), path);

    im_rc = IM_OPEN_FAIL;
    im_ext[0] = 0;
    im_reason[0] = 0;
    uint32_t t0 = uptime_ms();

    if (!im_path[0]) {
        /* /samples 枚举为空、也没有兜底样例：独立提示，不混进格式不支持。 */
        im_rc = IM_NO_SAMPLE;
    } else if (!im_ext_ok(im_path)) {
        im_extract_ext(im_path, im_ext, sizeof(im_ext));
        im_rc = IM_EXT_UNSUPPORTED;
    } else {
        /* 解码链 bmp→ppm→png 三者都试；任一成功即显示。失败时保留最具体的
         * 那条解码原因（非 OPEN_FAIL 优先），不再因 ppm 拒绝就跳过 png。 */
        char r_bmp[120], r_ppm[120], r_png[120];
        int rb = im_decode_bmp(im_path);
        xcopy(r_bmp, sizeof(r_bmp), im_reason);
        int rp = im_decode_ppm(im_path);
        xcopy(r_ppm, sizeof(r_ppm), im_reason);
        int rn = im_decode_png(im_path);
        xcopy(r_png, sizeof(r_png), im_reason);
        if (rb == IM_OK || rp == IM_OK || rn == IM_OK) {
            im_rc = IM_OK;
        } else if (rb != IM_OPEN_FAIL) {
            im_rc = rb; xcopy(im_reason, sizeof(im_reason), r_bmp);
        } else if (rp != IM_OPEN_FAIL) {
            im_rc = rp; xcopy(im_reason, sizeof(im_reason), r_ppm);
        } else {
            im_rc = rn; xcopy(im_reason, sizeof(im_reason), r_png);
        }
    }

    uint32_t t1 = uptime_ms();
    im_dec_us = (t1 > t0 ? t1 - t0 : 0) * 1000u;
    im_ok = (im_rc == IM_OK);
    if (im_ok) { im_reason[0] = 0; }
    else { im_w = 0; im_h = 0; }

    const char *slash = im_path;
    for (const char *q = im_path; *q; q++) if (*q == '/') slash = q + 1;
    xcopy(im_name, sizeof(im_name), slash);
    if (!im_name[0]) xcopy(im_name, sizeof(im_name), "示例");

    block_id root_id = gui_root_block()->id;
    /* 根高预算：标题 20 + 视口 VP_H + 状态 16 + 间隙 2×4 + 上下 padding 2×8
     * = VP_H + 60；取 56 会溢出 4px，状态行被底边裁切（功能审 BLOCK-1）。 */
    blk_spec root = im_panel(LAYER_WORK, VP_W + 16, VP_H + 60, 1);
    root.pad_l = 8; root.pad_r = 8; root.pad_t = 8; root.pad_b = 8;
    root.gap = 4;
    root.focusable = 1;
    root.on_click = im_root_click;
    im_root = b_column(root_id, &root);
    block *pr = btable_get(im_root);
    /* 窗口位置走声明位置 setter（pos_x/pos_y + moved），不手写 x/y：
     * 直接赋值会在下一次 BLK_ROOT 的 stack 布局里被 pos_x=0 覆盖回左上角。 */
    gui_set_pos(pr, 112, 64);
    pr->st.corner_radius = 16;

    /* 标题条：标签 + 关闭钮（与终端/记事本/设置/文件同一套语汇）。
     * 横向 STRETCH：窗口拉宽后标题条跟着铺满，右侧关闭钮仍贴右。 */
    blk_spec title = im_panel(LAYER_WORK, VP_W, 20, 0);
    title.role_bg = ROLE_TITLE; title.role_fg = ROLE_TITLE_FG; title.bg = INHERIT_COLOR;
    title.align_cross = XALN_STRETCH;
    title.align_main = ALN_SPACE_BETWEEN;
    title.pad_l = 4;
    /* 最右圆右缘恒距窗口右缘 8：标题条右缘已内缩根 pad_r(8)，差额在这里补。 */
    title.pad_r = 0;
    block_id ibar = b_row(im_root, &title);
    {
        block_id itid = b_text(ibar, 0, trs("Images", "图片"));
        block *itb = btable_get(itid);
        if (itb && gui_active_style()->bold_title) itb->font_bold = 1;
    }
    /* v2.83：右上三键统一三色圆点（红关/黄最小/绿全屏），与记事本同一套几何。 */
    gui_tbar_dots(ibar, &title, 20, im_close_click, 0, 1, 0);

    /* 视口容器：v3 声明式弹性 —— 在 root column 里 grow=1 吸收纵向剩余高度、
     * 横向 STRETCH 跟随窗口宽度；越界不画由裁剪栈按本块内容框收口。
     * 不再手算视口绝对坐标（原 152/72 是把窗口落位 + pad + 居中偏差写死）。 */
    blk_spec vp = im_panel(LAYER_WORK, VP_W, VP_H, 0);
    vp.grow = 1;
    vp.align_cross = XALN_STRETCH;
    /* T-2026-12-06-03：视口是"让位方"——窗口被压到低于自然高时，视口必须按
     * column 的负余量语义收缩到 min_h（状态行锚底，不能和视口叠在一起）。 */
    vp.min_h = IM_VP_MIN_H;
    im_vp = b_free(im_root, &vp);

    /* 图像块：尺寸=解码图原始像素（1:1 不缩放），在视口内按双轴居中锚定；
     * 平移/超出由 px 偏移与裁剪栈处理，几何不落绝对坐标。 */
    block *b = btable_alloc(BLK_CANVAS);
    if (b) {
        tree_attach(btable_get(im_vp), b);
        b->req_w = im_ok ? im_w : VP_W;
        b->req_h = im_ok ? im_h : VP_H;
        b->pix_w = im_ok ? im_w : 0;
        b->pix_h = im_ok ? im_h : 0;
        b->buf = im_buf;
        b->layer = LAYER_WORK; b->visible = 1;
        b->anchor = ANC_HCENTER | ANC_VCENTER;
        b->dirty_layout = 1;
        im_img_blk = b->id;
    }

    /* 状态行：锚底（ANC_B）+ 横向跟随，窗口拉高后仍贴底。 */
    blk_spec st = im_panel(LAYER_WORK, VP_W, 16, 0);
    st.anchor = ANC_B;
    st.align_cross = XALN_STRETCH;
    im_status_blk = b_text(im_root, &st, im_status);

    /* 居中由视口内的双轴锚点负责，px 偏移只承载用户平移量（打开时 0）：
     * 若在这里再补 (VP-im)/2，会与锚点各算一次，图整体偏出半个余量。 */
    im_off_x = 0;
    im_off_y = 0;
    if (b) { b->px_x = 0; b->px_y = 0; }
    im_update_status();
    layout_run();

    /* 登记 registry（04-C2）：root/title/focus_ud 落库，owner=0 内核实例。 */
    im_inst_id = inst_register(INST_KIND_IM, im_root, im_name, (void *)im_root, 0);
    if (!im_inst_id) {
        /* 描述符满：半初始化子树拆除，不开新槽（04-C6.2）。 */
        if (im_root) b_remove(im_root);
        im_root = im_vp = im_img_blk = im_status_blk = 0;
        im_free_buf();
        return;
    }
    /* build → layout → register → focus_set；置前/标脏由 focus 唯一入口完成，open 不二次 raise。 */
    gui_focus_set(im_inst_id);
}

/* T-2026-12-06-03 探针导出：0=root 1=视口 2=状态行（只读，不改几何） */
void im_probe_rects(int i, int *x, int *y, int *w, int *h) {
    block_id id = (i == 0) ? im_root : (i == 1) ? im_vp : im_status_blk;
    block *b = btable_get(id);
    if (!b) { if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0; return; }
    if (x) *x = b->x; if (y) *y = b->y; if (w) *w = b->w; if (h) *h = b->h;
}

int       gui_images_active(void) { return im_is_open(); }
int       gui_images_ok(void)     { return im_ok; }
int       gui_images_w(void)      { return im_w; }
int       gui_images_h(void)      { return im_h; }
const char *gui_images_name(void) { return im_name; }
const char *gui_images_reason(void) { return im_reason; }

/* 钩子函数句柄导出：gui_focus_set 按 kind 取回（04-C3.1）；不把钩子指针存进组件私有态。 */
int  (*gui_im_key_fn(void))(int code, void *ud) { return im_key; }
