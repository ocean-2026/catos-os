/*
 * browser.c -- 块式浏览器 v0（内核内组件，无进程 / IPC / 显示服务）。
 *
 * v0 路线（见 docs/developer/93-设计规格/gui/浏览器-可行性.md）：自写瘦流式 HTML tokenizer，不建树；
 * 极简样式映射到现有块：block 级 → COLUMN/ROW，文本 → BLK_TEXT（折行在
 * 浏览器层按内容切段，不改全局文本块口径），链接 → 令牌 accent 色。
 * 取页走 net_http_get，HTML 缓冲走帧分配页（不进 .bss 大数组，不复用
 * shell curl 的 8 KiB 静态 buf）；单条阻塞连接，导航中只允许一个请求在飞。
 *
 * v0 砍项：CSS 选择器、表格复杂规则、内联图片网络拉取（stb_image 解码
 * 留待下一版）、滚动整页重建、历史会话恢复。
 *
 * 多实例：BR_MAX 个槽位，整实例结构 kvmalloc 堆分配（不进 .bss），每实例
 * 独立 URL / 地址栏编辑缓冲 / 历史栈 / HTML 帧池 / 文本池；实例可变状态
 * 全部挂在实例结构上，静态 .bss 只留指针池与 active 索引。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/tokens.h"
#include "net.h"
#include "paging.h"
#include "serial_log.h"
#include "fs.h"
#include "kvheap.h"
#include "png.h"        /* v2 png 通道：png_probe/png_decode 逐行 sink */

extern uint32_t uptime_ms(void);
#include "keyboard.h"
#include "kstring.h"
#include "lang.h"       /* i18n 第一刀：工具栏/状态/错误页 trs 内联对 */
#include <stdint.h>
#include <stddef.h>

/* HTML 缓冲动态扩容：按需帧分配，上限 72×4 KiB = 288 KiB，不入 .bss 大数组。 */
#define BR_MAX_PAGES 72
#define BR_HTML_CAP  (BR_MAX_PAGES * 4096)
#define BR_HTTPS_PAGES 24                    /* v2.98 https 整包上限 24×4 KiB = 96 KiB
                                              * （TLS 接口不分片；超出报"正文被截断"） */
#define BR_POOL      4096                    /* 持久文本池（块文本引用） */
#define BR_URL_MAX   160
#define BR_STATUS_MAX 160
#define BR_HIST_MAX  8
#define BR_BM_MAX    16                     /* 书签条数上限（每实例，堆上有界表） */
#define BR_HIST2_MAX 24                     /* 浏览记录环表上限（每实例，堆上有界表） */
#define BR_RUN_MAX   256
#define BR_VP_W      560
#define BR_VP_H      300
#define BR_IMG_MAX_PAGES 400
#define BR_MAX       2                       /* 实例池上限：每实例 HTML 池 ≤288KiB，
                                               * 图片帧池按需 400 页；2 实例在
                                               * 256MiB 映像内堆/帧压力可控，
                                               * 更多实例留待后续。 */

/* ==========================================================================
 * browser v2 脚手架（2026-12-06 · 阶段 2 起点）
 *
 *   设计规格：docs/developer/93-设计规格/gui/browser-v2.md
 *             （§2.4 实现参数表 · §3 标签页 · §5 滚动 · §7 https）
 *   可跑原型：artifacts/browser-20261206/05/browser_proto.py
 *             （16 帧 + 断言全绿：命中 9/9、标签 5/5、chrome_diff=0）
 *
 * 本块只"定数 / 定结构 / 定签名"，不改任何现有行为：
 *   - 常量全部 BR2_ 前缀新增，上面 v0 的 BR_* 一个不动（阶段 2 迁完再删旧值）
 *   - 不动 layout/paint/btable/desc：标签只是窗口内一条 ROW，不新增 BLK kind
 *   - 几何全取 8 的倍数（宿主 html2blk 8pt 量化 / 内核 calm 档 grid_snap）
 *     24*4 + 416 + 8*2 = 528；720 + 8*2 = 736
 * ========================================================================== */
#define BR2_VP_W        720                  /* 视口宽（8 的倍数，90 字符/行） */
#define BR2_VP_H        416                  /* 视口高 = 26 行 × 16px，末行不会被切半 */
#define BR2_WIN_W       736                  /* BR2_VP_W + pad*2 */
#define BR2_WIN_H       528                  /* 4×24 + 416 + pad*2 */
#define BR2_WIN_X       24                   /* 落位：24+736=760 ≤ 800 */
#define BR2_WIN_Y       40                   /*       40+528=568 ≤ 600 */
#define BR2_PAD         8
#define BR2_BAND_TITLE  24
#define BR2_BAND_TABS   24
#define BR2_BAND_TOOL   24
#define BR2_BAND_STATUS 24
#define BR2_TAB_MAX     3
#define BR2_IMG_W       600                  /* 图片展示宽（<=640，留内缩） */
#define BR2_IMG_H       344                  /* 320x180 -> 600x338，8pt 对齐到 344 */
#define BR2_CARD_W      640                  /* 卡片宽 = 696 - 56（左右各内缩 24） */
#define BR2_TAB_W       112                  /* gap 0：tab i 恒在 8 + i*112 */
#define BR2_TAB_CLOSE_W 20                   /* 标签右端 20px 命中区画 'x'，不建独立块 */
#define BR2_TBAR_BTN_W  56                   /* Back/Fwd/Reload = 6 字符 + 描边 */
#define BR2_TBAR_BTN_H  24
#define BR2_LINE_W      696                  /* BR2_VP_W - 16(pad) - 8(SB_RESERVE) */
/* 三个"已知未知"已在源码读实（2026-12-06）：
 *   sb.c:13  #define SB_W 6            → track 宽 6px
 *   sb.c:85  tx = b->x + b->w - SB_W  → 画在块内右缘 = 浮层（不占布局宽）
 *   sb.c:103 step = 3 * line          → 滚轮一格 = 3 行行高（line_h 缺省 SB_LINE）
 * 浮层意味着内容只需让 6px，故预留取 8（6+2，8 的倍数）而不是 16。 */
#define BR2_SB_THICK    6
#define BR2_SB_RESERVE  8
#define BR2_WHEEL_LINES 3                    /* 与 sb.c 一致，仅作文档口径 */
#define BR2_ENABLE      0                    /* ← 阶段 2 开关：1 = 走 v2 窗口；
                                              *   0 = v0 行为一字不改（默认）。
                                              *   窗口到手后改 1，再跑 14 门。 */
#define BR2_HTML_PAGES  24                   /* 每标签 24×4 KiB = 96 KiB（v0 是 288 KiB） */
#define BR2_HTML_CAP    (BR2_HTML_PAGES * 4096)
#define BR2_TAB_POOL    2048                 /* 每标签文本池（v0 全窗 4 KiB） */
#define BR2_POOL        6144                 /* v2 文本池：78 行×~44B 要放得下 */
#define BR2_DEPTH_MAX   8                    /* 容器栈/样式栈深度上限 */
#define BR2_LINK_MAX    64                   /* 单页内可点链接上限（存 href 到持久池） */

/* 一个标签 = 一份独立文档上下文（URL/历史/HTML 帧页/滚动位/块树根）。
 * 不注册进 registry：标签只活在窗口内部，窗口仍是唯一实例。 */
typedef struct br2_tab {
    char      url[BR_URL_MAX];
    char      title[48];
    char    (*hist)[BR_URL_MAX];             /* 每标签独立历史，深 BR_HIST_MAX */
    int       hist_n;
    int       hist_cur;
    uint32_t *phys[BR2_HTML_PAGES];          /* 该标签的 HTML 帧页 */
    int       pages;
    uint8_t  *html;                          /* 字节保留：切回标签不重新取页 */
    int       bytes;
    int16_t   scroll_y;                      /* block.h:155 是 int16 */
    const char *const *doc;                  /* 本轮标签只承载样本页（行数组） */
    int       doc_n;
    const char *doc_tag;                     /* 页面名（状态行/标题用） */
    int       ok;
    int       status_code;
    int       error;
    block_id  root;                          /* 挂树时非 0；隐藏时 0 */
} br2_tab_t;

/* 一个窗口 = 一个 registry 实例（不动 inst_register 的归属模型）。 */
typedef struct br2_win {
    int       in_use;
    int       slot;
    br2_tab_t tab[BR2_TAB_MAX];
    int       n_tabs;
    int       active;
    char      addr[BR_URL_MAX];
    int       addr_len;
    int       addr_pos;
    int       addr_focused;
    block_id  root;
    block_id  addr_blk;
    block_id  status_left;
    block_id  status_right;
    int       busy;                          /* 单连接：在飞请求时拒绝第二次导航 */
    int       busy_frame;                    /* 导航前置一帧 "Loading"（无假进度条） */
} br2_win_t;

/* --------------------------------------------------------------------------
 * 阶段 2 待实现（签名先定死，实现留空；一个函数一轮，别一把梭）
 *   br2_win_of        : slot → br2_win_t*（或 0）
 *   br2_win_build     : 建窗口骨架（标题条 / 标签条 / 工具条 / 视口 / 状态行）
 *   br2_tabs_build    : 只重建标签条（切/建/关都走它，块数最少）
 *   br2_tab_new       : 新建标签（满 3 个则回收最左非活动）
 *   br2_tab_activate  : 卸旧子树 → 解析缓冲挂新树 → 恢复 scroll_y
 *   br2_tab_close     : 回收帧/池 → 激活右邻（无则左邻，无则关窗）
 *   br2_wheel         : 滚轮（父链找 OVF_SCROLL 祖先，一格 = 3 行 = 48px）
 *   br2_scroll_to     : 设置 scroll_y 并只标视口一个脏矩形
 *   br2_status_set    : 两段状态行（左短语 / 右统计，font_tabular）
 *   br2_link_attach   : <a href> → 块 on_click + href 入持久池（v0 没捕获 href）
 *   br2_err_page      : 错误页分类（-1/-2/-3/-5/-6/-7/-10/-11/-12/-13）
 *   br2_img_embed     : PNG/BMP → BLK_CANVAS（png_decode 逐行 sink，见 images.c:215）
 * -------------------------------------------------------------------------- */

/* 极简 CSS 内联样式（v0.1 盒模型最小集）。 */
struct br_css {
    uint32_t fg, bg;
    int32_t  pad_l, pad_r, pad_t, pad_b;
    uint8_t  border_w;
    uint8_t  align;
    int32_t  req_w, req_h;
    int32_t  req_w_pct, req_h_pct;
    int32_t  max_w;
};

typedef struct br_inst {
    int       in_use;
    int       slot;

    char      url[BR_URL_MAX];           /* 当前页 URL（规范化后） */
    char      addr[BR_URL_MAX];          /* 地址栏编辑缓冲 */
    int       addr_len, addr_pos;
    int       addr_focused;

    char      status[BR_STATUS_MAX];
    char      err_msg[BR_STATUS_MAX];

    block_id  root;
    block_id  addr_blk;
    block_id  content;
    block_id  status_blk;
    block_id  title_blk;               /* B12: 标题栏文本块（语言同步重写） */
    block_id  btn[4];                  /* B12: Back/Fwd/Refresh/Stop 按钮块 */

    int       ok;
    int       bytes;
    int       nodes;
    int       blocks;
    int       status_code;
    uint32_t  elapsed_ms;
    int       error;                     /* 1 = 当前页是错误页 */

    /* HTML 帧缓冲（运行时页分配，不入 .bss 静态数组）。 */
    uint32_t *phys;
    int       pages;
    uint8_t  *html;

    /* 解码图片帧缓冲（24bpp RGB；PNG/JPEG 浮点路径不在本内核支持范围）。 */
    uint32_t *img_phys;
    int       img_pages;
    uint8_t  *img_buf;
    int       img_w, img_h;

    /* 持久文本池：块文本按引用保存，不能指向栈/run 临时缓冲。 */
    char     *pool;
    int       pool_n;

    char      run[BR_RUN_MAX];
    int       run_n;

    /* 每实例独立历史栈。 */
    char    (*hist)[BR_URL_MAX];
    int       hist_n;
    int       hist_cur;

    /* 书签表（内存有界，kvmalloc 堆分配；无持久化磁盘需求）。
     * 串长随 BR_URL_MAX；满员淘汰最旧；重复 URL 不二次入表。 */
    char    (*bm)[BR_URL_MAX];
    int       bm_n;

    /* 浏览记录环表（独立于后退/前进导航栈）：相邻去重，满员环写覆盖最旧。
     * 职责区别：hist 服务后退/前进分支截断；hist2 只做访问流水，供列出最近条目。 */
    char    (*hist2)[BR_URL_MAX];
    int       hist2_n;
    int       hist2_head;

    /* 书签 / 历史临时列出面板（可见 UI，数据仍走上面两张有界表）。
     * list_mode: 0=页面, 1=书签, 2=历史；list_root 为面板列，关闭时整树拆除并
     * 重渲染当前页。行表只存块 id -> URL，容量取两张表上限的较大者。 */
    int       list_mode;
    block_id  list_root;
    struct { block_id blk; char url[BR_URL_MAX]; } list_row[BR_HIST2_MAX];
    int       list_row_n;

    /* ---- v2（BR2_ENABLE=1 时启用；0 时这些字段全不被读写） ---- */
    struct { block_id blk; char href[BR_URL_MAX]; } lk[BR2_LINK_MAX];
    int       lk_n;                      /* 链接表：块 id -> href（v0 没捕获 href） */
    int       err_kind;                  /* 0 无 / 1 https 阻断 / 2 取页失败 / 3 图过大 */
    br2_tab_t tab[BR2_TAB_MAX];          /* 3 个标签：URL / 历史 / 滚动位 / 页面 */
    int       n_tabs;
    int       active;
    int32_t   wx, wy;                    /* 落位（整树重建时保留） */
    block_id  tab_strip;                 /* 标签条 ROW */
    block_id  tab_blk[BR2_TAB_MAX];
    block_id  tab_plus;
    block_id  btn2[3];                   /* Back / Fwd / Reload */
    block_id  vp;                        /* 视口（OVF_SCROLL） */

    /* 解析态。 */
    int       pos;
    int       accent;
    block_id  cur_row;
    struct br_css css_cur;

    /* ---- browser-gap-1211：rAF 演示页（sample://anim）帧驱动状态 ---- */
    int       anim_demo;                     /* 1 = 当前页是帧驱动演示 */
    block_id  anim_blk;                      /* 位移/缩放演示方块 */
    block_id  counter_blk;                    /* 逐帧计数器文本 */
    char      counter_buf[24];                /* 计数器文本持久缓冲 */
    uint32_t  anim_phase;                    /* 帧相位（三角波源） */
    int       cb_slot;                        /* 帧回调注册表槽位，-1 未注册 */
} br_inst_t;

static br_inst_t *pool[BR_MAX] = { 0 };
/* 活跃槽不再私有存储：由 registry 的唯一 active 决定（04-C3.1 F-1）。
 * br_inst_id[slot] 是实例在 registry 的句柄，0 = 未登记。 */
static uint32_t    br_inst_id[BR_MAX] = { 0 };
static char        br_title[BR_MAX][24];

static int  br_key(int code, void *ud);
static void br_focus(int slot);
static void br_addr_clear(br_inst_t *b);
static void br_navigate(br_inst_t *b, const char *url, int push_hist);
static void br_set_status(br_inst_t *b, const char *msg);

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

static void br_dec(uint32_t v) {
    char tmp[12]; int n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    while (n) ser_putc(tmp[--n]);
}

static int br_reg_slot(void);

/* T-2026-12-06-04 探针导出：当前实例的 root / content / status 几何（只读） */
void br_probe_rects(int i, int *x, int *y, int *w, int *h) {
    br_inst_t *b = 0;
    for (int k = 0; k < BR_MAX; k++) if (pool[k] && pool[k]->in_use) { b = pool[k]; break; }
    block *bl = 0;
    if (b) bl = btable_get(i == 0 ? b->root : (i == 1 ? b->content : b->status_blk));
    if (!bl) { if (x) *x = 0; if (y) *y = 0; if (w) *w = 0; if (h) *h = 0; return; }
    if (x) *x = bl->x; if (y) *y = bl->y; if (w) *w = bl->w; if (h) *h = bl->h;
}

static br_inst_t *br_cur_inst(void) {
    int sl = br_reg_slot();
    if (sl >= 0 && pool[sl] && pool[sl]->in_use) return pool[sl];
    return 0;
}

/* 活跃槽唯一来源：registry 的 active 记录（focus_ud 即 br_inst_t*）。
 * 私有 br_active 已删除，避免"槽索引 = 身份"的第二真相源。 */
static int br_reg_slot(void) {
    const inst_rec_t *a = inst_active();
    if (!a || a->kind != INST_KIND_BR) return -1;
    br_inst_t *t = (br_inst_t *)a->focus_ud;
    if (!t || !t->in_use) return -1;
    return t->slot;
}

static br_inst_t *br_slot_inst(int slot) {
    if (slot < 0 || slot >= BR_MAX || !pool[slot] || !pool[slot]->in_use) return 0;
    return pool[slot];
}

/* ---- HTML 帧缓冲 -------------------------------------------------------- */

static void br_free_html(br_inst_t *b) {
    for (int p = 0; p < b->pages; p++) frame_free(b->phys[p]);
    b->pages = 0; b->html = 0;
}

static int br_alloc_html(br_inst_t *b) {
    br_free_html(b);
    uint32_t pa = frame_alloc();
    if (!pa) return -1;
    b->phys[0] = pa;
    b->pages = 1;
    b->html = (uint8_t *)pa;
    return 0;
}

/* v2.98 HTTPS：TLS 客户端是"整包"接口（tls_https_get 一次写满缓冲），
 * 所以先按上限预分配连续帧，再交给 net_http_download 走 TLS 通道。
 * 帧必须是物理连续页（与 br_stream_sink 的 off 直接索引同一前提），
 * 一旦分配器给出不连续页就停在上一个连续前缀，容量按实际页数算。 */
static int br_alloc_html_cap(br_inst_t *b, int want_pages) {
    br_free_html(b);
    uint32_t first = frame_alloc();
    if (!first) return -1;
    b->phys[0] = first;
    b->pages = 1;
    b->html = (uint8_t *)first;
    for (int i = 1; i < want_pages && i < BR_MAX_PAGES; i++) {
        uint32_t pa = frame_alloc();
        if (!pa) break;
        if (pa != first + (uint32_t)(i << 12)) { frame_free(pa); break; }
        b->phys[i] = pa;
        b->pages = i + 1;
    }
    return 0;
}

/* 流式接收器：把响应体追加进动态 HTML 缓冲，跨页按需增长。 */
static int br_stream_sink(void *ud, const uint8_t *p, int len) {
    br_inst_t *b = (br_inst_t *)ud;
    for (int i = 0; i < len; i++) {
        int off = b->bytes + i;
        if (off >= BR_HTML_CAP) return -1;
        int pg = off >> 12;
        if (pg >= b->pages) {
            uint32_t pa = frame_alloc();
            if (!pa) return -1;
            b->phys[pg] = pa;
            b->pages = pg + 1;
        }
        b->html[off] = p[i];
    }
    b->bytes += len;
    return 0;
}

/* ---- 持久文本池 --------------------------------------------------------- */

static const char *pool_put(br_inst_t *b, const char *s, int n) {
    if (n < 0) n = 0;
    /* 每条串独立 NUL 终止：游标按 n+1 推进，否则下一次追加会覆盖上一条
     * 串尾的 NUL，块文本读出累计尾巴。 */
    if (b->pool_n + n + 1 >= BR_POOL) n = BR_POOL - 1 - b->pool_n;
    if (n <= 0) return "";
    char *p = b->pool + b->pool_n;
    for (int i = 0; i < n; i++) p[i] = s[i];
    p[n] = 0;
    b->pool_n += n + 1;
    return p;
}

/* ---- 块规格助手 --------------------------------------------------------- */

static blk_spec br_panel(uint16_t layer, int32_t w, int32_t h, uint8_t border) {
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

/* ---- 极简 CSS 内联样式（v0.1 盒模型最小集） ----------------------------- */

static int css_eq(const char *a, const char *b) {
    while (*b) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x += 32;
        if (y >= 'A' && y <= 'Z') y += 32;
        if (x != y) return 0;
        a++; b++;
    }
    return *a == 0;
}

static const char *css_trim(const char *v) {
    while (*v == ' ' || *v == '\t') v++;
    return v;
}

static uint32_t css_color(const char *v) {
    v = css_trim(v);
    if (v[0] == '#') {
        v++; uint32_t c = 0; int d = 0;
        while (v[d] && d < 6) {
            char ch = v[d]; int x;
            if (ch >= '0' && ch <= '9') x = ch - '0';
            else if (ch >= 'a' && ch <= 'f') x = ch - 'a' + 10;
            else if (ch >= 'A' && ch <= 'F') x = ch - 'A' + 10;
            else break;
            c = c * 16 + x; d++;
        }
        if (d == 6) return c;
        return INHERIT_COLOR;
    }
    struct { const char *n; uint32_t c; } nm[] = {
        {"black",0x000000},{"white",0xFFFFFF},{"red",0xE05555},
        {"green",0x55C070},{"blue",0x5588E8},{"gray",0x9A9AA6},
        {"grey",0x9A9AA6},{"yellow",0xE8D060},{"silver",0xC0C0C8}
    };
    for (int i = 0; i < (int)(sizeof(nm)/sizeof(nm[0])); i++)
        if (css_eq(v, nm[i].n)) return nm[i].c;
    return INHERIT_COLOR;
}

static int css_px(const char *v) {
    v = css_trim(v);
    int n = 0;
    while (*v >= '0' && *v <= '9') { n = n*10 + (*v-'0'); v++; }
    return n;
}

/* 解析尺寸值：返回数值；*pct 置 1 表示单位是 '%'。 */
static int css_size(const char *v, int *pct) {
    v = css_trim(v);
    int n = 0;
    while (*v >= '0' && *v <= '9') { n = n*10 + (*v-'0'); v++; }
    *pct = (*v == '%') ? 1 : 0;
    return n;
}

static void css_reset(br_inst_t *b) {
    struct br_css *c = &b->css_cur;
    c->fg = INHERIT_COLOR; c->bg = INHERIT_COLOR;
    c->pad_l = c->pad_r = 0;
    c->pad_t = c->pad_b = 0;
    c->border_w = 0; c->align = 0;
    c->req_w = 0; c->req_h = 0;
    c->req_w_pct = 0; c->req_h_pct = 0;
    c->max_w = 0;
}

static void css_set_prop(br_inst_t *b, const char *p, const char *v) {
    struct br_css *c = &b->css_cur;
    p = css_trim(p); v = css_trim(v);
    if (css_eq(p, "color")) c->fg = css_color(v);
    else if (css_eq(p, "background-color") || css_eq(p, "background"))
        c->bg = css_color(v);
    else if (css_eq(p, "padding") || css_eq(p, "margin")) {
        int q = css_px(v);
        c->pad_l = c->pad_r = q;
        c->pad_t = c->pad_b = q;
    }
    else if (css_eq(p, "padding-left") || css_eq(p, "margin-left")) c->pad_l = css_px(v);
    else if (css_eq(p, "padding-right") || css_eq(p, "margin-right")) c->pad_r = css_px(v);
    else if (css_eq(p, "padding-top") || css_eq(p, "margin-top")) c->pad_t = css_px(v);
    else if (css_eq(p, "padding-bottom") || css_eq(p, "margin-bottom")) c->pad_b = css_px(v);
    else if (css_eq(p, "border")) c->border_w = (uint8_t)css_px(v);
    else if (css_eq(p, "text-align")) {
        if (css_eq(v, "center")) c->align = ALN_CENTER;
        else if (css_eq(v, "right") || css_eq(v, "end")) c->align = ALN_END;
        else c->align = ALN_START;
    }
    else if (css_eq(p, "width")) {
        int pct = 0; int q = css_size(v, &pct);
        if (pct) c->req_w_pct = q;
        else if (q > 0) c->req_w = q;
    }
    else if (css_eq(p, "height")) {
        int pct = 0; int q = css_size(v, &pct);
        if (pct) c->req_h_pct = q;
        else if (q > 0) c->req_h = q;
    }
    else if (css_eq(p, "max-width")) { int q = css_px(v); if (q > 0) c->max_w = q; }
}

static void css_parse(br_inst_t *b, const char *style) {
    css_reset(b);
    if (!style || !*style) return;
    char buf[BR_RUN_MAX]; int bn = 0;
    while (*style && bn < BR_RUN_MAX - 1) buf[bn++] = *style++;
    buf[bn] = 0;
    char *s = buf;
    while (*s) {
        char *pstart = s;
        char *colon = 0;
        while (*s && *s != ';' && *s != ':') s++;
        if (*s == ':') { colon = s; *s = 0; s++; }
        char *vstart = s;
        while (*s && *s != ';') s++;
        if (*s == ';') { *s = 0; s++; }
        if (colon) css_set_prop(b, pstart, vstart);
    }
}

/* ---- 导航 / 历史 --------------------------------------------------------- */

static void br_hist_push(br_inst_t *b, const char *url) {
    if (!url || !*url) return;
    if (b->hist_n > 0 && b->hist_cur < b->hist_n - 1) {
        /* 截断前进分支。 */
        b->hist_n = b->hist_cur + 1;
    }
    if (b->hist_n >= BR_HIST_MAX) {
        for (int i = 1; i < BR_HIST_MAX; i++)
            xcopy(b->hist[i - 1], BR_URL_MAX, b->hist[i]);
        b->hist_n = BR_HIST_MAX - 1;
    }
    xcopy(b->hist[b->hist_n], BR_URL_MAX, url);
    b->hist_n++;
    b->hist_cur = b->hist_n - 1;
}

/* ---- 书签表（内存有界，无持久化） ---------------------------------------- */

static void br_normalize(char *out, int cap, const char *in);

/* 精确串相等（kstring 未导出 strcmp；浏览器层自用）。 */
static int br_streq(const char *a, const char *c) {
    if (!a || !c) return 0;
    while (*a) { if (*a != *c) return 0; a++; c++; }
    return *c == 0;
}

static int br_bm_find(br_inst_t *b, const char *url) {
    for (int i = 0; i < b->bm_n; i++)
        if (br_streq(b->bm[i], url)) return i;
    return -1;
}

/* 增书签：规范化后去重；表满则淘汰最旧条目（下标 0 滑出，其余前移）。
 * 空串/堆未就绪直接忽略，不入表。返回 1 = 已入表，0 = 重复或忽略。 */
static int br_bm_add(br_inst_t *b, const char *url) {
    if (!b || !b->bm || !url || !*url) return 0;
    char norm[BR_URL_MAX];
    br_normalize(norm, sizeof(norm), url);
    if (norm[0] == 0) return 0;
    if (br_bm_find(b, norm) >= 0) return 0;
    if (b->bm_n >= BR_BM_MAX) {
        for (int k = 1; k < BR_BM_MAX; k++)
            xcopy(b->bm[k - 1], BR_URL_MAX, b->bm[k]);
        b->bm_n = BR_BM_MAX - 1;
    }
    xcopy(b->bm[b->bm_n], BR_URL_MAX, norm);
    b->bm_n++;
    return 1;
}

/* 按下标删书签；越界返回 0。删除后后继前移，尾槽清零。 */
static int br_bm_del_idx(br_inst_t *b, int i) {
    if (!b || !b->bm) return 0;
    if (i < 0 || i >= b->bm_n) return 0;
    for (int k = i; k < b->bm_n - 1; k++)
        xcopy(b->bm[k], BR_URL_MAX, b->bm[k + 1]);
    b->bm_n--;
    b->bm[b->bm_n][0] = 0;
    return 1;
}

/* 按 URL 删书签；未收录返回 0。 */
static int br_bm_del_url(br_inst_t *b, const char *url) {
    int i = b ? br_bm_find(b, url) : -1;
    return i < 0 ? 0 : br_bm_del_idx(b, i);
}

/* ---- 浏览记录环表（独立于导航栈） ---------------------------------------- */

/* 记一条访问：与最新一条同 URL 则相邻去重不重复入环；环满时 head 位置覆盖
 * 最旧条目（FIFO 淘汰）。不做跨条目全表去重（历史流水允许回访重入，
 * 只压相邻抖动）。 */
static void br_hist2_push(br_inst_t *b, const char *url) {
    if (!b || !b->hist2 || !url || !*url) return;
    if (b->hist2_n > 0) {
        int last = (b->hist2_head - 1 + BR_HIST2_MAX) % BR_HIST2_MAX;
        if (br_streq(b->hist2[last], url)) return;
    }
    xcopy(b->hist2[b->hist2_head], BR_URL_MAX, url);
    b->hist2_head = (b->hist2_head + 1) % BR_HIST2_MAX;
    if (b->hist2_n < BR_HIST2_MAX) b->hist2_n++;
}

/* 环表读取：i=0 为最新条目，向回倒序；越界返回空串。 */
static const char *br_hist2_get(br_inst_t *b, int i) {
    if (!b || !b->hist2 || i < 0 || i >= b->hist2_n) return "";
    int idx = (b->hist2_head - 1 - i + BR_HIST2_MAX) % BR_HIST2_MAX;
    return b->hist2[idx];
}

/* ---- 书签 / 历史可见列出面板（v298-batch2） ----------------------------- */

static void br_list_close(br_inst_t *b);
static void br_list_row_click(block_id id, int32_t lx, int32_t ly);

/* 列出面板行点击：命中行先复制 URL（关闭面板会拆树），再导航。 */
static void br_list_row_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b) return;
    char url[BR_URL_MAX]; url[0] = 0;
    for (int i = 0; i < b->list_row_n; i++) {
        if (b->list_row[i].blk == id) {
            xcopy(url, BR_URL_MAX, b->list_row[i].url);
            break;
        }
    }
    if (url[0] == 0) return;
    br_list_close(b);
    br_navigate(b, url, 1);
}

static void br_list_close(br_inst_t *b) {
    if (!b) return;
    if (b->list_root) { b_remove(b->list_root); b->list_root = 0; }
    b->list_mode = 0;
    b->list_row_n = 0;
}

/* 打开书签 / 历史列出面板；同模式再按一次则关闭并重渲染当前页。 */
static void br_list_open(br_inst_t *b, int mode) {
    if (!b || !b->content) return;
    if (b->list_mode == mode) {
        br_list_close(b);
        br_navigate(b, b->url, 0);
        return;
    }
    br_list_close(b);

    /* 清空视口子块：页面块随关闭面板时的重渲染重建。 */
    block *vp = btable_get(b->content);
    while (vp && vp->first_child) b_remove(vp->first_child->id);

    blk_spec panel = br_panel(LAYER_WORK, -1, -1, 0);
    panel.gap = 3; panel.pad_l = 4; panel.pad_r = 4;
    b->list_root = b_column(b->content, &panel);

    int n = mode == 1 ? b->bm_n : b->hist2_n;
    const char *empty = trs("(empty)", "(无条目)");
    const char *title = mode == 1 ? trs("Bookmarks", "书签") : trs("History", "历史");
    char head[BR_URL_MAX + 16];
    xcopy(head, sizeof(head), title);
    xcat(head, sizeof(head), " (");
    xnum(head, sizeof(head), (uint32_t)n);
    xcat(head, sizeof(head), ")");
    blk_spec h = br_panel(LAYER_WORK, -1, -1, 0);
    h.font_bold = 1;
    b_text(b->list_root, &h, pool_put(b, head, xlen(head)));

    if (n == 0) {
        blk_spec e = br_panel(LAYER_WORK, -1, -1, 0);
        b_text(b->list_root, &e, pool_put(b, empty, xlen(empty)));
    }
    for (int i = 0; i < n; i++) {
        const char *u = mode == 1 ? b->bm[i] : br_hist2_get(b, i);
        if (!u || !*u) continue;
        char lab[BR_URL_MAX + 8];
        lab[0] = 0;
        xcat(lab, sizeof(lab), "[");
        xnum(lab, sizeof(lab), (uint32_t)i);
        xcat(lab, sizeof(lab), "] ");
        xcat(lab, sizeof(lab), u);
        blk_spec row = br_panel(LAYER_WORK, -1, -1, 0);
        row.role_fg = ROLE_ACCENT;
        row.focusable = 1;
        row.on_click = br_list_row_click;
        row.usr = b;
        block_id blk = b_text(b->list_root, &row, pool_put(b, lab, xlen(lab)));
        if (b->list_row_n < BR_HIST2_MAX) {
            b->list_row[b->list_row_n].blk = blk;
            xcopy(b->list_row[b->list_row_n].url, BR_URL_MAX, u);
            b->list_row_n++;
        }
    }
    b->list_mode = mode;
    br_set_status(b, trs("List: Esc close, Enter open", "列表：Esc 关闭，回车打开"));
    layout_run();
}

/* URL 规范化：去首尾空白；无 scheme 补 http://；空串留空（调用方判定回到当前页）。 */
static void br_normalize(char *out, int cap, const char *in) {
    out[0] = 0;
    if (!in) return;
    int n = xlen(in), l = 0, r = n - 1;
    while (l < n && (in[l] == ' ' || in[l] == '\t')) l++;
    while (r >= l && (in[r] == ' ' || in[r] == '\t')) r--;
    if (r < l) return;
    int has_scheme = 0;
    for (int k = l; k <= r && k < l + 12; k++)
        if (in[k] == ':' && in[k + 1] == '/' && in[k + 2] == '/') { has_scheme = 1; break; }
    /* 显式偏移顺序写：out 可能是未清零的栈缓冲，循环内不能反复 xlen(out)
     * 去扫未初始化尾部（扫进栈垃圾后会把字符写到错误偏移，新旧串叠印）。 */
    int o = 0;
    if (!has_scheme) {
        const char *pre = "http://";
        while (*pre && o < cap - 1) out[o++] = *pre++;
    }
    for (int k = l; k <= r && o < cap - 1; k++) out[o++] = in[k];
    out[o] = 0;
}

/* ---- 状态行 ------------------------------------------------------------- */

static void br_set_status(br_inst_t *b, const char *msg) {
    xcopy(b->status, sizeof(b->status), msg);
    block *st = btable_get(b->status_blk);
    /* 文本变更：状态行是固定 BR_VP_W×16 矩形容器，整行标脏让底色补齐旧尾。 */
    if (st) { st->text = b->status; gui_mark_dirty(st->id); }
}

static void br_compose_status(br_inst_t *b) {
    xcopy(b->status, sizeof(b->status), b->url);
    xcat(b->status, sizeof(b->status), trs("  status=", "  状态="));
    xnum(b->status, sizeof(b->status), (uint32_t)b->status_code);
    xcat(b->status, sizeof(b->status), trs("  bytes=", "  字节="));
    xnum(b->status, sizeof(b->status), (uint32_t)b->bytes);
    xcat(b->status, sizeof(b->status), "  ");
    xnum(b->status, sizeof(b->status), b->elapsed_ms);
    xcat(b->status, sizeof(b->status), trs("ms  nodes=", "毫秒 节点="));
    xnum(b->status, sizeof(b->status), (uint32_t)b->nodes);
    xcat(b->status, sizeof(b->status), trs("  blocks=", "  块="));
    xnum(b->status, sizeof(b->status), (uint32_t)b->blocks);
    block *st = btable_get(b->status_blk);
    /* 文本变更：状态行固定宽容器，整行标脏（口径同 br_set_status）。 */
    if (st) { st->text = b->status; gui_mark_dirty(st->id); }
}

/* ---- HTML 流式解析（不建树） --------------------------------------------- */

enum {
    TK_OTHER = 0,
    TK_H1, TK_H2, TK_H3, TK_P, TK_UL, TK_OL, TK_LI, TK_BR,
    TK_TABLE, TK_TR, TK_TD, TK_TH, TK_A, TK_B, TK_STRONG, TK_EM,
    TK_IMG, TK_SCRIPT, TK_STYLE, TK_HEAD, TK_BODY, TK_TITLE,
    TK_META, TK_LINK
};

static int br_hlen(br_inst_t *b) { return b->pages ? b->pages * 4096 : 0; }

static int tk_name(const char *n) {
    struct { const char *k; int v; } map[] = {
        { "h1", TK_H1 }, { "h2", TK_H2 }, { "h3", TK_H3 },
        { "p", TK_P }, { "ul", TK_UL }, { "ol", TK_OL }, { "li", TK_LI },
        { "br", TK_BR }, { "table", TK_TABLE }, { "tr", TK_TR },
        { "td", TK_TD }, { "th", TK_TH }, { "a", TK_A },
        { "b", TK_B }, { "strong", TK_STRONG }, { "em", TK_EM },
        { "img", TK_IMG }, { "script", TK_SCRIPT }, { "style", TK_STYLE },
        { "head", TK_HEAD }, { "body", TK_BODY }, { "title", TK_TITLE },
        { "meta", TK_META }, { "link", TK_LINK }
    };
    for (int i = 0; i < (int)(sizeof(map) / sizeof(map[0])); i++) {
        const char *a = n, *b = map[i].k;
        int j = 0;
        while (b[j] && (a[j] == b[j] || a[j] == b[j] - 32)) j++;
        if (!b[j]) return map[i].v;
    }
    return TK_OTHER;
}

static void run_push(br_inst_t *b, char c) {
    if (b->run_n < BR_RUN_MAX - 1) b->run[b->run_n++] = c;
}

static void run_entity(br_inst_t *b, const char *ent, int n) {
    if (n == 4 && ent[1] == 'a' && ent[2] == 'm' && ent[3] == 'p') run_push(b, '&');
    else if (n == 3 && ent[1] == 'l' && ent[2] == 't') run_push(b, '<');
    else if (n == 3 && ent[1] == 'g' && ent[2] == 't') run_push(b, '>');
    else if (n == 5 && ent[1] == 'q' && ent[2] == 'u' && ent[3] == 'o' && ent[4] == 't') run_push(b, '"');
    else if (n == 5 && ent[1] == '#' && ent[2] == '3' && ent[3] == '9') run_push(b, '\'');
    else if (n == 5 && ent[1] == 'n' && ent[2] == 'b' && ent[3] == 's' && ent[4] == 'p') run_push(b, ' ');
}

static void run_flush(br_inst_t *b, int scale) {
    if (b->run_n == 0) return;
    /* 折叠段内空白。 */
    char out[BR_RUN_MAX]; int o = 0; int sp = 1;
    for (int i = 0; i < b->run_n; i++) {
        char c = b->run[i];
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
            if (!sp) { out[o++] = ' '; sp = 1; }
        } else { out[o++] = c; sp = 0; }
    }
    if (o && out[o - 1] == ' ') o--;
    const char *txt = pool_put(b, out, o);
    blk_spec t = br_panel(LAYER_WORK, -1, -1, 0);
    t.scale = (uint8_t)scale;
    t.role_accent = b->accent ? ROLE_ACCENT : ROLE_NONE;
    t.pad_l = 2; t.pad_r = 2;
    /* v0.1 内联 CSS 盒模型最小集（未声明项保持角色继承）。 */
    struct br_css *c = &b->css_cur;
    if (c->fg != INHERIT_COLOR) { t.role_fg = ROLE_NONE; t.fg = c->fg; }
    if (c->bg != INHERIT_COLOR) { t.role_bg = ROLE_NONE; t.bg = c->bg; }
    t.pad_l += c->pad_l; t.pad_r += c->pad_r;
    t.pad_t += c->pad_t; t.pad_b += c->pad_b;
    if (c->border_w) t.border_w = c->border_w;
    if (c->align) t.align_main = c->align;
    if (c->req_w > 0) t.req_w = c->req_w;
    else if (c->req_w_pct > 0)
        t.req_w = (BR_VP_W - 16) * c->req_w_pct / 100;
    if (c->req_h > 0) t.req_h = c->req_h;
    else if (c->req_h_pct > 0)
        t.req_h = BR_VP_H * c->req_h_pct / 100;
    if (c->max_w > 0 && t.req_w > c->max_w)
        t.req_w = c->max_w;
    block_id parent = b->cur_row ? b->cur_row : b->content;
    b_text(parent, &t, txt);
    b->blocks++;
    b->run_n = 0;
}

static void br_new_row(br_inst_t *b) {
    blk_spec r = br_panel(LAYER_WORK, -1, -1, 0);
    r.gap = 2;
    b->cur_row = b_row(b->content, &r);
    b->blocks++;
}

static void br_add_text_block(br_inst_t *b, const char *txt, int scale, int accent) {
    blk_spec t = br_panel(LAYER_WORK, -1, -1, 0);
    t.scale = (uint8_t)scale;
    t.role_accent = accent ? ROLE_ACCENT : ROLE_NONE;
    const char *p = pool_put(b, txt, xlen(txt));
    b_text(b->content, &t, p);
    b->blocks++;
}

/* ---- Markdown 本地分支（v0 行级渲染） ----------------------------------- */

static void br_navigate(br_inst_t *b, const char *url, int push_hist);

/* 路径是否为 Markdown 文档（.md / .markdown，大小写不敏感）。 */
static int br_md_ext_is(const char *u) {
    int n = xlen(u);
    if (n >= 4 && u[n - 3] == '.') {
        char a = u[n - 2], c = u[n - 1];
        if (a == 'm' || a == 'M') {
            if (c == 'd' || c == 'D') return 1;
        }
    }
    if (n >= 10) {
        static const char suf[] = ".markdown";
        int ok = 1;
        for (int k = 0; k < 9; k++) {
            char a = u[n - 9 + k];
            if (a >= 'A' && a <= 'Z') a += 32;
            if (a != suf[k]) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

/* 从本地 FS 读 Markdown 文档进 html 缓冲（相对路径按 cwd 解析）。 */
static int br_md_load(br_inst_t *b, const char *path) {
    uint32_t cl, sz;
    if (fs_resolve_file(path, &cl, &sz) != 0) return -1;
    if (br_alloc_html(b) < 0) return -1;
    int n = fs_read_at(path, (char *)b->html, 0, BR_HTML_CAP - 1);
    if (n < 0) { b->bytes = 0; return -1; }
    b->html[n] = 0;
    b->bytes = n;
    b->status_code = 200;
    b->ok = 1;
    b->elapsed_ms = 0;
    return 0;
}

enum { MD_PLAIN = 0, MD_BOLD, MD_ITAL, MD_CODE, MD_LINK };

typedef struct {
    char txt[BR_RUN_MAX];
    int  kind;
    char href[BR_URL_MAX];
} md_seg_t;

static void br_v0_link_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b) return;
    for (int i = 0; i < b->lk_n; i++) {
        if (b->lk[i].blk == id) {
            br_navigate(b, b->lk[i].href, 1);
            return;
        }
    }
}

/* 一段内联片段的块规格：折行开启，度量与绘制同口径，避免单行高误判导致叠印。 */
static blk_spec br_md_seg_spec(const md_seg_t *s) {
    blk_spec t = br_panel(LAYER_WORK, -1, -1, 0);
    t.wrap_lines = 255;
    t.ellipsis = 0;
    if (s->kind == MD_BOLD) {
        t.font_bold = 1;
    } else if (s->kind == MD_ITAL) {
        t.role_fg = ROLE_ACCENT;   /* 内核无斜体字形：以 accent 色区分 */
    } else if (s->kind == MD_CODE) {
        t.role_bg = ROLE_PANEL;
        t.border_w = 1;
        t.font_tabular = 1;
    } else if (s->kind == MD_LINK) {
        t.role_fg = ROLE_ACCENT;
        t.focusable = 1;
        t.on_click = br_v0_link_click;
    }
    return t;
}

static void br_md_seg_block(br_inst_t *b, block_id row, const md_seg_t *s) {
    blk_spec t = br_md_seg_spec(s);
    if (s->kind == MD_LINK) t.usr = b;
    block_id blk = b_text(row, &t, pool_put(b, s->txt, xlen(s->txt)));
    if (s->kind == MD_LINK && b->lk_n < BR2_LINK_MAX) {
        b->lk[b->lk_n].blk = blk;
        xcopy(b->lk[b->lk_n].href, BR_URL_MAX, s->href);
        b->lk_n++;
    }
    b->blocks++;
}

/* 统计从 i 起连续字符 c 的个数（用于反引号/星号围栏长度）。 */
static int md_run_len(const char *line, int len, int i, char c) {
    int k = 0;
    while (i + k < len && line[i + k] == c) k++;
    return k;
}

/* 解析一行内联标记：`code` / **bold** / *italic* / [text](href) / 普通文本。
 * 未闭合的开标记一并剥离，不把 `**`、`*`、反引号原样吐屏。 */
static int br_md_inline(const char *line, int len, md_seg_t *segs, int max_seg) {
    int n = 0, i = 0;
    while (i < len && n < max_seg) {
        md_seg_t *s = &segs[n];
        memset(s, 0, sizeof(*s));
        char c = line[i];

        if (c == '`') {
            int k = md_run_len(line, len, i, '`');   /* 开围栏长度 1..2 */
            int j = i + k;
            int close = j;
            while (close < len && md_run_len(line, len, close, '`') < k) close++;
            int end = close;
            int kk = 0;
            while (i + k < end && kk < BR_RUN_MAX - 1) s->txt[kk++] = line[i + k++];
            s->txt[kk] = 0;
            i = close < len ? close + md_run_len(line, len, close, '`') : len;
            s->kind = MD_CODE;
            n++;
        } else if (c == '*' && i + 1 < len && line[i + 1] == '*') {
            int j = i + 2;
            while (j + 1 < len && !(line[j] == '*' && line[j + 1] == '*')) j++;
            int closed = j + 1 < len;                /* 找到闭合 ** */
            int stop = closed ? j : len;
            int kk = 0;
            for (int q = i + 2; q < stop && kk < BR_RUN_MAX - 1; q++)
                s->txt[kk++] = line[q];
            s->txt[kk] = 0;
            i = closed ? j + 2 : len;
            s->kind = MD_BOLD;
            n++;
        } else if (c == '*') {
            int j = i + 1;
            while (j < len && line[j] != '*') j++;
            int closed = j < len;
            int stop = closed ? j : len;
            int kk = 0;
            for (int q = i + 1; q < stop && kk < BR_RUN_MAX - 1; q++)
                s->txt[kk++] = line[q];
            s->txt[kk] = 0;
            i = closed ? j + 1 : len;
            s->kind = MD_ITAL;
            n++;
        } else if (c == '[') {
            int j = i + 1;
            while (j < len && line[j] != ']') j++;
            int kk = 0;
            for (int q = i + 1; q < j && kk < BR_RUN_MAX - 1; q++)
                s->txt[kk++] = line[q];
            s->txt[kk] = 0;
            if (j < len && line[j] == ']' && j + 1 < len && line[j + 1] == '(') {
                int q = j + 2, h = 0;
                while (q < len && line[q] != ')' && h < BR_URL_MAX - 1)
                    s->href[h++] = line[q++];
                s->href[h] = 0;
                i = q < len ? q + 1 : len;
            } else {
                i = j < len ? j + 1 : len;
            }
            s->kind = MD_LINK;
            n++;
        } else {
            int kk = 0;
            while (i < len) {
                char d = line[i];
                if (d == '`' || d == '*' || d == '[') break;
                if (kk < BR_RUN_MAX - 1) s->txt[kk++] = d;
                i++;
            }
            s->txt[kk] = 0;
            s->kind = MD_PLAIN;
            n++;
        }
    }
    return n;
}

static void br_md_para_line(br_inst_t *b, const char *text, int len) {
    md_seg_t segs[8];
    int ns = br_md_inline(text, len, segs, 8);
    if (ns == 0) return;
    blk_spec row = br_panel(LAYER_WORK, -1, -1, 0);
    row.gap = 2;
    row.align_cross = XALN_START;
    block_id rid = b_row(b->content, &row);
    for (int i = 0; i < ns; i++) br_md_seg_block(b, rid, &segs[i]);
}

/* 段落：源文档每行一个 ROW。本渲染器 ROW 只做横向排布、不跨行折行，
 * 整段并入一行会把多行文本压成单行高、折行被裁/与标题叠印；按源行拆分
 * 后每行内联片段各自成行，行高与列表/标题口径一致。 */
static void br_md_paragraph(br_inst_t *b, const char *text, int len) {
    int p = 0;
    while (p < len) {
        int e = p;
        while (e < len && text[e] != '\n') e++;
        if (e > p) br_md_para_line(b, text + p, e - p);
        p = e + 1;
    }
}

/* 标题层级：用字号档 + 字重 + accent 色 + 上下留白区分；标题文本同样走内联
 * 解析，确保 `**`/`*`/反引号标记不直出到屏上。 */
static void br_md_heading(br_inst_t *b, int level, const char *text, int len) {
    md_seg_t segs[8];
    int ns = br_md_inline(text, len, segs, 8);
    blk_spec row = br_panel(LAYER_WORK, -1, -1, 0);
    row.wrap_lines = 255;
    row.ellipsis = 0;
    row.align_cross = XALN_START;
    int fs, pt, pb;
    if (level == 1)      { fs = 3; pt = 8; pb = 8; }   /* 24px */
    else if (level == 2) { fs = 2; pt = 6; pb = 6; }   /* 16px */
    else if (level == 3) { fs = 2; pt = 4; pb = 4; }
    else                 { fs = 1; pt = 4; pb = 4; }   /* 8px */
    row.pad_t = pt; row.pad_b = pb;
    block_id rid = b_row(b->content, &row);
    for (int i = 0; i < ns; i++) {
        md_seg_t *s = &segs[i];
        blk_spec t = br_md_seg_spec(s);
        t.font_size = (uint8_t)fs;
        t.font_bold = 1;
        if (level == 1) t.role_fg = ROLE_ACCENT;
        b_text(rid, &t, pool_put(b, s->txt, xlen(s->txt)));
        b->blocks++;
    }
}

/* 列表项：无序用 accent 小方块（`•` 无字形，回退会渲染成引号）；
 * 有序保留序号文本（数字/点为 ASCII，可正常渲染）。 */
static void br_md_list_item(br_inst_t *b, int ordered, const char *bullet,
                            const char *text, int len) {
    md_seg_t segs[8];
    int ns = br_md_inline(text, len, segs, 8);
    blk_spec row = br_panel(LAYER_WORK, -1, -1, 0);
    row.gap = 4;
    row.align_cross = XALN_CENTER;
    block_id rid = b_row(b->content, &row);
    if (ordered) {
        blk_spec pb = br_panel(LAYER_WORK, -1, -1, 0);
        b_text(rid, &pb, bullet);
    } else {
        blk_spec dot = br_panel(LAYER_WORK, 6, 6, 0);
        dot.role_bg = ROLE_ACCENT;
        b_rect(rid, &dot);
    }
    for (int i = 0; i < ns; i++) br_md_seg_block(b, rid, &segs[i]);
    b->blocks++;
}

/* 引用块：左侧 accent 竖线 + 引用正文。 */
static void br_md_quote(br_inst_t *b, const char *text, int len) {
    md_seg_t segs[8];
    int ns = br_md_inline(text, len, segs, 8);
    blk_spec row = br_panel(LAYER_WORK, -1, -1, 0);
    row.gap = 6;
    row.align_cross = XALN_STRETCH;
    block_id rid = b_row(b->content, &row);
    blk_spec bar = br_panel(LAYER_WORK, 2, -1, 0);
    bar.role_bg = ROLE_ACCENT;
    bar.align_cross = XALN_STRETCH;
    b_rect(rid, &bar);
    for (int i = 0; i < ns; i++) br_md_seg_block(b, rid, &segs[i]);
    b->blocks++;
}

static void br_md_code_line(br_inst_t *b, const char *text, int len) {
    blk_spec t = br_panel(LAYER_WORK, BR_VP_W - 16, 16, 0);
    t.role_bg = ROLE_PANEL;
    t.pad_l = 4;
    t.font_tabular = 1;
    t.wrap_lines = 0;                    /* 代码块保留原始换行与缩进，不折行 */
    b_text(b->content, &t, pool_put(b, text, len));
    b->blocks++;
}

static void br_md_parse(br_inst_t *b, const uint8_t *src, int len) {
    b->pool_n = 0; b->run_n = 0; b->lk_n = 0;
    b->nodes = 0; b->blocks = 0;

    int i = 0, in_code = 0;
    char para[BR_RUN_MAX]; int pn = 0;

    while (i < len) {
        int e = i;
        while (e < len && src[e] != '\n') e++;
        int ll = e - i;
        const char *line = (const char *)src + i;
        int st = 0;
        while (st < ll && (line[st] == ' ' || line[st] == '\t')) st++;
        int rl = ll - st;
        const char *body = line + st;

        /* 围栏代码块 ``` 开关：开关行本身不渲染。 */
        if (st <= 3 && rl >= 3 && body[0] == '`' && body[1] == '`' && body[2] == '`') {
            in_code = !in_code;
            i = e + 1;
            continue;
        }
        if (in_code) {
            br_md_code_line(b, body, rl);
            i = e + 1;
            continue;
        }
        /* 空行：先把挂起的段落 flush 掉再清空缓冲（原实现直接置 pn=0，
         * 段落文本被丢弃——intro/混排两段正文就是这样在空行处整段掉帧）。 */
        if (rl == 0) {
            if (pn > 0) { br_md_paragraph(b, para, pn); pn = 0; }
            i = e + 1; continue;
        }

        /* 标题 # .. #### */
        if (body[0] == '#') {
            int level = 0;
            while (level < rl && body[level] == '#' && level < 4) level++;
            if (level >= 1 && level <= 4 &&
                (body[level] == ' ' || body[level] == '\t')) {
                int t = level + 1;
                while (t < rl && (body[t] == ' ' || body[t] == '\t')) t++;
                if (pn > 0) { br_md_paragraph(b, para, pn); pn = 0; }
                br_md_heading(b, level, body + t, rl - t);
                i = e + 1;
                continue;
            }
        }

        /* 引用 > */
        if (body[0] == '>' && rl > 1 &&
            (body[1] == ' ' || body[1] == '\t')) {
            if (pn > 0) { br_md_paragraph(b, para, pn); pn = 0; }
            br_md_quote(b, body + 2, rl - 2);
            i = e + 1;
            continue;
        }

        /* 水平线 --- / ***：每条只画一条分隔线。 */
        if ((rl >= 3 && body[0] == '-' && body[1] == '-' && body[2] == '-') ||
            (rl >= 3 && body[0] == '*' && body[1] == '*' && body[2] == '*')) {
            if (pn > 0) { br_md_paragraph(b, para, pn); pn = 0; }
            blk_spec dv = br_panel(LAYER_WORK, BR_VP_W - 16, 2, 0);
            b_divider(b->content, &dv);
            b->blocks++;
            i = e + 1;
            continue;
        }

        /* 无序列表 */
        if ((body[0] == '-' || body[0] == '*') && rl > 1 &&
            (body[1] == ' ' || body[1] == '\t')) {
            if (pn > 0) { br_md_paragraph(b, para, pn); pn = 0; }
            br_md_list_item(b, 0, 0, body + 2, rl - 2);
            i = e + 1;
            continue;
        }

        /* 有序列表 1. / 12. */
        int ol = 0;
        while (ol < rl && body[ol] >= '0' && body[ol] <= '9') ol++;
        if (ol > 0 && ol < rl && body[ol] == '.' &&
            ol + 1 < rl && (body[ol + 1] == ' ' || body[ol + 1] == '\t')) {
            char bullet[14]; int bn = 0;
            for (int d = 0; d < ol && bn < 12; d++) bullet[bn++] = body[d];
            bullet[bn++] = '.'; bullet[bn++] = ' '; bullet[bn] = 0;
            if (pn > 0) { br_md_paragraph(b, para, pn); pn = 0; }
            br_md_list_item(b, 1, bullet, body + ol + 2, rl - ol - 2);
            i = e + 1;
            continue;
        }

        /* 普通段落：折入缓冲（源行用 \n 分隔，flush 时按行拆 ROW） */
        if (pn > 0) para[pn++] = '\n';
        int k = 0;
        while (k < rl && pn < BR_RUN_MAX - 1) para[pn++] = body[k++];
        i = e + 1;
    }
    if (pn > 0) br_md_paragraph(b, para, pn);
}


/* ---- 图片解码（BMP/PPM 内存/FS 路径；PNG/JPEG 浮点路径本内核不支持） ------ */

static uint16_t br_rd_u16(const uint8_t *p) {
    return (uint16_t)(p[0] | (p[1] << 8));
}
static int32_t br_rd_i32(const uint8_t *p) {
    return (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16) |
                     ((uint32_t)p[3] << 24));
}

static void br_free_img(br_inst_t *b) {
    for (int p = 0; p < b->img_pages; p++) frame_free(b->img_phys[p]);
    b->img_pages = 0; b->img_buf = 0; b->img_w = b->img_h = 0;
}

static int br_img_alloc(br_inst_t *b, int w, int h) {
    int bytes = w * h * 3;
    int pages = (bytes + 4095) / 4096;
    if (pages > BR_IMG_MAX_PAGES) return -1;
    for (int p = 0; p < pages; p++) {
        uint32_t pa = frame_alloc();
        if (!pa) { br_free_img(b); return -1; }
        b->img_phys[p] = pa;
    }
    b->img_pages = pages;
    b->img_buf = (uint8_t *)b->img_phys[0];
    memset(b->img_buf, 0, bytes);
    b->img_w = w; b->img_h = h;
    return 0;
}

static int br_decode_bmp_path(br_inst_t *b, const char *path) {
    uint8_t hdr[64];
    int n = fs_read_at(path, (char *)hdr, 0, sizeof(hdr));
    if (n < 34) return -1;
    if (hdr[0] != 'B' || hdr[1] != 'M') return -1;
    uint32_t data_off = br_rd_u16(hdr + 10);
    int32_t info = br_rd_i32(hdr + 14);
    if (info < 40) return -1;
    int32_t wh = br_rd_i32(hdr + 22);
    int32_t w = br_rd_i32(hdr + 18);
    int bpp = br_rd_u16(hdr + 28);
    uint32_t comp = (uint32_t)br_rd_i32(hdr + 30);
    if (comp != 0) return -1;                      /* RLE/压缩：不支持 */
    if (bpp != 24 && bpp != 32) return -1;         /* 调色板：不支持 */
    if (w <= 0 || w > 800) return -1;
    int topdown = wh < 0;
    int h = topdown ? -wh : wh;
    if (h <= 0 || h > 600) return -1;

    int bpc = bpp / 8;
    int stride = ((w * bpc + 3) & ~3);
    if (br_img_alloc(b, w, h) < 0) return -1;
    static uint8_t row[3204];
    for (int y = 0; y < h; y++) {
        int got = fs_read_at(path, (char *)row, data_off + y * stride, stride);
        if (got < bpc * w) return -1;
        int dst = topdown ? y : (h - 1 - y);
        for (int x = 0; x < w; x++) {
            uint8_t B = row[x * bpc];
            uint8_t G = row[x * bpc + 1];
            uint8_t R = row[x * bpc + 2];
            uint8_t *d = b->img_buf + (dst * w + x) * 3;
            d[0] = R; d[1] = G; d[2] = B;
        }
    }
    return 0;
}

static int br_decode_ppm_path(br_inst_t *b, const char *path) {
    char hdr[256];
    int n = fs_read_at(path, hdr, 0, sizeof(hdr) - 1);
    if (n < 5) return -1;
    hdr[n] = 0;
    if (hdr[0] != 'P' || hdr[1] != '6') return -1;
    int p = 2;
    int vals[3] = { 0, 0, 0 };
    for (int v = 0; v < 3; v++) {
        while (hdr[p] == ' ' || hdr[p] == '\t' || hdr[p] == '\n' ||
               hdr[p] == '\r' || hdr[p] == '#') {
            if (hdr[p] == '#') while (hdr[p] && hdr[p] != '\n') p++;
            else p++;
        }
        while (hdr[p] >= '0' && hdr[p] <= '9') {
            vals[v] = vals[v] * 10 + (hdr[p] - '0'); p++;
        }
    }
    int w = vals[0], h = vals[1];
    if (w <= 0 || h <= 0 || w > 800 || h > 600) return -1;
    int data_off = p;
    if (br_img_alloc(b, w, h) < 0) return -1;
    static uint8_t row[3204];
    for (int y = 0; y < h; y++) {
        int got = fs_read_at(path, (char *)row, data_off + y * w * 3, w * 3);
        if (got < w * 3) return -1;
        for (int x = 0; x < w; x++) {
            uint8_t *d = b->img_buf + (y * w + x) * 3;
            d[0] = row[x * 3]; d[1] = row[x * 3 + 1]; d[2] = row[x * 3 + 2];
        }
    }
    return 0;
}

static void br_img_embed(br_inst_t *b, const char *src) {
    block *bl = btable_alloc(BLK_CANVAS);
    if (!bl) return;
    block_id parent = b->cur_row ? b->cur_row : b->content;
    tree_attach(btable_get(parent), bl);
    int dw = b->img_w, dh = b->img_h;
    if (dw > BR_VP_W - 16) { dh = dh * (BR_VP_W - 16) / dw; dw = BR_VP_W - 16; }
    bl->req_w = dw; bl->req_h = dh;
    bl->pix_w = b->img_w; bl->pix_h = b->img_h;
    bl->buf = b->img_buf;
    bl->layer = LAYER_WORK; bl->visible = 1; bl->dirty_layout = 1;
    b->blocks++;
    ser_write("GUI:br img "); ser_write(src);
    ser_write(" w="); br_dec((uint32_t)b->img_w);
    ser_write(" h="); br_dec((uint32_t)b->img_h);
    ser_write("\n");
}

static int br_ext_is(const char *src, const char *ext) {
    int n = xlen(src), en = xlen(ext);
    if (n < en) return 0;
    const char *s = src + n - en;
    for (int i = 0; i < en; i++) {
        char a = s[i], b = ext[i];
        if (a >= 'A' && a <= 'Z') a += 32;
        if (b >= 'A' && b <= 'Z') b += 32;
        if (a != b) return 0;
    }
    return 1;
}

static void br_img_handle(br_inst_t *b, const char *src) {
    if (!src || !*src) { br_add_text_block(b, "[img: ?]", 1, 0); return; }
    int is_bmp = br_ext_is(src, ".bmp");
    int is_ppm = br_ext_is(src, ".ppm");
    int is_png = br_ext_is(src, ".png");
    int is_jpg = br_ext_is(src, ".jpg") || br_ext_is(src, ".jpeg");

    if (is_png || is_jpg) {
        ser_write("GUI:br img unsupported "); ser_write(src); ser_write("\n");
        char ph[BR_URL_MAX + 16];
        xcopy(ph, sizeof(ph), trs("[img: unsupported ", "[图片: 不支持 "));
        xcat(ph, sizeof(ph), src); xcat(ph, sizeof(ph), "]");
        br_add_text_block(b, ph, 1, 0);
        return;
    }
    /* 本地 FS 路径：直接解码 BMP/PPM。 */
    if (src[0] == '/' && (is_bmp || is_ppm)) {
        int rc = is_bmp ? br_decode_bmp_path(b, src) : br_decode_ppm_path(b, src);
        if (rc == 0) { br_img_embed(b, src); return; }
    }
    /* http(s) 同源图片本轮未接入内存解码；占位保留。 */
    char ph[BR_URL_MAX + 12];
    xcopy(ph, sizeof(ph), trs("[img: ", "[图片: "));
    xcat(ph, sizeof(ph), src); xcat(ph, sizeof(ph), "]");
    br_add_text_block(b, ph, 1, 0);
}

/* 解析一个标签；返回 1 表示消费到 '>'。 */
static int br_parse_tag(br_inst_t *b) {
    /* b->pos 指向 '<' */
    int close = 0;
    int i = b->pos + 1;
    if (i < br_hlen(b) && b->html[i] == '/') { close = 1; i++; }

    char name[32]; int nn = 0;
    while (i < br_hlen(b) && b->html[i] > ' ' && b->html[i] != '>'
           && b->html[i] != '/' && nn < 31) {
        name[nn++] = (char)b->html[i]; i++;
    }
    name[nn] = 0;
    int kind = tk_name(name);

    /* 属性（v0 只取 a[href] / img[src]，收集到局部，不建属性表）。 */
    char src[BR_URL_MAX]; src[0] = 0;
    char style[BR_URL_MAX]; style[0] = 0;
    while (i < br_hlen(b) && b->html[i] != '>') {
        while (i < br_hlen(b) && (b->html[i] == ' ' || b->html[i] == '/')) i++;
        if (i >= br_hlen(b) || b->html[i] == '>') break;
        char key[24]; int nk = 0;
        while (i < br_hlen(b) && b->html[i] != '=' &&
               b->html[i] != ' ' && b->html[i] != '/' && b->html[i] != '>' && nk < 23) {
            key[nk++] = (char)b->html[i]; i++;
        }
        key[nk] = 0;
        while (i < br_hlen(b) && (b->html[i] == ' ' || b->html[i] == '/')) i++;
        if (i < br_hlen(b) && b->html[i] == '=') i++;
        while (i < br_hlen(b) && b->html[i] == ' ') i++;
        char val[BR_URL_MAX]; int nv = 0;
        if (i < br_hlen(b) && (b->html[i] == '"' || b->html[i] == '\'')) {
            char q = b->html[i++];
            while (i < br_hlen(b) && b->html[i] != q && nv < BR_URL_MAX - 1)
                val[nv++] = (char)b->html[i++];
            if (i < br_hlen(b)) i++;
        } else {
            while (i < br_hlen(b) && b->html[i] != ' ' && b->html[i] != '>' && nv < BR_URL_MAX - 1)
                val[nv++] = (char)b->html[i++];
        }
        val[nv] = 0;
        if ((key[0] == 's' || key[0] == 'S') && key[1] == 'r') xcopy(src, sizeof(src), val);
        if ((key[0] == 's' || key[0] == 'S') && key[1] == 't' && key[2] == 'y')
            xcopy(style, sizeof(style), val);
    }
    if (i < br_hlen(b)) i++;      /* '>' */
    b->pos = i;

    if (!close) b->nodes++;
    if (!close) css_parse(b, style);

    switch (kind) {
    case TK_H1: run_flush(b, 1); break;
    case TK_H2: case TK_H3: run_flush(b, 1); break;
    case TK_P: run_flush(b, 1); break;
    case TK_LI:
        run_flush(b, 1);
        br_new_row(b);
        run_push(b, '-'); run_push(b, ' ');
        break;
    case TK_BR: run_flush(b, 1); break;
    case TK_TR: run_flush(b, 1); br_new_row(b); break;
    case TK_TD: case TK_TH: run_flush(b, 1); break;
    case TK_A: b->accent = 1; break;
    case TK_IMG: {
        run_flush(b, 1);
        br_img_handle(b, src);
        break;
    }
    case TK_SCRIPT: case TK_STYLE: {
        /* 跳过 RCDATA 正文直到对应闭合标签。 */
        const char *stop = kind == TK_SCRIPT ? "</script" : "</style";
        int sl = kind == TK_SCRIPT ? 8 : 7;
        int j = b->pos;
        while (j + sl <= br_hlen(b)) {
            int m = 1;
            for (int k = 0; k < sl; k++) {
                char c = b->html[j + k];
                if (c != stop[k] && c != stop[k] - 32) { m = 0; break; }
            }
            if (m) { while (j < br_hlen(b) && b->html[j] != '>') j++; b->pos = j + 1; break; }
            j++;
        }
        break;
    }
    default: break;
    }

    if (close) {
        switch (kind) {
        case TK_H1: case TK_H2: case TK_H3: case TK_P: case TK_LI:
        case TK_TD: case TK_TH: run_flush(b, 1); break;
        case TK_TR: case TK_TABLE: b->cur_row = 0; break;
        case TK_A: b->accent = 0; break;
        default: break;
        }
    }
    return 1;
}

static void br_parse_html(br_inst_t *b, const uint8_t *html, int len) {
    b->pool_n = 0; b->run_n = 0;
    css_reset(b);
    b->pos = 0; b->accent = 0; b->cur_row = 0;
    b->nodes = 0; b->blocks = 0;

    while (b->pos < len) {
        if (html[b->pos] == '<') {
            if (b->pos + 3 < len && html[b->pos + 1] == '!' &&
                html[b->pos + 2] == '-' && html[b->pos + 3] == '-') {
                int j = b->pos + 4;
                while (j + 3 <= len && !(html[j] == '-' && html[j + 1] == '-' && html[j + 2] == '>')) j++;
                b->pos = j + 3 <= len ? j + 3 : len;
                continue;
            }
            if (b->pos + 1 < len && (html[b->pos + 1] == '!' || html[b->pos + 1] == '?')) {
                while (b->pos < len && html[b->pos] != '>') b->pos++;
                if (b->pos < len) b->pos++;
                continue;
            }
            br_parse_tag(b);
        } else {
            char c = html[b->pos];
            if (c == '&') {
                int e = b->pos + 1;
                while (e < len && html[e] != ';' && html[e] != '<' && html[e] != ' ' && e - b->pos < 8) e++;
                if (e < len && html[e] == ';') {
                    run_entity(b, (const char *)html + b->pos, e - b->pos + 1);
                    b->pos = e + 1;
                    continue;
                }
            }
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') run_push(b, ' ');
            else run_push(b, c);
            b->pos++;
        }
    }
    run_flush(b, 1);
}

/* ---- 取页 ---------------------------------------------------------------- */

/* 方案前缀比较（大小写不敏感；只认 https://）。 */
static int br_scheme_https(const char *u) {
    static const char *p = "https://";
    for (int i = 0; i < 8; i++) {
        char c = u[i];
        if (!c) return 0;
        if (c >= 'A' && c <= 'Z') c = (char)(c + 32);
        if (c != p[i]) return 0;
    }
    return 1;
}

static int br_fetch(br_inst_t *b, const char *url) {
    b->ok = 0; b->bytes = 0; b->status_code = 0; b->elapsed_ms = 0;
    if (br_alloc_html(b) < 0) { br_set_status(b, trs("out of memory", "内存不足")); return -1; }

    if (!net_up()) { br_set_status(b, trs("network not ready", "网络未就绪")); return -1; }

    uint32_t t0 = uptime_ms();
    int status = 0; long total = 0;
    int is_https = br_scheme_https(url);
    int n;
    if (is_https) {
        /* v2.98：https 解禁。TLS 客户端校验链/内置根锚点/有效期/SAN，
         * 失败返回 -8；正文整包写进预分配的连续帧缓冲。 */
        if (br_alloc_html_cap(b, BR_HTTPS_PAGES) < 0) {
            br_set_status(b, trs("out of memory", "内存不足"));
            return -1;
        }
        n = net_http_download(url, b->html, b->pages * 4096 - 1);
        status = net_http_last_status();
        total = n >= 0 ? n : 0;
    } else {
        n = net_http_download_stream(url, 0, br_stream_sink, b,
                                     &status, &total);
    }
    uint32_t t1 = uptime_ms();
    b->elapsed_ms = t1 > t0 ? t1 - t0 : 0;

    if (n < 0) {
        b->bytes = 0;
        char msg[BR_STATUS_MAX];
        const char *why;
        switch (n) {
        case -7:  why = trs("redirect https blocked", "阻止跳转 https"); break;
        case -2:  why = trs("dns failed", "DNS 解析失败"); break;
        case -3:  why = trs("connect failed", "连接失败"); break;
        case -4:  why = trs("http status error", "HTTP 状态错误"); break;
        case -5:  why = trs("no reply", "无响应"); break;
        case -8:
            if (is_https) {                     /* TLS 信任失败：自签/过期/主机名不符 */
                why = trs("certificate rejected", "证书校验失败");
                b->err_kind = 4;
            } else {
                why = trs("redirect loop", "跳转循环");
            }
            break;
        case -9:                                /* TLS 链/签名/锚点/SAN 校验拒绝 */
            if (is_https) {
                why = trs("certificate rejected", "证书校验失败");
                b->err_kind = 4;
            } else {
                why = trs("fetch error", "抓取失败");
            }
            break;
        case -11: why = trs("truncated body", "正文被截断"); break;
        case -13: why = trs("body needs resume", "正文需续传"); break;
        default:  why = trs("fetch error", "抓取失败"); break;
        }
        xcopy(msg, sizeof(msg), why);
        xcat(msg, sizeof(msg), " (");
        xnum(msg, sizeof(msg), (uint32_t)(-n));
        xcat(msg, sizeof(msg), ")");
        xcopy(b->err_msg, sizeof(b->err_msg), msg);
        br_set_status(b, msg);
        return n;
    }
    b->bytes = (int)total;
    b->status_code = status;
    b->ok = 1;
    return 0;
}

/* ---- 子树重建 ------------------------------------------------------------ */

static void br_close_subtree(br_inst_t *b) {
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(b->root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    if (b->root) { b_remove(b->root); b->root = 0; }
    b->addr_blk = b->content = b->status_blk = 0;
    /* 帧驱动演示页：注销合成帧回调，避免野 usr 指到已释放实例。 */
    gui_frame_cb_remove(b);
    b->anim_demo = 0; b->anim_blk = 0; b->counter_blk = 0; b->cb_slot = -1;
    br_free_img(b);
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

static void br_click_back(block_id id, int32_t lx, int32_t ly);
static void br_click_fwd(block_id id, int32_t lx, int32_t ly);
static void br_click_refresh(block_id id, int32_t lx, int32_t ly);
static void br_click_stop(block_id id, int32_t lx, int32_t ly);
static void br_addr_click(block_id id, int32_t lx, int32_t ly);
static void br_click_close(block_id id, int32_t lx, int32_t ly);
static void br_close_inst(int slot, int report);
static void br2_nav(br_inst_t *b, const char *url, int push);   /* v2 入口，定义见文件后半 */

/* 地址栏自绘：编辑缓冲 + 光标竖线。 */
static void br_addr_render(block_id id) {
    block *bl = btable_get(id);
    if (!bl) return;
    br_inst_t *b = (br_inst_t *)bl->usr;
    if (!b) return;
    const struct style *tok = gui_active_style();
    /* 块文本已置空（见 b_text 调用点），本回调是地址栏唯一绘制者。
     * 这里只画插入光标。原先这里再画一遍 b->addr，位置是 (pad_l,(h-16)/2)，
     * 与通用路径的 (0,0) 差 1~2px —— 同一串地址叠两层，16px 1px 笔画的字
     * 直接糊成一团（用户 2026-12-11 反馈"只能勉强分辨"）。 */
    int x = bl->x;      /* 与通用路径同起点/同基线：块文本已置空，这里是唯一绘制者 */
    int y = bl->y;
    gui_draw_text(x, y, b->addr, tok->fg, 1);
    if (!b->addr_focused) return;
    int cx = x + 8 * b->addr_pos;
    int maxx = bl->x + bl->w - 2;
    if (cx > maxx) cx = maxx;
    gui_fill_rect(cx, y, 2, 16, tok->accent);
}

/* 点击窗口任意位置：raise 置前 + 切回浏览器自己的键盘钩子。 */
static void br_root_click(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b || !b->in_use) return;
    br_focus(b->slot);
    b->addr_focused = 0;
    block *ab = btable_get(b->addr_blk);
    /* 失焦光标翻转：文本未变，仅地址栏面板自身重绘（整块）。 */
    if (ab) gui_mark_dirty(ab->id);
}

static void br_build_ui(br_inst_t *b) {
    block_id root_id = gui_root_block()->id;
    blk_spec root = br_panel(LAYER_WORK, BR_VP_W + 16, BR_VP_H + 86, 1);
    root.pad_l = 8; root.pad_r = 8; root.pad_t = 8; root.pad_b = 8;
    root.gap = 4; root.focusable = 1;
    root.drag_mode = DRAG_TITLE;   /* v2.83 需求 3：标题带拖动 */
    root.on_click = br_root_click;
    root.usr = b;
    b->root = b_column(root_id, &root);
    block *pr = btable_get(b->root);
    gui_set_pos(pr, 112, 48);
    pr->st.corner_radius = 16;   /* §16.1 外框 r16 */
    ui_z_front(pr);   /* z 来源 (c)：挂树时取一次本层 max+1，与其余三组件口径一致 */

    /* 标题条：标签 + 方形关闭钮（与 term/notepad/settings/filemgr/images 同款语汇）。
     * 必须是 root 首个子块：registry 的 reg_title_accent 靠它切聚焦 accent（P1-3）。 */
    {
        /* v2.83 需求 1/2/4：统一标题栏（跟随宽度 + [-][□][x]，钮不铺底）。 */
        blk_spec title = br_panel(LAYER_WORK, BR_VP_W, 20, 0);
        title.pad_l = 4;
        gui_tbar_t tbar;
        gui_tbar_build(b->root, &title, trs("Browser", "浏览器"),
                       br_click_close, b, 1, &tbar);
        b->title_blk = tbar.text;   /* B12 语言同步重写标题文本块 */
        b->blocks++;
    }

    /* 工具栏：Back / Fwd / Refresh / Stop + 地址栏。 */
    blk_spec bar = br_panel(LAYER_WORK, BR_VP_W, 22, 0);
    bar.gap = 4;
    block_id toolbar = b_row(b->root, &bar);

    static const char *btn_en[4] = { "Back", "Fwd", "Refresh", "Stop" };
    static const char *btn_zh[4] = { "后退", "前进", "刷新", "停止" };
    static void (*bclick[4])(block_id, int32_t, int32_t) = {
        br_click_back, br_click_fwd, br_click_refresh, br_click_stop
    };
    for (int i = 0; i < 4; i++) {
        blk_spec btn = br_panel(LAYER_WORK, 56, 20, 1);
        btn.border_w = 1;
        btn.align_cross = XALN_CENTER;
        btn.focusable = 1;          /* 纳入 Tab 焦点链 + 点击聚焦（v298-batch2） */
        btn.on_click = bclick[i];
        btn.usr = b;
        b->btn[i] = b_button(toolbar, &btn, trs(btn_en[i], btn_zh[i]));   /* 控件语汇与各窗 Close 统一 */
        b->blocks++;
    }

    /* 宽度不能写 -1：layout 把负宽归零（layout.c:29），地址栏实际宽 0，
     * 文字画出去后被父裁剪，只剩 "sam" 三个字母（用户 2026-12-11 反馈）。
     * 用 grow=1 吃满工具条剩余宽度。 */
    blk_spec addr = br_panel(LAYER_WORK, 0, 20, 1);
    addr.grow = 1;
    addr.role_bg = ROLE_BG;
    addr.focusable = 1;         /* 地址栏纳入 Tab 焦点链（v298-batch2） */
    addr.on_click = br_addr_click;
    addr.usr = b;
    addr.render = br_addr_render;
    b->addr_blk = b_rect(toolbar, &addr);   /* RECT 才吃 grow；文本由 render 自绘 */

    /* 内容视口：v0 顶部排布，超出由裁剪栈裁掉。 */
    blk_spec view = br_panel(LAYER_WORK, BR_VP_W, BR_VP_H, 0);
    view.gap = 3; view.pad_l = 4; view.pad_r = 4; view.pad_t = 4; view.pad_b = 4;
    /* T-2026-12-06-04（低风险半）：content 用声明式弹性 —— 窗口拉高后视口吃掉
     * 纵向剩余（原来恒 BR_VP_H，余量全变成底部死区），横向也跟随窗口宽。
     * 仍未做：页内百分比按 BR_VP_W/BR_VP_H 常量算（分页/滚动一并改，留给下一轮）。 */
    view.grow = 1;
    view.align_cross = XALN_STRETCH;
    b->content = b_column(b->root, &view);

    blk_spec st = br_panel(LAYER_WORK, BR_VP_W, 16, 0);
    /* 状态行锚底：视口变高后不再停在打开时的 y（T-06-04 低风险半）。 */
    st.anchor = ANC_B;
    st.align_cross = XALN_STRETCH;
    b->status_blk = b_text(b->root, &st, b->status);
}

/* ==========================================================================
 * v2 窗口：标签条 + 视口滚动（BR2_ENABLE=1 才生效）
 *   设计：docs/developer/93-设计规格/gui/browser-v2.md（§2.1 几何 / §2.4 参数 /
 *         §3 标签 / §5 滚动）
 *   本轮边界（写清楚，别当成做完）：
 *     · 标签承载"样本页"（行数组），每标签独立 URL / 历史 / 滚动位；
 *       **每标签独立 HTML 缓冲未做**（下轮：把 br_alloc_html/br_stream_sink 挂到 tab）
 *     · 网络取页仍走 v0 路径；BR2_ENABLE=0 时本段一行都不参与
 *     · 视口滚动走内核现成机制：overflow=OVF_SCROLL + sb.c 滚动条 + input.c
 *       父链滚轮（input.c:274-277），浏览器侧不注册任何 wheel 钩子
 * ========================================================================== */

static void br2_tab_click(block_id id, int32_t lx, int32_t ly);
static void br2_plus_click(block_id id, int32_t lx, int32_t ly);
static void br2_back_click(block_id id, int32_t lx, int32_t ly);
static void br2_fwd_click(block_id id, int32_t lx, int32_t ly);
static void br2_reload_click(block_id id, int32_t lx, int32_t ly);
static void br2_window_build(br_inst_t *b);
static void br2_tab_activate(br_inst_t *b, int i);
static void br2_tab_close(br_inst_t *b, int i);
static void br2_nav(br_inst_t *b, const char *url, int push);
static void br2_link_click(block_id id, int32_t lx, int32_t ly);
static void br2_err_page(br_inst_t *b, block_id vp, int kind);
static void br2_img_page(br_inst_t *b, block_id vp);
static void br2_card_stack(br_inst_t *b, block_id vp, const char *tag, int rows);

/* 页面行文本：与宿主原型 browser_proto.py 的 DOCS 同构（便于交叉核对帧） */
static void br2_doc_line(char *dst, int cap, const char *tag, int i) {
    dst[0] = 0;
    xcat(dst, cap, "Line ");
    if (i < 10) xcat(dst, cap, "0");
    xnum(dst, cap, (uint32_t)i);
    xcat(dst, cap, " [");
    xcat(dst, cap, tag);
    xcat(dst, cap, "] the quick brown fox 0123456789");
}

static int br2_doc_rows(const char *tag) {
    if (!tag) return 18;
    if (tag[0] == 'l') return 78;      /* long：≈3 屏（78×16=1248 > 416） */
    if (tag[0] == 'd') return 34;      /* docs */
    if (tag[0] == 'a') return 3;       /* about */
    if (tag[0] == 'p' && tag[1] == 'a') return 8;   /* page：div 栈 + 链接 */
    if (tag[0] == 'p') return 4;       /* png */
    if (tag[0] == 'e') return 4;       /* err */
    return 18;                          /* home */
}

/* url 里是否有子串（大小写不敏感，够用） */
static int br2_has(const char *s, const char *sub) {
    if (!s || !sub || !*sub) return 0;
    for (int i = 0; s[i]; i++) {
        int k = 0;
        while (sub[k]) {
            char a = s[i + k], c = sub[k];
            if (!a) return 0;
            if (a >= 'A' && a <= 'Z') a += 32;
            if (c >= 'A' && c <= 'Z') c += 32;
            if (a != c) break;
            k++;
        }
        if (!sub[k]) return 1;
    }
    return 0;
}

static br2_tab_t *br2_cur(br_inst_t *b) {
    if (b->active < 0 || b->active >= b->n_tabs) return 0;
    return &b->tab[b->active];
}

/* 拆树（保留落位）。v0 的 br_close_subtree 只认 v0 字段，这里单独一份。 */
static void br2_clear_tree(br_inst_t *b) {
    block *pr = btable_get(b->root);
    if (pr) { b->wx = pr->x; b->wy = pr->y; gui_mark_dirty_union(0, pr->x, pr->y, pr->w, pr->h); }
    if (b->root) { b_remove(b->root); b->root = 0; }
    b->addr_blk = b->content = b->status_blk = b->title_blk = 0;
    b->tab_strip = b->tab_plus = b->vp = 0;
    b->lk_n = 0;
    for (int i = 0; i < BR2_TAB_MAX; i++) b->tab_blk[i] = 0;
    for (int i = 0; i < 3; i++) b->btn2[i] = 0;
    br_free_img(b);
}

/* 视口内容：页高由块决定（sb.c 的 content_extent 自己算，这里不报高度） */
static void br2_view_build(br_inst_t *b, block_id vp) {
    br2_tab_t *t = br2_cur(b);
    const char *tag = (t && t->doc_tag) ? t->doc_tag : "home";
    if (tag[0] == 'e') { br2_err_page(b, vp, b->err_kind ? b->err_kind : 2); return; }
    if (tag[0] == 'p' && tag[1] == 'n') { br2_img_page(b, vp); return; }
    br2_card_stack(b, vp, tag, br2_doc_rows(tag));
}

/* 正文行 + 深度 2 的 div 栈（card > inner > 文本/链接） */
static void br2_card_stack(br_inst_t *b, block_id vp, const char *tag, int rows) {
    char lb[96];
    for (int i = 0; i < rows; i++) {
        if (i == 2) {
            /* 深度 1：卡片 = div -> COLUMN，1px 描边 + 半径 8 + 四周 pad 8。
             * 宽 640 = 696 - 56（左右各内缩，避开 flush_rule 把贴边圆角归零）。 */
            blk_spec card = br_panel(LAYER_WORK, BR2_CARD_W, 72, 1);
            card.pad_l = card.pad_r = card.pad_t = card.pad_b = 8;
            card.gap = 0;
            card.align_cross = XALN_START;
            card.corner_tl = card.corner_tr = card.corner_br = card.corner_bl = 8;
            block_id cd = b_column(vp, &card);
            b->blocks++;

            blk_spec h = br_panel(LAYER_WORK, BR2_CARD_W - 18, 16, 0);
            h.font_bold = 1;
            b_text(cd, &h, pool_put(b, "div depth 1: COLUMN pad8 radius8 border1", 41));
            b->blocks++;

            /* 深度 2：内层 div（无描边、半径 0、bg 色），证明嵌套容器 */
            blk_spec in = br_panel(LAYER_WORK, BR2_CARD_W - 18, 32, 0);
            in.pad_l = in.pad_r = in.pad_t = in.pad_b = 8;
            in.gap = 0;
            in.align_cross = XALN_START;
            in.role_bg = ROLE_BG;
            block_id id2 = b_column(cd, &in);
            b->blocks++;

            blk_spec l1 = br_panel(LAYER_WORK, BR2_CARD_W - 34, 16, 0);
            b_text(id2, &l1, pool_put(b, "div depth 2: inner COLUMN pad8 radius0", 39));
            b->blocks++;

            /* 链接行：块级（span 没有 inline 布局，browser-v2.md §4.2） */
            blk_spec lk = br_panel(LAYER_WORK, BR2_CARD_W - 34, 16, 0);
            lk.role_fg = ROLE_ACCENT;
            lk.on_click = br2_link_click;
            lk.focusable = 1;
            lk.usr = b;
            block_id lid = b_text(id2, &lk, pool_put(b, "link: sample://local/docs", 26));
            if (b->lk_n < BR2_LINK_MAX) {
                b->lk[b->lk_n].blk = lid;
                xcopy(b->lk[b->lk_n].href, BR_URL_MAX, "sample://local/docs");
                b->lk_n++;
            }
            b->blocks++;
            continue;                       /* 该行已被卡片吃下 */
        }
        blk_spec ln = br_panel(LAYER_WORK, BR2_LINE_W, 16, 0);
        br2_doc_line(lb, sizeof(lb), tag, i);
        b_text(vp, &ln, pool_put(b, lb, xlen(lb)));
        b->blocks++;
    }
}

/* ---- PNG 通道（png.h v1：8 位、0/2/3/6、逐行 sink，见 images.c:215） ---- */

static int br2_png_read(void *ctx, uint32_t off, void *dst, uint32_t len) {
    return fs_read_at((const char *)ctx, (char *)dst, (int)off, (int)len);
}

static int br2_png_row(void *ctx, int y, const uint8_t *rgb, int w) {
    br_inst_t *b = (br_inst_t *)ctx;
    uint32_t n = (uint32_t)w * 3u;
    uint8_t *d = b->img_buf + (uint32_t)y * n;
    for (uint32_t i = 0; i < n; i++) d[i] = rgb[i];
    return 0;
}

/* 解一张 PNG 进 img_buf；失败返回 <0（调用方退占位图）。 */
static int br2_img_png(br_inst_t *b, const char *path) {
    png_src  src;
    png_info info;
    src.ctx = (void *)path;
    src.read = br2_png_read;
    info.w = 0; info.h = 0; info.color_type = -1; info.bit_depth = 0; info.palette_n = 0;
    if (png_probe(&src, &info) != PNG_OK) return -1;
    if (br_img_alloc(b, info.w, info.h) < 0) return -1;
    if (png_decode(&src, &info, br2_png_row, b) != PNG_OK) { br_free_img(b); return -1; }
    b->img_w = info.w;
    b->img_h = info.h;
    return 0;
}

/* 无外部文件时的确定性棋盘格（320×180），证明"缓冲 → BLK_IMAGE → 布局 → 绘制"整链 */
static int br2_img_synth(br_inst_t *b, int w, int h) {
    if (br_img_alloc(b, w, h) < 0) return -1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            uint8_t *d = b->img_buf + ((uint32_t)y * (uint32_t)w + x) * 3u;
            int on = ((x / 20) ^ (y / 20)) & 1;
            d[0] = (uint8_t)(on ? 0x2a : 0x16);
            d[1] = (uint8_t)(on ? 0x6a : 0x30);
            d[2] = (uint8_t)(on ? 0xc8 : 0x68);
        }
    }
    b->img_w = w; b->img_h = h;
    return 0;
}

static void br2_img_page(br_inst_t *b, block_id vp) {
    char lb[128];
    int dec = (br2_img_png(b, "/samples/demo.png") == 0);
    if (!dec && br2_img_synth(b, 320, 180) < 0) return;

    xcopy(lb, sizeof(lb), dec ? trs("PNG decoded -> 320x180 RGB",
                                    "PNG 已解码 -> 320x180 RGB")
                              : trs("no /samples/demo.png -> synth 320x180",
                                    "无 /samples/demo.png -> 合成 320x180"));
    blk_spec ln = br_panel(LAYER_WORK, BR2_LINE_W, 16, 0);
    b_text(vp, &ln, pool_put(b, lb, xlen(lb)));
    b->blocks++;

    /* 等比放大到 600 宽（校验：dh = h*600/w = 338，仍在 640 卡片宽内） */
    int dw = BR2_IMG_W, dh = b->img_h * BR2_IMG_W / (b->img_w ? b->img_w : 1);
    dh = (dh + 7) & ~7;                  /* 8pt 网格：338 -> 344（与原型同数） */
    blk_spec im = br_panel(LAYER_WORK, dw, dh, 1);
    im.align_cross = XALN_CENTER;
    block_id iid = b_image(vp, &im, b->img_buf, b->img_w, b->img_h);
    if (iid) b->blocks++;
    ser_write("BROWSER:v2 img src="); ser_write(dec ? "png" : "synth");
    ser_write(" w="); br_dec((uint32_t)b->img_w);
    ser_write(" h="); br_dec((uint32_t)b->img_h);
    ser_write(" dw="); br_dec((uint32_t)dw);
    ser_write(" dh="); br_dec((uint32_t)dh); ser_write("\n");

    blk_spec l2 = br_panel(LAYER_WORK, BR2_LINE_W, 16, 0);
    b_text(vp, &l2, pool_put(b, "img above: dw = 600, dh = h*600/w (aspect kept)", 48));
    b->blocks++;
}

/* ---- 错误页：分类 + 一句人话 + Retry（无 HttpResponse 假象，§8） ---- */
static void br2_err_page(br_inst_t *b, block_id vp, int kind) {
    static const char *en_t[5] = { "", "HTTPS not supported", "Page load failed", "Image too large", "Certificate rejected" };
    static const char *zh_t[5] = { "", "不支持 https", "取页失败", "图片过大", "证书校验失败" };
    static const char *en_m[5] = {
        "",
        "This kernel does not verify TLS certificates, so https is blocked on purpose (netstack.c -7).",
        "The page could not be fetched. Check the address and try again.",
        "The image exceeds 800x600 and was skipped.",
        "The server certificate was rejected: self-signed, expired, or the hostname does not match."
    };
    static const char *zh_m[5] = {
        "",
        "本内核不校验证书，https 被有意阻断（netstack.c -7）。",
        "取页失败，请检查地址后重试。",
        "图片超过 800x600，已跳过。",
        "服务器证书被拒绝：自签、过期或主机名与 SAN 不符。"
    };
    if (kind < 1 || kind > 4) kind = 2;

    blk_spec card = br_panel(LAYER_WORK, BR2_CARD_W, 96, 1);
    card.pad_l = card.pad_r = card.pad_t = card.pad_b = 8;
    card.gap = 0;
    card.align_cross = XALN_START;
    card.corner_tl = card.corner_tr = card.corner_br = card.corner_bl = 8;
    block_id cd = b_column(vp, &card);
    b->blocks++;

    blk_spec t1 = br_panel(LAYER_WORK, BR2_CARD_W - 18, 16, 0);
    t1.font_bold = 1;
    b_text(cd, &t1, pool_put(b, trs(en_t[kind], zh_t[kind]), (int)xlen(en_t[kind])));
    b->blocks++;

    blk_spec m1 = br_panel(LAYER_WORK, BR2_CARD_W - 18, 16, 0);
    b_text(cd, &m1, pool_put(b, trs(en_m[kind], zh_m[kind]), 60));
    b->blocks++;

    blk_spec rl = br_panel(LAYER_WORK, BR2_TBAR_BTN_W, BR2_TBAR_BTN_H, 1);
    rl.border_w = 1;
    rl.on_click = br2_reload_click;
    rl.usr = b;
    if (b_button(cd, &rl, trs("Retry", "重试"))) b->blocks++;

    blk_spec l3 = br_panel(LAYER_WORK, BR2_LINE_W, 16, 0);
    b_text(vp, &l3, pool_put(b, "err page: kind 1=https 2=fetch 3=img 4=cert", 40));
    b->blocks++;
}

/* ---- 状态行：三态（就绪 / https 阻断 / 出错）+ 右段统计 ---- */
static void br2_status_text(br_inst_t *b, char *left, int lcap,
                            char *right, int rcap) {
    br2_tab_t *t = br2_cur(b);
    left[0] = 0;
    if (b->err_kind == 1)      xcopy(left, lcap, trs("https not supported", "不支持 https"));
    else if (b->err_kind == 4) xcopy(left, lcap, trs("certificate rejected", "证书校验失败"));
    else if (b->error)         xcopy(left, lcap, b->err_msg[0] ? b->err_msg : trs("error", "出错"));
    else                       xcopy(left, lcap, trs("Ready", "就绪"));

    right[0] = 0;
    if (t) {
        xnum(right, rcap, (uint32_t)(t->bytes / 1024));
        xcat(right, rcap, " KB - ");
        xnum(right, rcap, b->elapsed_ms);
        xcat(right, rcap, " ms");
    }
    if (b->error) { xcat(right, rcap, " | err "); xnum(right, rcap, (uint32_t)b->err_kind); }
}

static void br2_window_build(br_inst_t *b) {
    br2_tab_t *t = br2_cur(b);
    block_id rid = gui_root_block()->id;
    if (!t) return;

    b->pool_n = 0;                       /* 整树重建：池同步归零（旧块已随树销毁） */
    br2_clear_tree(b);

    /* ---- 根：736×528，落位 (24,40)，r16 ---- */
    blk_spec root = br_panel(LAYER_WORK, BR2_WIN_W, BR2_WIN_H, 1);
    root.pad_l = BR2_PAD; root.pad_r = BR2_PAD;
    root.pad_t = BR2_PAD; root.pad_b = BR2_PAD;
    root.gap = 0;                        /* 四条带相邻，高度和正好 528 */
    root.focusable = 1;
    root.drag_mode = DRAG_TITLE;
    root.on_click = br_root_click;
    root.usr = b;
    b->root = b_column(rid, &root);
    {
        block *pr = btable_get(b->root);
        if (!pr) return;
        gui_set_pos(pr, b->wx ? b->wx : BR2_WIN_X, b->wy ? b->wy : BR2_WIN_Y);
        pr->st.corner_radius = 16;
        ui_z_front(pr);
    }

    /* ---- 标题条 24（统一标题栏，[-][□][icon7]） ---- */
    {
        blk_spec title = br_panel(LAYER_WORK, BR2_VP_W, BR2_BAND_TITLE, 0);
        title.pad_l = 4;
        gui_tbar_t tb;
        gui_tbar_build(b->root, &title, trs("Browser", "浏览器"),
                       br_click_close, b, 1, &tb);
        b->title_blk = tb.text;
        b->blocks++;
    }

    /* ---- 标签条 24：gap 0，tab i 恒在 pad+i*112，'+' 紧跟最后一个 ---- */
    {
        blk_spec strip = br_panel(LAYER_WORK, BR2_VP_W, BR2_BAND_TABS, 0);
        strip.gap = 0;
        strip.align_cross = XALN_CENTER;
        b->tab_strip = b_row(b->root, &strip);

        for (int i = 0; i < b->n_tabs && i < BR2_TAB_MAX; i++) {
            blk_spec tb = br_panel(LAYER_WORK, BR2_TAB_W, BR2_BAND_TABS, 1);
            tb.border_w = 1;
            tb.align_cross = XALN_CENTER;
            tb.pad_l = 4; tb.pad_r = BR2_TAB_CLOSE_W + 2;   /* 右端留 'x' 命中区 */
            tb.role_bg = (i == b->active) ? ROLE_PANEL : ROLE_BAR;
            tb.focusable = 1;
            tb.on_click = br2_tab_click;
            tb.usr = b;
            b->tab_blk[i] = b_button(b->tab_strip, &tb, b->tab[i].title);
            b->blocks++;
        }
        blk_spec plus = br_panel(LAYER_WORK, 32, BR2_BAND_TABS, 1);
        plus.border_w = 1;
        plus.align_cross = XALN_CENTER;
        plus.role_bg = ROLE_BAR;
        plus.on_click = br2_plus_click;
        plus.usr = b;
        b->tab_plus = b_button(b->tab_strip, &plus, "+");
        b->blocks++;
    }

    /* ---- 工具条 24：Back / Fwd / Reload（56×24）+ 地址栏 ---- */
    {
        blk_spec bar = br_panel(LAYER_WORK, BR2_VP_W, BR2_BAND_TOOL, 0);
        bar.gap = 4;
        bar.align_cross = XALN_CENTER;
        block_id tb = b_row(b->root, &bar);

        static const char *en[3] = { "Back", "Fwd", "Reload" };
        static const char *zh[3] = { "后退", "前进", "刷新" };
        static void (*cb[3])(block_id, int32_t, int32_t) = {
            br2_back_click, br2_fwd_click, br2_reload_click
        };
        for (int i = 0; i < 3; i++) {
            blk_spec btn = br_panel(LAYER_WORK, BR2_TBAR_BTN_W, BR2_TBAR_BTN_H, 1);
            btn.border_w = 1;
            btn.align_cross = XALN_CENTER;
            btn.on_click = cb[i];
            btn.usr = b;
            b->btn2[i] = b_button(tb, &btn, trs(en[i], zh[i]));
            b->blocks++;
        }

        blk_spec addr = br_panel(LAYER_WORK, 0, BR2_TBAR_BTN_H, 1);
        addr.grow = 1;      /* 同上：-1 会被归零，吃满本行剩余宽度 */
        addr.role_bg = ROLE_BG;
        addr.align_cross = XALN_CENTER;
        addr.on_click = br_addr_click;          /* v0 的回调按 br_inst_t 取 addr，直接复用 */
        addr.usr = b;
        addr.render = br_addr_render;
        b->addr_blk = b_rect(tb, &addr);   /* 同上：RECT + grow，文本由 render 自绘 */
        b->blocks++;
    }

    /* ---- 视口 720×416：OVF_SCROLL（滚动条/滚轮全由内核接管） ---- */
    {
        blk_spec vp = br_panel(LAYER_WORK, BR2_VP_W, BR2_VP_H, 0);
        vp.pad_l = 8; vp.pad_r = 8; vp.pad_t = 8; vp.pad_b = 8;
        vp.gap = 0;
        vp.align_cross = XALN_CENTER;
        vp.overflow = OVF_SCROLL;               /* block.h:46-49：裁剪 + 按 scroll_y 平移 */
        vp.scroll_axis = 0;                     /* 0=auto：纵向溢出才出条。
                                                 * 不能写 2：sb.c:36 的 need_y 对 axis==2
                                                 * 恒返回 1 → 条永远在（短页也画满格 thumb）。 */
        vp.scrollbar = 0;                       /* auto：溢出才出条 */
        vp.scroll_y = t->scroll_y;              /* 每标签独立滚动位 */
        b->vp = b_column(b->root, &vp);
        b->content = b->vp;
    }
    br2_view_build(b, b->vp);

    /* ---- 状态行 24：两段（space_between） ---- */
    {
        blk_spec st = br_panel(LAYER_WORK, BR2_VP_W, BR2_BAND_STATUS, 0);
        st.gap = 0;
        st.align_main = ALN_SPACE_BETWEEN;
        st.align_cross = XALN_CENTER;
        block_id row = b_row(b->root, &st);

        char l[BR_STATUS_MAX], r[64];
        br2_status_text(b, l, sizeof(l), r, sizeof(r));

        blk_spec tl = br_panel(LAYER_WORK, 360, 16, 0);
        b_text(row, &tl, pool_put(b, l, xlen(l)));
        blk_spec tr = br_panel(LAYER_WORK, 360, 16, 0);
        tr.font_tabular = 1;
        b_text(row, &tr, pool_put(b, r, xlen(r)));
        b->status_blk = 0;                      /* 两段各自成块，不再单块 */
        b->blocks++;
    }

    /* 滚回顶部时 scroll_y 保持；脏区一次整窗（damage 上限 16 矩形，compose.c:5） */
    {
        block *pr = btable_get(b->root);
        if (pr) gui_mark_dirty(pr->id);
    }
    b->nodes = b->blocks;
    ser_write("BROWSER:v2 build tabs="); br_dec((uint32_t)b->n_tabs);
    ser_write(" active="); br_dec((uint32_t)b->active);
    ser_write(" scroll="); br_dec((uint32_t)(uint16_t)t->scroll_y);
    ser_write("\n");
}

/* ---- 标签操作 ---- */

static int br2_tab_add(br_inst_t *b, const char *url, const char *title, const char *tag) {
    if (b->n_tabs >= BR2_TAB_MAX) return -1;
    br2_tab_t *t = &b->tab[b->n_tabs];
    memset(t, 0, sizeof(*t));
    xcopy(t->url, sizeof(t->url), url ? url : "sample://local");
    xcopy(t->title, sizeof(t->title), title ? title : "Tab");
    t->doc_tag = tag ? tag : "about";
    t->doc_n = br2_doc_rows(t->doc_tag);
    t->scroll_y = 0;
    t->ok = 1;
    t->bytes = 2048 + 60 * t->doc_n;
    t->hist = (char (*)[BR_URL_MAX])kvmalloc(BR_HIST_MAX * BR_URL_MAX, 16);
    if (!t->hist) return -1;
    xcopy(t->hist[0], BR_URL_MAX, t->url);
    t->hist_n = 1;
    t->hist_cur = 0;
    return b->n_tabs++;
}

static void br2_tab_activate(br_inst_t *b, int i) {
    if (i < 0 || i >= b->n_tabs) return;
    b->active = i;
    xcopy(b->addr, sizeof(b->addr), b->tab[i].url);
    b->addr_len = (int)xlen(b->addr);
    b->addr_pos = b->addr_len;
    b->addr_focused = 0;
    b->bytes = b->tab[i].bytes;
    b->ok = b->tab[i].ok;
    br2_window_build(b);
}

static void br2_tab_close(br_inst_t *b, int i) {
    if (i < 0 || i >= b->n_tabs) return;
    if (b->n_tabs <= 1) { br_close_inst(b->slot, 1); return; }
    if (b->tab[i].hist) { kvmfree(b->tab[i].hist); b->tab[i].hist = 0; }
    for (int k = i; k < b->n_tabs - 1; k++) b->tab[k] = b->tab[k + 1];
    memset(&b->tab[b->n_tabs - 1], 0, sizeof(br2_tab_t));
    b->n_tabs--;
    if (b->active >= b->n_tabs) b->active = b->n_tabs - 1;
    if (b->active > i) b->active--;
    br2_tab_activate(b, b->active);
    ser_write("BROWSER:v2 close tab="); br_dec((uint32_t)i);
    ser_write(" left="); br_dec((uint32_t)b->n_tabs); ser_write("\n");
}

static void br2_nav(br_inst_t *b, const char *url, int push) {
    br2_tab_t *t = br2_cur(b);
    if (!t || !url) return;
    xcopy(t->url, sizeof(t->url), url);
    if (push && t->hist) {
        if (t->hist_cur < t->hist_n - 1) t->hist_n = t->hist_cur + 1;   /* 截断前进分支 */
        if (t->hist_n >= BR_HIST_MAX) {                                  /* 满则丢最旧 */
            for (int k = 1; k < BR_HIST_MAX; k++) xcopy(t->hist[k - 1], BR_URL_MAX, t->hist[k]);
            t->hist_n = BR_HIST_MAX - 1;
        }
        xcopy(t->hist[t->hist_n], BR_URL_MAX, url);
        t->hist_n++;
        t->hist_cur = t->hist_n - 1;
    }

    /* 页型判定：v2 不取网络页（BR2_ENABLE=0）；https 由 v0 的 br_fetch 走
     * TLS 通道处理（tls_https_get 校验证书链/根锚点/有效期/SAN）。 */
    b->error = 0; b->err_kind = 0; b->err_msg[0] = 0;
    /* v2 页型只决定内嵌样例文档；https 真实取页由 v0 的 br_fetch 走 TLS
     * 通道（tls_https_get 校验链/根锚点/有效期/SAN，失败给证书错误页）。 */
    t->ok = 1;
    if      (br2_has(url, "docs"))  t->doc_tag = "docs";
    else if (br2_has(url, "long"))  t->doc_tag = "long";
    else if (br2_has(url, "png"))   t->doc_tag = "png";
    else if (br2_has(url, "page"))  t->doc_tag = "page";
    else if (br2_has(url, "about")) t->doc_tag = "about";
    else if (br2_has(url, "err"))   { t->doc_tag = "err"; b->error = 1; b->err_kind = 2; }
    else                            t->doc_tag = "home";
    t->doc_n = br2_doc_rows(t->doc_tag);
    t->bytes = 2048 + 60 * t->doc_n;
    t->scroll_y = 0;                          /* 新页回顶（每标签独立） */
    b->bytes = t->bytes;
    b->ok = t->ok;
    b->status_code = b->error ? 0 : 200;
    xcopy(b->url, sizeof(b->url), url);
    xcopy(b->addr, sizeof(b->addr), url);
    b->addr_len = (int)xlen(b->addr);
    b->addr_pos = b->addr_len;
    b->addr_focused = 0;
    /* 浏览记录流水：错误标记页不入环（与 v0 路径口径一致）。 */
    if (!b->error) br_hist2_push(b, url);
    br2_window_build(b);
}

/* ---- 命中回调 ---- */

static void br2_link_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b) return;
    for (int i = 0; i < b->lk_n; i++) {
        if (b->lk[i].blk == id) {
            ser_write("BROWSER:v2 link -> "); ser_write(b->lk[i].href); ser_write("\n");
            br2_nav(b, b->lk[i].href, 1);
            return;
        }
    }
}

static void br2_tab_click(block_id id, int32_t lx, int32_t ly) {
    (void)ly;
    block *bl = btable_get(id);
    if (!bl) return;
    br_inst_t *b = (br_inst_t *)bl->usr;
    if (!b) return;
    int idx = -1;
    for (int i = 0; i < b->n_tabs; i++) if (b->tab_blk[i] == id) idx = i;
    if (idx < 0) return;
    if (lx >= bl->w - BR2_TAB_CLOSE_W) { br2_tab_close(b, idx); return; }
    br2_tab_activate(b, idx);
}

static void br2_plus_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    if (!bl) return;
    br_inst_t *b = (br_inst_t *)bl->usr;
    if (!b) return;
    if (br2_tab_add(b, "sample://about", trs("New", "新"), "about") < 0) {
        ser_write("BROWSER:v2 tab limit\n");
        return;
    }
    br2_tab_activate(b, b->n_tabs - 1);
}

static void br2_back_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    br2_tab_t *t = b ? br2_cur(b) : 0;
    if (!t || !t->hist) return;
    if (t->hist_cur > 0) { t->hist_cur--; br2_nav(b, t->hist[t->hist_cur], 0); }
}

static void br2_fwd_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    br2_tab_t *t = b ? br2_cur(b) : 0;
    if (!t || !t->hist) return;
    if (t->hist_cur < t->hist_n - 1) { t->hist_cur++; br2_nav(b, t->hist[t->hist_cur], 0); }
}

static void br2_reload_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    br2_tab_t *t = b ? br2_cur(b) : 0;
    if (!t) return;
    br2_nav(b, t->url, 0);
}

/* v2 入口：给一个刚分配好的实例建 v2 窗口 */
static void br2_open_into(br_inst_t *b, const char *url, int push) {
    (void)push;
    b->n_tabs = 0;
    b->active = 0;
    b->wx = BR2_WIN_X;
    b->wy = BR2_WIN_Y;
    b->error = 0;
    if (br2_tab_add(b, url && *url ? url : "sample://home", trs("Home", "首页"), "home") < 0) return;
    xcopy(b->addr, sizeof(b->addr), b->tab[0].url);
    b->addr_len = (int)xlen(b->addr);
    b->addr_pos = b->addr_len;
    br2_nav(b, b->tab[0].url, 0);
}

/* 离线样本页（探针用，不起网络）。 */
static const char sample_a[] =
    "<html><body>"
    "<h1>CatOS Browser</h1>"
    "<p>v0 offline sample page rendered from an embedded document.</p>"
    "<ul><li>text block</li><li>link <a href=\"http://example/\">example</a></li></ul>"
    "<p>Second paragraph with <b>bold</b> words and a <a href=\"#\">anchor</a>.</p>"
    "<img src=\"/samples/desktop.bmp\">"
    "</body></html>";

static const char sample_b[] =
    "<html><body>"
    "<h1>CatOS Browser - Page 2</h1>"
    "<p>Second offline document for history back/forward isolation.</p>"
    "<ul><li>history entry B</li></ul>"
    "</body></html>";

/* 中文内置示例页：lang zh 时与英文页同构，只换用户可见正文。
 * 地址栏/URL/命令名保持英文；远程网页正文不在此列。 */
static const char sample_a_zh[] =
    "<html><body>"
    "<h1>CatOS 浏览器</h1>"
    "<p>v0 离线示例页，由内嵌文档渲染。</p>"
    "<ul><li>文本块</li><li>链接 <a href=\"http://example/\">示例</a></li></ul>"
    "<p>第二段含<b>粗体</b>与<a href=\"#\">锚点</a>。</p>"
    "<img src=\"/samples/desktop.bmp\">"
    "</body></html>";

static const char sample_b_zh[] =
    "<html><body>"
    "<h1>CatOS 浏览器 - 第 2 页</h1>"
    "<p>第二份离线文档，用于历史前进/后退隔离。</p>"
    "<ul><li>历史记录 B</li></ul>"
    "</body></html>";

static int br_is_sample_url(const char *u) {
    return u && u[0] == 's' && u[1] == 'a' && u[2] == 'm' && u[3] == 'p' &&
           u[4] == 'l' && u[5] == 'e' && u[6] == ':';
}

/* 精确串比较（kstring 未导出 strcmp；浏览器层自用）。 */
static int br_url_is(const char *u, const char *tag) {
    if (!u) return 0;
    while (*tag) { if (*u != *tag) return 0; u++; tag++; }
    return *u == 0;
}

/* ---- browser-gap-1211：rAF 演示页 ---------------------------------------- */

/* 计数器文本写入持久缓冲："frame 0012"（4 位零填充，便于截图/串口比对）。 */
static void br_anim_set_counter(br_inst_t *b, uint32_t frame_no) {
    char *p = b->counter_buf;
    static const char dig[] = "0123456789";
    p[0] = 'f'; p[1] = 'r'; p[2] = 'a'; p[3] = 'm'; p[4] = 'e'; p[5] = ' ';
    uint32_t v = frame_no;
    for (int i = 9; i >= 6; i--) { p[i] = dig[v % 10]; v /= 10; }
    p[10] = 0;
}

/* 帧回调：translate 三角波往返（dx 0..80px）+ scale 宽高脉冲（48..79 / 40..71）。
 * 几何直接写回块 x/y/w/h，命中测试（input.c inside）随同一几何，不存在看得见点不到。 */
static void br_anim_frame_cb(void *usr, uint32_t frame_no, uint32_t dt_ms) {
    (void)dt_ms;
    br_inst_t *b = (br_inst_t *)usr;
    if (!b || !b->in_use || !b->anim_demo) return;
    block *ab = btable_get(b->anim_blk);
    if (!ab) return;

    b->anim_phase++;
    uint32_t cycle = b->anim_phase % 64;
    int tri = cycle < 32 ? (int)cycle : 64 - (int)cycle;   /* 0..31..0 */
    int dx  = tri * 80 / 32;                                /* 0..80 px 位移 */
    int scl = tri;                                          /* 0..31 脉冲量 */

    /* 旧矩形先并入损伤区，防位移/缩放后旧位置留残影。 */
    int ox = ab->x, oy = ab->y, ow = ab->w, oh = ab->h;
    ab->x = ab->parent->x + ab->parent->pad_l + dx;
    ab->y = ab->parent->y + 24;
    ab->w = 48 + scl;
    ab->h = 40 + scl;
    gui_mark_dirty(ab->id);
    gui_mark_dirty_union(0, ox, oy, ow, oh);

    block *cb = btable_get(b->counter_blk);
    if (cb) {
        br_anim_set_counter(b, frame_no);
        cb->text = b->counter_buf;
        gui_mark_dirty(cb->id);
    }
}

/* 构建演示页：标题 + 位移/缩放方块 + 帧计数器；注册合成帧回调。 */
static void br_build_anim_demo(br_inst_t *b) {
    b->anim_demo = 1;
    b->anim_phase = 0;
    b->cb_slot = -1;

    blk_spec title = br_panel(LAYER_WORK, -1, -1, 0);
    title.role_fg = ROLE_ACCENT;
    b_text(b->content, &title, trs("rAF demo: translate + scale", "rAF 演示：位移 + 缩放"));
    b->blocks++;

    blk_spec box = br_panel(LAYER_WORK, 48, 40, 1);
    box.role_bg = ROLE_PANEL;
    box.role_accent = ROLE_ACCENT;
    b->anim_blk = b_rect(b->content, &box);
    b->blocks++;

    blk_spec cnt = br_panel(LAYER_WORK, -1, -1, 0);
    cnt.font_tabular = 1;
    br_anim_set_counter(b, 0);
    b->counter_blk = b_text(b->content, &cnt, b->counter_buf);
    b->blocks++;

    b->cb_slot = gui_frame_cb_add(br_anim_frame_cb, b);
}

/* 错误页：文字说明 + 返回入口（有历史走 Back，否则 Reload）。 */
static void br_build_error_page(br_inst_t *b) {
    br_add_text_block(b, trs("Navigation failed", "导航失败"), 1, 0);
    br_add_text_block(b, b->err_msg, 1, 0);
    br_add_text_block(b, b->url, 1, 0);
    blk_spec row = br_panel(LAYER_WORK, -1, 20, 0);
    block_id brow = b_row(b->content, &row);
    blk_spec back = br_panel(LAYER_WORK, 72, 18, 1);
    back.usr = b;
    if (b->hist_cur > 0) {
        back.on_click = br_click_back;
        b_button(brow, &back, trs("Back", "后退"));
    } else {
        back.on_click = br_click_refresh;
        b_button(brow, &back, trs("Reload", "重载"));
    }
    b->blocks++;
}

static void br_navigate(br_inst_t *b, const char *url, int push_hist) {
    xcopy(b->url, sizeof(b->url), url && *url ? url : "http://example.com/");
    xcopy(b->addr, sizeof(b->addr), b->url);
    b->addr_len = xlen(b->addr); b->addr_pos = b->addr_len;
    b->addr_focused = 0;
    b->error = 0;
    if (push_hist) br_hist_push(b, b->url);

    br_close_subtree(b);
    br_build_ui(b);

    int rc;
    if (br_url_is(b->url, "sample://anim")) {
        /* rAF 演示页：不起网络，直接挂帧驱动块树。 */
        br_build_anim_demo(b);
        b->ok = 1; b->bytes = 0; b->status_code = 0; b->elapsed_ms = 0; rc = 0;
    } else if (br_is_sample_url(b->url)) {
        /* 内嵌样本页：不起网络。 */
        if (br_alloc_html(b) < 0) { br_build_error_page(b); xcopy(b->err_msg, sizeof(b->err_msg), trs("out of memory", "内存不足")); br_compose_status(b); return; }
        const char *doc;
        int page2 = (xlen(b->url) > 13 && b->url[13] == '2');
        if (lang_get() == LANG_ZH)
            doc = page2 ? sample_b_zh : sample_a_zh;
        else
            doc = page2 ? sample_b : sample_a;
        int len = xlen(doc);
        for (int i = 0; i < len && i < BR_HTML_CAP - 1; i++) b->html[i] = (uint8_t)doc[i];
        b->bytes = len; b->status_code = 0; b->elapsed_ms = 0; b->ok = 1;
        rc = 0;
        br_parse_html(b, b->html, b->bytes);
    } else if (br_md_ext_is(b->url) && br_md_load(b, b->url) == 0) {
        /* 本地 Markdown 文档：读 FS → 行级 Markdown 渲染器。 */
        rc = 0;
        br_md_parse(b, b->html, b->bytes);
    } else {
        rc = br_fetch(b, b->url);
        if (rc == 0) br_parse_html(b, b->html, b->bytes);
    }

    if (rc != 0) {
        b->error = 1;
        br_build_error_page(b);
    }
    br_compose_status(b);

    /* 访问流水：仅成功加载的页面入环（错误页不入历史记录）。 */
    if (rc == 0) br_hist2_push(b, b->url);

    ser_write("BROWSER:nav idx="); br_dec((uint32_t)b->slot);
    ser_write(" url="); ser_write(b->url); ser_write("\n");
    ser_write("BROWSER:hist idx="); br_dec((uint32_t)b->slot);
    ser_write(" len="); br_dec((uint32_t)b->hist_n); ser_write("\n");

    if (rc == 0) {
        ser_write("GUI:br bytes="); br_dec((uint32_t)b->bytes);
        ser_write(" nodes="); br_dec((uint32_t)b->nodes);
        ser_write(" blocks="); br_dec((uint32_t)b->blocks);
        ser_write(" ms="); br_dec(b->elapsed_ms);
        ser_write(" status="); br_dec((uint32_t)b->status_code);
        ser_write(" active=1 result=1\n");
    } else {
        /* 未通路（网络/https）不发 GUI:br 验收记录：门禁按 SKIP 归类，
         * 原因落状态条，避免把未完成通路误判成像素/解析失败。 */
        ser_write("br: fetch rc="); br_dec((uint32_t)(-rc));
        ser_write(" status="); br_dec((uint32_t)b->status_code);
        ser_write("\n");
    }

    layout_run();
    /* 置前统一由 gui_focus_set（register 后调用）完成，此处不再二次 raise。 */
}

static void br_focus(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b) return;
    int prev = br_reg_slot();
    if (br_inst_id[slot]) gui_focus_set(br_inst_id[slot]);   /* 唯一焦点入口：切钩子+置前+补脏 */
    if (prev >= 0) {
        br_inst_t *pb = br_slot_inst(prev);
        if (pb) {
            pb->addr_focused = 0;
            block *ab = btable_get(pb->addr_blk);
            /* 旧实例失焦光标翻转：整块重绘（文本未变）。 */
            if (ab) gui_mark_dirty(ab->id);
        }
    }
    block *nb = btable_get(b->addr_blk);
    /* 新实例聚焦光标翻转：整块重绘（文本未变）。 */
    if (nb) gui_mark_dirty(nb->id);
    ser_write("BROWSER:focus idx="); br_dec((uint32_t)slot); ser_write("\n");
    ser_write("FOCUS:kind=browser idx="); br_dec((uint32_t)slot); ser_write("\n");
}

/* 标题条关闭钮（P1-1）：与 term/notepad/settings/filemgr/images 同款方形 × */
static void br_click_close(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b || !b->in_use) return;
    br_close_inst(b->slot, 1);
}

static void br_click_back(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b || !b->in_use) return;
    br_focus(b->slot);
    if (b->hist_cur > 0) { b->hist_cur--; br_navigate(b, b->hist[b->hist_cur], 0); }
}
static void br_click_fwd(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b || !b->in_use) return;
    br_focus(b->slot);
    if (b->hist_cur < b->hist_n - 1) { b->hist_cur++; br_navigate(b, b->hist[b->hist_cur], 0); }
}
static void br_click_refresh(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b || !b->in_use) return;
    br_focus(b->slot);
    br_navigate(b, b->url, 0);
}
static void br_click_stop(block_id id, int32_t lx, int32_t ly) {
    (void)id; (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    /* v0：单条阻塞请求，无异步中止；停止位仅记录状态。 */
    if (b) br_set_status(b, trs("stop: v0 single request", "停止：v0 单请求"));
}

static void br_addr_click(block_id id, int32_t lx, int32_t ly) {
    (void)lx; (void)ly;
    block *bl = btable_get(id);
    br_inst_t *b = bl ? (br_inst_t *)bl->usr : 0;
    if (!b || !b->in_use) return;
    br_focus(b->slot);
    /* 地址栏聚焦：本实例接管编辑；其余实例地址栏失焦。 */
    for (int i = 0; i < BR_MAX; i++) {
        br_inst_t *o = pool[i];
        if (o && o->in_use) {
            o->addr_focused = (o == b);
            block *ob = btable_get(o->addr_blk);
            /* 各实例聚焦光标翻转：整块重绘（文本未变）。 */
            if (ob) gui_mark_dirty(ob->id);
        }
    }
    br_addr_clear(b);
}

/* ---- 实例生命周期 --------------------------------------------------------- */

static br_inst_t *br_inst_alloc(int slot) {
    br_inst_t *b = kvmalloc(sizeof(br_inst_t), 16);
    if (!b) return 0;
    memset(b, 0, sizeof(*b));
    b->phys = kvmalloc(BR_MAX_PAGES * 4, 16);
    b->img_phys = kvmalloc(BR_IMG_MAX_PAGES * 4, 16);
    b->pool = kvmalloc(BR2_ENABLE ? BR2_POOL : BR_POOL, 16);
    b->hist = kvmalloc(BR_HIST_MAX * BR_URL_MAX, 16);
    b->bm   = kvmalloc(BR_BM_MAX * BR_URL_MAX, 16);
    b->hist2 = kvmalloc(BR_HIST2_MAX * BR_URL_MAX, 16);
    if (!b->phys || !b->img_phys || !b->pool || !b->hist || !b->bm || !b->hist2) {
        kvmfree(b->phys); kvmfree(b->img_phys); kvmfree(b->pool);
        kvmfree(b->hist); kvmfree(b->bm); kvmfree(b->hist2);
        kvmfree(b);
        return 0;
    }
    b->in_use = 1;
    b->slot = slot;
    return b;
}

static void br_close_inst(int slot, int report) {
    if (slot < 0 || slot >= BR_MAX) return;
    br_inst_t *b = pool[slot];
    if (!b || !b->in_use) return;
    int rx = 0, ry = 0, rw = 0, rh = 0;
    block *pr = btable_get(b->root);
    if (pr) { rx = pr->x; ry = pr->y; rw = pr->w; rh = pr->h; }
    uint32_t iid = br_inst_id[slot];
    br_close_subtree(b);
    br_free_html(b);
    for (int t = 0; t < BR2_TAB_MAX; t++) {          /* v2：3 个标签各自的历史栈 */
        if (b->tab[t].hist) { kvmfree(b->tab[t].hist); b->tab[t].hist = 0; }
    }
    kvmfree(b->phys); kvmfree(b->img_phys); kvmfree(b->pool); kvmfree(b->hist);
    kvmfree(b->bm); kvmfree(b->hist2);
    b->phys = 0; b->img_phys = 0; b->pool = 0; b->hist = 0;
    b->bm = 0; b->hist2 = 0;
    b->in_use = 0;
    kvmfree(b);
    pool[slot] = 0;
    br_inst_id[slot] = 0;
    if (iid) inst_unregister(iid);
    if (report) { ser_write("BROWSER:close idx="); br_dec((uint32_t)slot); ser_write("\n"); }
    /* 关闭移交：不用同类补位，交给 z 最靠前的在跑实例（跨 kind） */
    gui_focus_set(inst_focus_topmost());
    gui_mark_dirty_union(0, rx, ry, rw, rh);
}

/* ---- 对外接口 ------------------------------------------------------------ */

void gui_browser_close(void) {
    for (int i = BR_MAX - 1; i >= 0; i--) br_close_inst(i, 0);
}

/* 地址栏聚焦即全选旧 URL：首次键入为替换，而非追加到旧串尾部。 */
static void br_addr_clear(br_inst_t *b) {
    b->addr[0] = 0;
    b->addr_len = 0;
    b->addr_pos = 0;
}

static void br_addr_insert(br_inst_t *b, char c) {
    if (b->addr_len >= BR_URL_MAX - 1) return;
    for (int i = b->addr_len; i > b->addr_pos; i--) b->addr[i] = b->addr[i - 1];
    b->addr[b->addr_pos++] = c;
    b->addr_len++;
    b->addr[b->addr_len] = 0;
}

static void br_addr_backspace(br_inst_t *b) {
    if (b->addr_pos <= 0) return;
    for (int i = b->addr_pos - 1; i < b->addr_len - 1; i++) b->addr[i] = b->addr[i + 1];
    b->addr_len--; b->addr_pos--;
    b->addr[b->addr_len] = 0;
}

static void br_submit(br_inst_t *b) {
    if (br_md_ext_is(b->addr)) {
        /* 本地 Markdown 路径：不补 http:// 前缀，原样交给导航。 */
        if (BR2_ENABLE) br2_nav(b, b->addr, 1);
        else            br_navigate(b, b->addr, 1);
        return;
    }
    char norm[BR_URL_MAX];
    br_normalize(norm, sizeof(norm), b->addr);
    if (norm[0] == 0) {
        /* 空输入：不导航，回到当前页；地址栏回填当前 URL。 */
        xcopy(b->addr, sizeof(b->addr), b->url);
        b->addr_len = xlen(b->addr); b->addr_pos = b->addr_len;
        block *ab = btable_get(b->addr_blk);
        /* 文本变更：地址栏块宽随文本收紧，旧尾落在块外；标固定工具栏行
         * （地址栏父容器，BR_VP_W×22）整行重绘，底色补齐旧尾。 */
        if (ab && ab->parent) gui_mark_dirty(ab->parent->id);
        return;
    }
    if (BR2_ENABLE) br2_nav(b, norm, 1);      /* v2：整树重建，别把 v2 树换成 v0 树 */
    else            br_navigate(b, norm, 1);
}

/* 回车 / 空格：把焦点落到的可点击控件（按钮 / 链接 / 列出行）按一次。
 * 平台级尚无通用键盘激活（焦点切换走 gui_tab_step，激活只在鼠标路径），
 * 浏览器层最小闭环：沿父链找最近 on_click 回调触发。 */
static void br_key_activate_focused(br_inst_t *b) {
    (void)b;
    block *bl = btable_get(gui_focus_id());
    while (bl && !bl->on_click) bl = bl->parent;
    if (bl && bl->on_click) bl->on_click(bl->id, 0, 0);
}

static int br_key(int code, void *ud) {
    br_inst_t *b = (br_inst_t *)ud;
    if (!b || !b->in_use) return 0;

    /* Esc：列出面板优先关闭；否则关闭整窗（既有口径）。 */
    if (code == 27) {
        if (b->list_mode) { br_list_close(b); br_navigate(b, b->url, 0); return 1; }
        br_close_inst(b->slot, 1); return 1;
    }

    /* 非地址编辑态：B/H 开关书签 / 历史列出面板；回车/空格激活焦点控件。 */
    if (!b->addr_focused) {
        if (code == 'b' || code == 'B') { br_list_open(b, 1); return 1; }
        if (code == 'h' || code == 'H') { br_list_open(b, 2); return 1; }
        if (code == 10 || code == 32) { br_key_activate_focused(b); return 1; }
        return 0;
    }

    switch (code) {
    case 10:  br_submit(b); break;
    case 8:   br_addr_backspace(b); break;
    case KB_LEFT:  if (b->addr_pos > 0) b->addr_pos--; break;
    case KB_RIGHT: if (b->addr_pos < b->addr_len) b->addr_pos++; break;
    case KB_HOME:  b->addr_pos = 0; break;
    case KB_END:   b->addr_pos = b->addr_len; break;
    default:
        if (code >= 0x20 && code <= 0x7E) br_addr_insert(b, (char)code);
        else return 0;
    }
    block *ab = btable_get(b->addr_blk);
    /* 文本/光标变更：标固定工具栏行（父容器）整行重绘，防旧长文本尾部残留。 */
    if (ab && ab->parent) gui_mark_dirty(ab->parent->id);
    return 1;
}

static void br_open_instance(const char *url, int push_hist) {
    int slot = -1;
    for (int i = 0; i < BR_MAX; i++)
        if (!pool[i]) { slot = i; break; }
    if (slot < 0) { int sl = br_reg_slot(); if (sl >= 0) br_focus(sl); return; }  /* 到上限：聚焦现有实例，不崩 */

    br_inst_t *b = br_inst_alloc(slot);
    if (!b) return;
    pool[slot] = b;

    if (BR2_ENABLE) br2_open_into(b, url, push_hist);   /* v2：标签条 + 视口滚动 */
    else            br_navigate(b, url, push_hist);     /* v0：一字不改 */
    /* 标题：任务栏投影直接用此串（"Browser 1"/"Browser 2"）。 */
    {
        char *d = br_title[slot]; int k = 0;
        const char *src = "Browser ";
        while (*src && k < 22) d[k++] = *src++;
        d[k++] = (char)('1' + slot);
        d[k] = 0;
    }
    br_inst_id[slot] = inst_register(INST_KIND_BR, b->root, br_title[slot], b, 0);
    if (br_inst_id[slot]) gui_focus_set(br_inst_id[slot]);
    ser_write("BROWSER:open idx="); br_dec((uint32_t)slot); ser_write("\n");
}

void gui_browser_open(const char *url) {
    if (!url || !*url) { br_open_instance("sample://local", 1); return; }
    if (br_url_is(url, "sample://anim")) { br_open_instance(url, 1); return; }
    if (br_is_sample_url(url)) { gui_browser_probe_sample(); return; }
    br_open_instance(url, 1);
}

/* 离线样本（探针用，不起网络）：解析内嵌 HTML，验证 tokenizer → 块树链路。 */
void gui_browser_probe_sample(void) {
    gui_browser_close();
    br_open_instance("sample://local", 1);
}

/* B12: 语言切换同步——重写标题缓冲（任务栏投影走此串）、标题栏/四按钮文案，
 * 复用 br_compose_status() 按当前页上下文重刷状态行；URL/正文/历史保留。 */
void br_lang_sync(void) {
    for (int s = 0; s < BR_MAX; s++) {
        br_inst_t *b = pool[s];
        if (!b || !b->in_use) continue;
        char *d = br_title[s]; int k = 0;
        const char *src = trs("Browser ", "浏览器 ");
        while (*src && k < 22) d[k++] = *src++;
        d[k++] = (char)('1' + s); d[k] = 0;
        block *tb = btable_get(b->title_blk);
        if (tb) { tb->text = trs("Browser", "浏览器"); gui_mark_dirty(tb->id); }
        static const char *en[4] = { "Back", "Fwd", "Refresh", "Stop" };
        static const char *zh[4] = { "后退", "前进", "刷新", "停止" };
        for (int i = 0; i < 4; i++) {
            block *bb = btable_get(b->btn[i]);
            if (bb) { bb->text = trs(en[i], zh[i]); gui_mark_dirty(bb->id); }
        }
        br_compose_status(b);
    }
}

/* ---- 探针 / 任务栏查询口径（内部，不进 CE ABI） --------------------------- */

int         gui_browser_active(void) { return br_cur_inst() ? 1 : 0; }
int         gui_browser_ok(void)     { br_inst_t *b = br_cur_inst(); return b ? b->ok : 0; }
int         gui_browser_bytes(void)  { br_inst_t *b = br_cur_inst(); return b ? b->bytes : 0; }
int         gui_browser_nodes(void)  { br_inst_t *b = br_cur_inst(); return b ? b->nodes : 0; }
int         gui_browser_blocks(void)  { br_inst_t *b = br_cur_inst(); return b ? b->blocks : 0; }

void gui_br_focus(int slot) { br_focus(slot); }
int  (*gui_br_key_fn(void))(int code, void *ud) { return br_key; }

int gui_br_count(void) {
    int n = 0;
    for (int i = 0; i < BR_MAX; i++) if (pool[i] && pool[i]->in_use) n++;
    return n;
}

int gui_br_active_idx(void) { return br_reg_slot(); }
uint32_t gui_br_inst_id(int slot) { return (slot >= 0 && slot < BR_MAX) ? br_inst_id[slot] : 0; }

void *gui_br_focus_ud(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? (void *)b : 0;
}

block_id gui_br_root(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->root : 0;
}

const char *gui_br_url(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->url : "";
}

int gui_br_hist_len(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->hist_n : 0;
}

/* ---- 书签探针（内存有界，不进 CE ABI） ---------------------------------- */

int gui_br_bm_count(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->bm_n : 0;
}
int gui_br_bm_add(int slot, const char *url) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? br_bm_add(b, url) : 0;
}
int gui_br_bm_del(int slot, const char *url) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? br_bm_del_url(b, url) : 0;
}
const char *gui_br_bm_get(int slot, int i) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b || i < 0 || i >= b->bm_n) return "";
    return b->bm[i];
}

/* ---- 浏览记录环表探针（i=0 最新） --------------------------------------- */

int gui_br_hist2_count(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->hist2_n : 0;
}
const char *gui_br_hist2_get(int slot, int i) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? br_hist2_get(b, i) : "";
}

/* 列出面板模式探针：0=页面, 1=书签, 2=历史。 */
int gui_br_list_mode(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->list_mode : 0;
}
void gui_br_list_open(int slot, int mode) {
    br_inst_t *b = br_slot_inst(slot);
    if (b) br_list_open(b, mode);
}

const char *gui_br_addr(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->addr : "";
}

block_id gui_br_addr_blk(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    return b ? b->addr_blk : 0;
}

void gui_br_type(int slot, const char *s) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b || !s) return;
    br_focus(slot);
    b->addr_focused = 1;
    br_addr_clear(b);
    while (*s) { br_addr_insert(b, *s); s++; }
    block *ab = btable_get(b->addr_blk);
    /* 文本变更（探针键入）：标固定工具栏行（父容器）整行重绘，防旧尾残留。 */
    if (ab && ab->parent) gui_mark_dirty(ab->parent->id);
}

void gui_br_submit(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b) return;
    br_focus(slot);
    b->addr_focused = 1;
    br_submit(b);
}

/* 探针用：直接开一个离线样本实例（不走 close-all，保证多实例取证独立）。 */
void gui_br_open_sample(const char *url) {
    br_open_instance(url && *url ? url : "sample://local", 1);
}

/* rAF 演示页探针：关旧实例后开 sample://anim。 */
void gui_browser_probe_anim(void) {
    gui_browser_close();
    br_open_instance("sample://anim", 1);
}

/* 演示页探针导出：帧回调 frames/drops + 方块几何 + 计数文本。槽位越界/非演示页归零。 */
void gui_browser_anim_stats(int slot, uint32_t *frames, uint32_t *drops,
                            int *ax, int *ay, int *aw, int *ah, const char **counter) {
    if (frames) *frames = 0;
    if (drops)  *drops = 0;
    if (ax) *ax = 0; if (ay) *ay = 0; if (aw) *aw = 0; if (ah) *ah = 0;
    if (counter) *counter = "";
    br_inst_t *b = br_slot_inst(slot);
    if (!b || !b->anim_demo) return;
    block *ab = btable_get(b->anim_blk);
    if (ab) {
        if (ax) *ax = ab->x; if (ay) *ay = ab->y;
        if (aw) *aw = ab->w; if (ah) *ah = ab->h;
    }
    if (counter) *counter = b->counter_buf;
    gui_frame_cb_stats(b->cb_slot, frames, drops);
}

void gui_br_back(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b) return;
    br_focus(slot);
    if (b->hist_cur > 0) { b->hist_cur--; br_navigate(b, b->hist[b->hist_cur], 0); }
}

void gui_br_fwd(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b) return;
    br_focus(slot);
    if (b->hist_cur < b->hist_n - 1) { b->hist_cur++; br_navigate(b, b->hist[b->hist_cur], 0); }
}

void gui_br_reload(int slot) {
    br_inst_t *b = br_slot_inst(slot);
    if (!b) return;
    br_focus(slot);
    br_navigate(b, b->url, 0);
}
