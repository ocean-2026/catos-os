/*
 * cua.c -- 命令行键鼠注入（CLI CUA）v1。
 *
 * 规格：docs/developer/93-设计规格/gui/cli-cua.md
 *
 * 目标：让 `gui open/click/key/dump/shot/...` 这些命令把键鼠事件从命令行注入到
 * 块桌面的真实输入路径（命中 / 拖拽 / 焦点 / 组件键钩子），并能经 sshd 远程使用。
 *
 * 边界（硬约束，见规格 §0）：
 *   - 几何只读 layout.c 落的 block.x/y/w/h/z，本文件从不写 x/y，也不自己算窗口位置；
 *   - 置脏只走 compose.c 的 gui_mark_dirty / gui_mark_dirty_union；
 *   - 像素只走 gfx24_getpx（与 GUI 画笔同一读回通道），不裸碰 LFB；
 *   - 实例身份只读 registry.c 的 inst_iterate / inst_active，不另存 active 副本；
 *   - 焦点切换只调 gui_focus_set 唯一入口；
 *   - 事件注入复用 input.c 的 gui_inject_*，不另起一套模拟命中。
 *
 * 两条执行路径（规格 §6）：
 *   1) 无桌面：`gui open <名>` 引导进桌面并在本任务里跑服务循环（阻塞到 quit/Esc），
 *      与既有 `gui <应用名>` 同一条阻塞语义，不新起任务；
 *   2) 有桌面：命令进 8 槽环形队，桌面服务循环每拍取一条执行，调用方有界等待。
 *
 * 内存口径：队列 8 条 × 56 B ≈ 448 B，固定小环，不是 .bss 大数组；截图缓冲走
 * kvmalloc 堆，取完即还。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/block.h"
#include "render.h"
#include "gfx24.h"
#include "fs.h"
#include "keyboard.h"
#include "kvheap.h"
#include "lock.h"
#include "task.h"
#include "serial_log.h"
#include "vga.h"
#include "kstring.h"
#include <stdint.h>
#include <stddef.h>

/* ---- 失败码（规格 §5；与 shell 的 $? 同一数字） -------------------------- */
enum {
    CUA_OK = 0,
    CUA_E_USAGE = 1,
    CUA_E_NAME = 2,
    CUA_E_NODESK = 3,
    CUA_E_TIMEOUT = 4,
    CUA_E_FULL = 5,
    CUA_E_OPEN = 6,
    CUA_E_IO = 7,
    CUA_E_NOARG = 8
};

/* ---- 队列 --------------------------------------------------------------- */
#define CUA_QN        8
#define CUA_ARG_MAX   40
#define CUA_WAIT_TICKS 200          /* 100 Hz 节拍 ⇒ ≈2 s 上限 */

enum {
    CUA_V_NONE = 0, CUA_V_OPEN, CUA_V_CLOSE, CUA_V_CLICK, CUA_V_RCLICK,
    CUA_V_MOVE, CUA_V_DRAG, CUA_V_WHEEL, CUA_V_KEY, CUA_V_TYPE,
    CUA_V_DUMP, CUA_V_HIT, CUA_V_SHOT, CUA_V_STATUS, CUA_V_QUIT, CUA_V_HELP
};

typedef struct {
    uint8_t verb;
    int32_t a, b, c, d;
    char    arg[CUA_ARG_MAX];
    char    arg2[CUA_ARG_MAX];
} cua_cmd_t;                       /* 92 B；8 条 ≈ 736 B */

static cua_cmd_t q[CUA_QN];
static int       q_head, q_tail;
static uint32_t  q_sub, q_done;    /* 单调：提交序号 / 完成序号 */
static int       cua_up;           /* 1 = 桌面服务循环在跑 */
static int       cua_last_rc;
static int       cua_shot_n;       /* 截图自增号 */

/* ---- 小工具（本文件私用，不引 libc） ------------------------------------ */

static int c_len(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }
/* 谓词口径：相等返回 1。本文件所有调用点都按谓词用（不是 strcmp 的 0 相等）——
 * v1 首版按 strcmp 语义写，`if (c_eq(w,"open"))` 于是把 open 全判成 close。 */
static int c_eq(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return *a == 0 && *b == 0;
}

/* 串口十进制（无 printf，自己来）。 */
static void c_ser_dec(uint32_t v) {
    char buf[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { buf[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(buf[--n]);
}
static void c_vga_dec(int32_t v) {
    char buf[12]; int n = 0;
    uint32_t u = (uint32_t)v;
    if (v < 0) { vga_write("-"); u = (uint32_t)(-v); }
    if (!u) { vga_write("0"); return; }
    while (u) { buf[n++] = (char)('0' + u % 10u); u /= 10u; }
    while (n) { char c[2]; c[0] = buf[--n]; c[1] = 0; vga_write(c); }
}
static void c_vga_kv(const char *k, int32_t v) { vga_write(k); c_vga_dec(v); }

/* ---- 动词名 / 动词表 ---------------------------------------------------- */

static const char *cua_verb_name(int v) {
    switch (v) {
    case CUA_V_OPEN:   return "open";
    case CUA_V_CLOSE:  return "close";
    case CUA_V_CLICK:  return "click";
    case CUA_V_RCLICK: return "rclick";
    case CUA_V_MOVE:   return "move";
    case CUA_V_DRAG:   return "drag";
    case CUA_V_WHEEL:  return "wheel";
    case CUA_V_KEY:    return "key";
    case CUA_V_TYPE:   return "type";
    case CUA_V_DUMP:   return "dump";
    case CUA_V_HIT:    return "hit";
    case CUA_V_SHOT:   return "shot";
    case CUA_V_STATUS: return "status";
    case CUA_V_QUIT:   return "quit";
    case CUA_V_HELP:   return "help";
    }
    return "?";
}

static int cua_verb_of(const char *w) {
    if (c_eq(w, "open"))   return CUA_V_OPEN;
    if (c_eq(w, "close"))  return CUA_V_CLOSE;
    if (c_eq(w, "click"))  return CUA_V_CLICK;
    if (c_eq(w, "rclick")) return CUA_V_RCLICK;
    if (c_eq(w, "move"))   return CUA_V_MOVE;
    if (c_eq(w, "drag"))   return CUA_V_DRAG;
    if (c_eq(w, "wheel"))  return CUA_V_WHEEL;
    if (c_eq(w, "key"))    return CUA_V_KEY;
    if (c_eq(w, "type"))   return CUA_V_TYPE;
    /* 只认整词 dump/shot：`gui shot-*` 是既有截图探针族，首词是 "shot-xxx" 不命中 */
    if (c_eq(w, "dump"))   return CUA_V_DUMP;
    if (c_eq(w, "hit"))    return CUA_V_HIT;
    if (c_eq(w, "shot"))   return CUA_V_SHOT;
    if (c_eq(w, "status")) return CUA_V_STATUS;
    if (c_eq(w, "quit"))   return CUA_V_QUIT;
    if (c_eq(w, "help") || c_eq(w, "?")) return CUA_V_HELP;
    return CUA_V_NONE;
}

/* shell 侧判据：首词是否注入动词（否则原样交 gui_shell_cmd，旧行为不变）。 */
int cua_is_verb(const char *arg) {
    char w[16]; int n = 0;
    const char *rest;
    if (!arg) return 0;
    while (*arg == ' ') arg++;
    while (arg[n] && arg[n] != ' ' && n < 15) { w[n] = arg[n]; n++; }
    w[n] = 0;
    /* 撞名豁免：drag/hit 既是 CUA 动词，也是 P0 起的探针名（`gui drag` /
     * `gui hit` 无参跑内核自检、结果走串口 GUI: 行）。整行只有一个词时按
     * 探针走，带参数（`gui drag 10 20 30 40`）才按 CUA 注入动词处理。 */
    if (cua_verb_of(w) != CUA_V_NONE) {
        rest = arg + n;
        while (*rest == ' ') rest++;
        if (*rest == 0 && (c_eq(w, "drag") || c_eq(w, "hit"))) return 0;
        return 1;
    }
    return 0;
}

/* ---- 取词 --------------------------------------------------------------- */

/* 从 *p 取一个空格分隔词；返回词长，*p 前进到下一个词首。 */
static int c_next(const char **p, char *out, int cap) {
    const char *s = *p;
    int n = 0;
    while (*s == ' ') s++;
    while (*s && *s != ' ' && n < cap - 1) { out[n++] = *s++; }
    out[n] = 0;
    while (*s == ' ') s++;
    *p = s;
    return n;
}

/* 十进制解析；非法返回 -1。 */
static int32_t c_atoi(const char *s) {
    int32_t v = 0; int neg = 0;
    if (!s || !*s) return -1;
    if (*s == '-') { neg = 1; s++; }
    if (*s < '0' || *s > '9') return -1;
    while (*s >= '0' && *s <= '9') { v = v * 10 + (*s - '0'); s++; }
    return neg ? -v : v;
}

/* ---- 键名 -> 键码（规格 §3） -------------------------------------------- */

static int cua_key_code(const char *t) {
    if (!t || !*t) return -1;
    /* ctrl+<字母> / alt+<字母> */
    if (t[0] == 'c' && t[1] == 't' && t[2] == 'r' && t[3] == 'l' && t[4] == '+') {
        char c = t[5];
        if (c >= 'a' && c <= 'z') return c - 'a' + 1;   /* 0x01..0x1A */
        if (c >= 'A' && c <= 'Z') return c - 'A' + 1;
        return -1;
    }
    if (t[0] == 'a' && t[1] == 'l' && t[2] == 't' && t[3] == '+') {
        char c = t[4];
        if (c >= 'a' && c <= 'z') return 0x4000 | c;
        if (c >= 'A' && c <= 'Z') return 0x4000 | (c - 'A' + 'a');
        return -1;
    }
    if (c_eq(t, "enter") || c_eq(t, "return")) return 10;
    if (c_eq(t, "esc") || c_eq(t, "escape"))   return 27;
    if (c_eq(t, "tab"))        return 9;    /* 注意：不是 KB_TAB(0x110)，它与 KB_F1 同值 */
    if (c_eq(t, "backspace") || c_eq(t, "bs")) return 8;
    if (c_eq(t, "space"))      return 0x20;
    if (c_eq(t, "del") || c_eq(t, "delete")) return KB_DEL;
    if (c_eq(t, "ins") || c_eq(t, "insert")) return KB_INS;
    if (c_eq(t, "home")) return KB_HOME;
    if (c_eq(t, "end"))  return KB_END;
    if (c_eq(t, "pgup")) return KB_PGUP;
    if (c_eq(t, "pgdn")) return KB_PGDN;
    if (c_eq(t, "up"))   return KB_UP;
    if (c_eq(t, "down")) return KB_DOWN;
    if (c_eq(t, "left")) return KB_LEFT;
    if (c_eq(t, "right"))return KB_RIGHT;
    if (t[0] == 'f' && t[1] >= '1' && t[1] <= '9') {
        int n = t[1] - '1';
        if (t[2] == 0)                        return KB_F1 + n;
        if (t[2] == '0' && t[3] == 0 && n == 0) return KB_F10;
        if (t[2] == '1' && t[3] == 0 && n == 0) return KB_F11;
        if (t[2] == '2' && t[3] == 0 && n == 0) return KB_F12;
        return -1;
    }
    if (t[0] >= 0x20 && t[0] <= 0x7E && t[1] == 0) return (unsigned char)t[0];
    return -1;
}

/* ---- registry 只读查询 -------------------------------------------------- */

/* 最近一次登记的实例 id（0 = 无）；用于 open 之后回报 inst=。 */
static uint32_t cua_top_inst(void) {
    inst_rec_t rec[GUI_REG_CAP];
    int n = inst_iterate(rec, GUI_REG_CAP);
    uint32_t best = 0;
    for (int i = 0; i < n; i++)
        if (rec[i].inst_id > best) best = rec[i].inst_id;
    return best;
}

/* 按块 id 反查所属实例：向上走到 registry 里的某个根块。 */
static uint32_t cua_inst_of_block(block_id id) {
    block *b = btable_get(id);
    while (b) {
        uint32_t iid = inst_id_of_root(b->id);
        if (iid) return iid;
        b = b->parent;
    }
    return 0;
}

static const char *cua_kind_name(inst_kind k) {
    if (k > 0 && k < INST_KIND_MAX && k_inst_kinds[k].name) return k_inst_kinds[k].name;
    return "?";
}

/* ---- 开窗 --------------------------------------------------------------- */

/* 名字 -> 开窗。返回 CUA_OK / CUA_E_NAME / CUA_E_OPEN。 */
static int cua_open_name(const char *name, const char *path) {
    const char *p = (path && *path) ? path : 0;
    if (c_eq(name, "term") || c_eq(name, "terminal")) {
        int before = gui_term_count();
        gui_term_open();
        if (gui_term_count() <= before) return CUA_E_OPEN;   /* 到上限或被拒 */
        return CUA_OK;
    }
    if (c_eq(name, "files") || c_eq(name, "filemgr")) { gui_filemgr_open(p); return CUA_OK; }
    if (c_eq(name, "browser") || c_eq(name, "br")) {
        if (p) gui_browser_open(p); else gui_browser_probe_sample();
        return CUA_OK;
    }
    if (c_eq(name, "notepad") || c_eq(name, "np")) { gui_notepad_open(p); return CUA_OK; }
    if (c_eq(name, "image") || c_eq(name, "images")) { gui_images_open(p); return CUA_OK; }
    if (c_eq(name, "settings") || c_eq(name, "set")) { gui_settings_open(); return CUA_OK; }
    if (c_eq(name, "taskmgr") || c_eq(name, "tm")) { gui_taskmgr_open(p); return CUA_OK; }
    if (c_eq(name, "canvas")) { gui_canvas_demo(); return CUA_OK; }
    if (c_eq(name, "calc"))   { gui_calc_open(); return CUA_OK; }
    if (c_eq(name, "preview") || c_eq(name, "ql")) { gui_preview_open(p); return CUA_OK; }
    if (c_eq(name, "instwiz")) { gui_instwiz_open(); return CUA_OK; }
    return CUA_E_NAME;
}

/* v2.96: agent bridge (agentd.c) app.launch 入口：与 CLI `gui open <名>` 同一
 * 张表 / 同一条开窗路径（gui_settings_open 等），开完立刻 layout+frame。 */
int cua_launch_app(const char *name, const char *path) {
    int rc = cua_open_name(name ? name : "", path);
    if (rc == CUA_OK) { layout_run(); gui_frame(); }
    return rc;
}

/* 名字白名单：与 cua_open_name 同一张表，供引导前预判（不做模糊匹配）。 */
static int cua_name_known(const char *n) {
    static const char *tab[] = {
        "term", "terminal", "files", "filemgr", "browser", "br",
        "notepad", "np", "image", "images", "settings", "set",
        "taskmgr", "tm", "canvas", "calc", "preview", "ql", "instwiz"
    };
    for (unsigned i = 0; i < sizeof(tab) / sizeof(tab[0]); i++)
        if (c_eq(n, tab[i])) return 1;
    return 0;
}

/* ---- 截图（整屏 24bpp BMP；像素读回走 gfx24_getpx） ---------------------- */

static int cua_shot_write(const char *path) {
    /* 分辨率取当前活动后端的真实值（-vga vmware 下是 1280x1024 svga，
     * 不是编译期 DISP_W/DISP_H=800x600），读不到才回退常量。 */
    int w = gfx24_info(GFX_INFO_WIDTH);
    int h = gfx24_info(GFX_INFO_HEIGHT);
    if (w <= 0 || w > 4096) w = DISP_W;
    if (h <= 0 || h > 4096) h = DISP_H;
    const int stride = (w * 3 + 3) & ~3;
    uint32_t bytes = (uint32_t)(54 + h * stride);
    uint8_t *out = (uint8_t *)kvmalloc(bytes, 16);
    if (!out) return CUA_E_IO;
    for (uint32_t i = 0; i < bytes; i++) out[i] = 0;

    out[0] = 'B'; out[1] = 'M';
    out[2] = (uint8_t)bytes; out[3] = (uint8_t)(bytes >> 8);
    out[4] = (uint8_t)(bytes >> 16); out[5] = (uint8_t)(bytes >> 24);
    out[10] = 54;                                        /* 数据偏移 */
    out[14] = 40;                                        /* 信息头长 */
    out[18] = (uint8_t)w; out[19] = (uint8_t)(w >> 8);
    out[22] = (uint8_t)h; out[23] = (uint8_t)(h >> 8);
    out[26] = 1;                                         /* planes */
    out[28] = 24;                                        /* bpp */
    {
        uint32_t img = (uint32_t)(h * stride);
        out[34] = (uint8_t)img; out[35] = (uint8_t)(img >> 8);
        out[36] = (uint8_t)(img >> 16); out[37] = (uint8_t)(img >> 24);
    }

    /* 逐行读回：BMP 底行在前；像素序 B,G,R（与 LFB 同序）。 */
    for (int y = 0; y < h; y++) {
        uint8_t *d = out + 54 + (uint32_t)(h - 1 - y) * stride;
        for (int x = 0; x < w; x++) {
            uint32_t rgb = gfx24_getpx(x, y);
            d[x * 3 + 0] = (uint8_t)(rgb & 0xFF);
            d[x * 3 + 1] = (uint8_t)((rgb >> 8) & 0xFF);
            d[x * 3 + 2] = (uint8_t)((rgb >> 16) & 0xFF);
        }
    }

    fs_mkdir("/screenshots");
    int rc = fs_write_text(path, (const char *)out, bytes);
    kvmfree(out);
    return rc == 0 ? CUA_OK : CUA_E_IO;
}

/* ---- 回包缓冲 -----------------------------------------------------------
 * 回包不直写控制台：桌面任务在 GUI 模式下 vga_write 走不到 SSH 的 tee，
 * 所以 exec 只把文本追加进本缓冲，由发起命令的那个任务（本地 shell / SSH
 * exec）在拿到完成序号后自己 vga_write 出去。堆分配一次 4 KiB，不进 .bss。 */
#define CUA_RESP_MAX 4096
static char *cua_resp;
static int   cua_rlen;

static void cua_out_reset(void) {
    if (!cua_resp) cua_resp = (char *)kvmalloc(CUA_RESP_MAX, 16);
    cua_rlen = 0;
    if (cua_resp) cua_resp[0] = 0;
}
static void cua_out(const char *s) {
    if (!cua_resp || !s) return;
    while (*s && cua_rlen < CUA_RESP_MAX - 1) cua_resp[cua_rlen++] = *s++;
    cua_resp[cua_rlen] = 0;
}
static void cua_out_dec(int32_t v) {
    char b[12]; int i = 0;
    uint32_t u = (uint32_t)v;
    if (v < 0) { cua_out("-"); u = (uint32_t)(-v); }
    if (!u) { cua_out("0"); return; }
    while (u) { b[i++] = (char)('0' + u % 10u); u /= 10u; }
    while (i) { char t[2]; t[0] = b[--i]; t[1] = 0; cua_out(t); }
}
static void cua_out_kv(const char *k, int32_t v) { cua_out(k); cua_out_dec(v); }

/* ---- 转储 --------------------------------------------------------------- */

static int cua_dump_windows(void) {
    inst_rec_t rec[GUI_REG_CAP];
    int n = inst_iterate(rec, GUI_REG_CAP);
    int cx = 0, cy = 0;
    int sw = gfx24_info(GFX_INFO_WIDTH), sh = gfx24_info(GFX_INFO_HEIGHT);
    if (sw <= 0) sw = DISP_W;
    if (sh <= 0) sh = DISP_H;
    gui_cursor_get(&cx, &cy);
    cua_out("CUA:dump screen=");
    cua_out_dec(sw); cua_out("x"); cua_out_dec(sh);
    cua_out_kv(" work_h=", DISP_WORK_H);
    cua_out_kv(" win=", n);
    cua_out_kv(" q=", (int32_t)(q_sub - q_done));
    cua_out_kv(" cursor=", cx); cua_out(","); cua_out_dec(cy);
    cua_out("\n");
    for (int i = 0; i < n; i++) {
        block *r = btable_get(rec[i].root);
        cua_out("CUA:win name=");
        cua_out(cua_kind_name(rec[i].kind));
        cua_out_kv(" inst=", (int32_t)rec[i].inst_id);
        cua_out_kv(" root=", (int32_t)rec[i].root);
        if (r) {
            cua_out_kv(" x=", r->x); cua_out_kv(" y=", r->y);
            cua_out_kv(" w=", r->w); cua_out_kv(" h=", r->h);
            cua_out_kv(" z=", r->z);
            cua_out_kv(" vis=", r->visible ? 1 : 0);
            cua_out_kv(" min=", r->mined ? 1 : 0);
        } else {
            cua_out(" x=0 y=0 w=0 h=0 z=0 vis=0 min=0");
        }
        cua_out_kv(" focus=", rec[i].active ? 1 : 0);
        cua_out("\n");
    }
    if (!n) cua_out("CUA:win-none\n");
    cua_out("CUA:ok cmd=dump n=");
    cua_out_dec(n);
    cua_out("\n");
    return CUA_OK;
}

static int cua_dump_blocks(void) {
    block *root = gui_root_block();
    int n = 0;
    if (root) {
        for (block *c = root->first_child; c; c = c->next_sibling) n++;
        cua_out("CUA:blocks top=");
        cua_out_dec(n);
        cua_out("\n");
        int i = 0;
        for (block *c = root->first_child; c; c = c->next_sibling, i++) {
            cua_out("CUA:blk i=");
            cua_out_dec(i);
            cua_out_kv(" id=", (int32_t)c->id);
            cua_out_kv(" kind=", (int32_t)c->kind);
            cua_out_kv(" x=", c->x); cua_out_kv(" y=", c->y);
            cua_out_kv(" w=", c->w); cua_out_kv(" h=", c->h);
            cua_out_kv(" z=", c->z);
            cua_out_kv(" vis=", c->visible ? 1 : 0);
            cua_out("\n");
        }
    } else {
        cua_out("CUA:blocks top=0\n");
    }
    cua_out("CUA:ok cmd=dump what=blocks\n");
    return CUA_OK;
}

/* ---- 单条命令执行（必须跑在持有桌面的任务里） -------------------------- */

void cua_usage(void);                 /* 定义在文件末尾，exec 里要先声明 */

static int cua_exec(cua_cmd_t *c) {
    switch (c->verb) {
    case CUA_V_OPEN: {
        int rc = cua_open_name(c->arg, c->arg2);
        if (rc != CUA_OK) return rc;
        layout_run();
        gui_frame();
        {
            uint32_t iid = cua_top_inst();
            cua_out("CUA:ok cmd=open name=");
            cua_out(c->arg);
            cua_out_kv(" inst=", (int32_t)iid);
            cua_out("\n");
        }
        return CUA_OK;
    }
    case CUA_V_CLOSE: {
        const inst_rec_t *a = inst_active();
        if (c->arg[0]) {
            /* 按名字关：先在该 kind 里挑一个在跑实例 */
            inst_rec_t rec[GUI_REG_CAP];
            int n = inst_iterate(rec, GUI_REG_CAP), hit = 0;
            for (int i = 0; i < n; i++) {
                if (c_eq(cua_kind_name(rec[i].kind), c->arg)) { hit = 1; break; }
            }
            if (!hit) return CUA_E_NAME;
            /* 组件层没有统一的"按名关"入口：先聚焦再交给组件的关闭路径 */
            for (int i = 0; i < n; i++)
                if (c_eq(cua_kind_name(rec[i].kind), c->arg)) { gui_focus_set(rec[i].inst_id); break; }
            a = inst_active();
        }
        if (!a) return CUA_E_NODESK;
        {
            inst_kind k = a->kind;
            if (k == INST_KIND_TERM) gui_term_close_active();
            else if (k == INST_KIND_NP) gui_notepad_close();
            else if (k == INST_KIND_FM) gui_filemgr_close();
            else if (k == INST_KIND_IM) gui_images_close();
            else if (k == INST_KIND_BR) gui_browser_close();
            else if (k == INST_KIND_TM) gui_taskmgr_close_all();
            else if (k == INST_KIND_SET) gui_settings_close();
            else return CUA_E_NAME;
        }
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=close\n");
        return CUA_OK;
    }
    case CUA_V_CLICK:
        gui_inject_press(c->a, c->b);
        gui_inject_release_at(c->a, c->b);
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=click x=");
        cua_out_dec(c->a); cua_out(" y="); cua_out_dec(c->b);
        cua_out_kv(" hit=", (int32_t)cua_inst_of_block(gui_hit_test(c->a, c->b)));
        cua_out("\n");
        return CUA_OK;
    case CUA_V_RCLICK:
        gui_inject_rpress(c->a, c->b);
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=rclick\n");
        return CUA_OK;
    case CUA_V_MOVE:
        gui_inject_hover(c->a, c->b);
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=move\n");
        return CUA_OK;
    case CUA_V_DRAG:
        gui_inject_press(c->a, c->b);
        gui_inject_move(c->c, c->d);
        gui_inject_release_at(c->c, c->d);
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=drag\n");
        return CUA_OK;
    case CUA_V_WHEEL:
        gui_inject_wheel(c->a, c->b, c->c);
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=wheel dz=");
        cua_out_dec(c->c);
        cua_out("\n");
        return CUA_OK;
    case CUA_V_KEY: {
        /* arg = 逗号分隔键名序列（解析期已归一成逗号，避免和空格分词打架） */
        int n = 0, bad = 0;
        char tok[16]; int ti = 0;
        const char *p = c->arg;
        for (;;) {
            char ch = *p;
            if (ch == ',' || ch == 0) {
                tok[ti] = 0;
                if (ti) {
                    int code = cua_key_code(tok);
                    if (code < 0) { bad = 1; }
                    else { gui_inject_key(code); n++; }
                }
                ti = 0;
                if (ch == 0) break;
            } else if (ti < 15) {
                tok[ti++] = ch;
            }
            p++;
        }
        if (!n) return CUA_E_USAGE;
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=key n=");
        cua_out_dec(n);
        if (bad) cua_out(" skipped=1");
        cua_out("\n");
        return bad ? CUA_E_USAGE : CUA_OK;
    }
    case CUA_V_TYPE: {
        int n = 0;
        for (const char *p = c->arg; *p; p++) {
            unsigned char ch = (unsigned char)*p;
            if (ch < 0x20 || ch > 0x7E) continue;
            gui_inject_key((int)ch);
            n++;
        }
        layout_run();
        gui_frame();
        cua_out("CUA:ok cmd=type n=");
        cua_out_dec(n);
        cua_out("\n");
        return CUA_OK;
    }
    case CUA_V_DUMP:
        if (c_eq(c->arg, "blocks")) return cua_dump_blocks();
        return cua_dump_windows();
    case CUA_V_HIT: {
        block_id hb = gui_hit_test(c->a, c->b);
        cua_out("CUA:ok cmd=hit blk=");
        cua_out_dec((int32_t)hb);
        cua_out_kv(" inst=", (int32_t)cua_inst_of_block(hb));
        cua_out("\n");
        return CUA_OK;
    }
    case CUA_V_SHOT: {
        char path[64];
        if (c->arg[0]) {
            int i = 0;
            while (c->arg[i] && i < 63) { path[i] = c->arg[i]; i++; }
            path[i] = 0;
        } else {
            /* 默认 /screenshots/cua-<n>.bmp（最多 3 位序号，够回归用） */
            const char *pre = "/screenshots/cua-";
            int i = 0;
            while (pre[i]) { path[i] = pre[i]; i++; }
            cua_shot_n++;
            if (cua_shot_n >= 100) cua_shot_n = 1;
            path[i++] = (char)('0' + (cua_shot_n / 10) % 10);
            path[i++] = (char)('0' + cua_shot_n % 10);
            path[i++] = '.'; path[i++] = 'b'; path[i++] = 'm'; path[i++] = 'p';
            path[i] = 0;
        }
        int rc = cua_shot_write(path);
        if (rc != CUA_OK) return rc;
        cua_out("CUA:ok cmd=shot path=");
        cua_out(path);
        cua_out("\n");
        return CUA_OK;
    }
    case CUA_V_STATUS: {
        int cx = 0, cy = 0;
        gui_cursor_get(&cx, &cy);
        cua_out("CUA:ok cmd=status up=1 ");
        cua_out_kv("q=", (int32_t)(q_sub - q_done));
        cua_out_kv(" cursor=", cx); cua_out(","); cua_out_dec(cy);
        cua_out(" screen=");
        {
            int sw = gfx24_info(GFX_INFO_WIDTH), sh = gfx24_info(GFX_INFO_HEIGHT);
            cua_out_dec(sw > 0 ? sw : DISP_W); cua_out("x");
            cua_out_dec(sh > 0 ? sh : DISP_H);
        }
        cua_out("\n");
        return CUA_OK;
    }
    case CUA_V_QUIT:
        cua_out("CUA:ok cmd=quit\n");
        gui_request_exit();
        return CUA_OK;
    case CUA_V_HELP:
        cua_usage();
        return CUA_OK;
    }
    return CUA_E_USAGE;
}

/* ---- 队列：入队 / 服务 / 有界等待 -------------------------------------- */

static int cua_push(const cua_cmd_t *c) {
    uint32_t f = lock_irq_save();
    int next = (q_tail + 1) % CUA_QN;
    if (next == q_head) {                 /* 满 */
        lock_irq_restore(f);
        ser_write("CUA:queue full\n");
        return -1;
    }
    q[q_tail] = *c;
    q_tail = next;
    q_sub++;
    int seq = (int)q_sub;
    lock_irq_restore(f);
    return seq;
}

/* 桌面服务循环每拍调用：把队里积压的命令按序执行完。 */
void cua_pump(void) {
    while (q_head != q_tail) {
        cua_cmd_t c = q[q_head];
        int rc;
        cua_out_reset();
        ser_write("CUA:run ");
        ser_write(cua_verb_name(c.verb));
        ser_write("\n");
        rc = cua_exec(&c);
        cua_last_rc = rc;
        ser_write("CUA:rc ");
        ser_write(cua_verb_name(c.verb));
        ser_write(" ");
        c_ser_dec((uint32_t)rc);
        ser_write("\n");
        q_head = (q_head + 1) % CUA_QN;
        q_done++;
    }
}

static int cua_run_queued(cua_cmd_t *c) {
    int seq = cua_push(c);
    if (seq < 0) return CUA_E_FULL;
    uint32_t ticks = CUA_WAIT_TICKS;
    while ((int32_t)(q_done - (uint32_t)seq) < 0 && ticks) {
        task_sleep_ticks(1);
        ticks--;
    }
    if ((int32_t)(q_done - (uint32_t)seq) < 0) return CUA_E_TIMEOUT;
    /* 回包由发起命令的任务自己输出：桌面任务在 GUI 模式下写不到这个 tee。
     * 同时落一路串口——文本模式下 SSH 的 vga tee 窗口抓不到回包（既有 sshd/shell
     * 行为，非本模块引入），串口是唯一稳定的证据通道（规格 §8）。 */
    if (cua_resp && cua_resp[0]) { vga_write(cua_resp); ser_write(cua_resp); }
    return cua_last_rc;
}

/* ---- 桌面引导 + 服务循环（本任务内阻塞，与 `gui <应用名>` 同一语义） ----- */

int cua_desktop_up(void) { return cua_up; }

/* chrome.c 里的单拍（输入泵 + 帧门控 + 组件 tick），已在 gui_int.h 声明。
 * 它内部会调 cua_pump()，所以既有 `gui <应用名>` 起的桌面也一并能收命令行注入。 */
extern void gui_cua_step(void);

static void cua_desktop_run(const char *first_name, const char *first_path, int *out_rc) {
    int rc;
    con_clear();
    con_set_gui_mode(1);
    if (con_request_mode(CON_MODE_VBE24, CON_ORIGIN_CONSOLE) != 0) {
        con_set_gui_mode(0);
        /* 串口留一行：VBE24 起不来时门禁要能分辨"没进桌面"与"命令没送到" */
        ser_write("CUA:desktop fail mode=vbe24\n");
        *out_rc = CUA_E_NODESK;
        return;
    }
    gui_begin();
    gui_demo_build();
    cua_up = 1;
    q_head = q_tail = 0;
    q_sub = q_done = 0;
    if (first_name) {
        cua_cmd_t oc;
        int i = 0;
        memset(&oc, 0, sizeof(oc));
        oc.verb = CUA_V_OPEN;
        while (first_name[i] && i < CUA_ARG_MAX - 1) { oc.arg[i] = first_name[i]; i++; }
        oc.arg[i] = 0;
        i = 0;
        if (first_path) while (first_path[i] && i < CUA_ARG_MAX - 1) { oc.arg2[i] = first_path[i]; i++; }
        oc.arg2[i] = 0;
        cua_out_reset();
        rc = cua_exec(&oc);
        if (cua_resp && cua_resp[0]) { vga_write(cua_resp); ser_write(cua_resp); }
    } else {
        rc = CUA_OK;
    }
    *out_rc = rc;
    gui_frame();
    ser_write("CUA:desktop up mode=vbe24 ");
    ser_write("screen=");
    c_ser_dec(DISP_W); ser_write("x"); c_ser_dec(DISP_H);
    ser_write(" first=");
    ser_write(first_name ? first_name : "-");
    ser_write("\n");

    while (!gui_should_exit()) {
        cua_pump();
        gui_cua_step();
        task_sleep_ticks(1);
    }

    cua_up = 0;
    gui_end();
    con_set_gui_mode(0);
    con_force_text();
    con_clear();
    ser_write("CUA:desktop down\n");
}

/* ---- 用法 --------------------------------------------------------------- */

void cua_usage(void) {
    vga_write("gui <verb> ...   (CLI CUA; spec docs/developer/93-*.md/cli-cua.md)\n");
    vga_write("  gui open <name> [path]    term|files|browser|notepad|image|settings\n");
    vga_write("                            |taskmgr|canvas|calc|preview|instwiz\n");
    vga_write("  gui close [name]          close focused (or first of that kind)\n");
    vga_write("  gui click <x> <y>         press+release at screen pixels\n");
    vga_write("  gui rclick <x> <y>        right press\n");
    vga_write("  gui move <x> <y>          hover\n");
    vga_write("  gui drag <x0> <y0> <x1> <y1>\n");
    vga_write("  gui wheel <x> <y> <dz>\n");
    vga_write("  gui key <k>[,<k2>...]     enter esc tab up f1 ctrl+n a ...\n");
    vga_write("  gui type <ascii text>\n");
    vga_write("  gui dump [windows|blocks]\n");
    vga_write("  gui hit <x> <y>\n");
    vga_write("  gui shot [path]           whole screen -> BMP\n");
    vga_write("  gui status | quit | help\n");
}

/* ---- shell 入口 --------------------------------------------------------- */

/* `gui <verb> ...`：返回 0 或失败码（写进 $?）。 */
int cua_cmd(const char *arg) {
    char w[16];
    const char *p = arg;
    cua_cmd_t c;
    int verb, rc;

    memset(&c, 0, sizeof(c));
    c_next(&p, w, sizeof(w));
    verb = cua_verb_of(w);
    c.verb = (uint8_t)verb;
    ser_write("CUA:cmd ");                 /* 入口留档：门禁据此分辨"没送到" */
    ser_write(arg ? arg : "-");
    ser_write(" verb=");
    ser_write(cua_verb_name(verb));
    ser_write("\n");
    if (verb == CUA_V_NONE) return CUA_E_USAGE;

    switch (verb) {
    case CUA_V_HELP:
        cua_usage();
        return CUA_OK;

    case CUA_V_STATUS:
        if (cua_up) return cua_run_queued(&c);
        vga_write("CUA:ok cmd=status up=0\n");
        return CUA_OK;

    case CUA_V_DUMP:
        c_next(&p, c.arg, CUA_ARG_MAX);
        if (cua_up) return cua_run_queued(&c);
        /* 无桌面：只读降级——registry 为空时也照样能转储 */
        cua_out_reset();
        {
            int rc2 = (c_eq(c.arg, "blocks")) ? cua_dump_blocks() : cua_dump_windows();
            if (cua_resp && cua_resp[0]) vga_write(cua_resp);
            return rc2;
        }

    case CUA_V_HIT: {
        char a[12], b[12];
        if (!c_next(&p, a, sizeof(a)) || !c_next(&p, b, sizeof(b))) return CUA_E_NOARG;
        c.a = c_atoi(a); c.b = c_atoi(b);
        if (c.a < 0 || c.b < 0) return CUA_E_USAGE;
        if (cua_up) return cua_run_queued(&c);
        return CUA_E_NODESK;
    }

    case CUA_V_OPEN: {
        char name[CUA_ARG_MAX], path[CUA_ARG_MAX];
        if (!c_next(&p, name, sizeof(name))) return CUA_E_NOARG;
        if (!c_next(&p, path, sizeof(path))) path[0] = 0;
        /* 名字合法性在引导前先判：不认识的别把桌面拉起来 */
        if (!cua_name_known(name)) {
            vga_write("CUA:err cmd=open name=");
            vga_write(name);
            vga_write(" rc=");
            c_vga_dec(CUA_E_NAME);
            vga_write("\n");
            return CUA_E_NAME;
        }
        {
            int i = 0;
            while (name[i] && i < CUA_ARG_MAX - 1) { c.arg[i] = name[i]; i++; }
            c.arg[i] = 0;
            i = 0;
            while (path[i] && i < CUA_ARG_MAX - 1) { c.arg2[i] = path[i]; i++; }
            c.arg2[i] = 0;
        }
        if (cua_up) return cua_run_queued(&c);
        /* 无桌面：引导进桌面并开首个窗，阻塞到 quit / Esc */
        cua_desktop_run(name, path[0] ? path : 0, &rc);
        if (rc != CUA_OK) {
            vga_write("CUA:err cmd=open name=");
            vga_write(name);
            vga_write(" rc=");
            c_vga_dec(rc);
            vga_write("\n");
        }
        return rc;
    }

    default: break;
    }

    /* 其余动词都需要桌面在跑：入队 → 有界等待 */
    if (!cua_up) {
        vga_write("CUA:err cmd=");
        vga_write(cua_verb_name(verb));
        vga_write(" rc=");
        c_vga_dec(CUA_E_NODESK);
        vga_write(" (no desktop; run `gui open <name>` first)\n");
        return CUA_E_NODESK;
    }

    switch (verb) {
    case CUA_V_CLOSE:
        c_next(&p, c.arg, CUA_ARG_MAX);
        break;
    case CUA_V_CLICK:
    case CUA_V_RCLICK:
    case CUA_V_MOVE: {
        char a[12], b[12];
        if (!c_next(&p, a, sizeof(a)) || !c_next(&p, b, sizeof(b))) return CUA_E_NOARG;
        c.a = c_atoi(a); c.b = c_atoi(b);
        if (c.a < 0 || c.b < 0) return CUA_E_USAGE;
        break;
    }
    case CUA_V_DRAG: {
        char a[12], b[12], e[12], d[12];
        if (!c_next(&p, a, sizeof(a)) || !c_next(&p, b, sizeof(b)) ||
            !c_next(&p, e, sizeof(e)) || !c_next(&p, d, sizeof(d))) return CUA_E_NOARG;
        c.a = c_atoi(a); c.b = c_atoi(b); c.c = c_atoi(e); c.d = c_atoi(d);
        if (c.a < 0 || c.b < 0 || c.c < 0 || c.d < 0) return CUA_E_USAGE;
        break;
    }
    case CUA_V_WHEEL: {
        char a[12], b[12], z[12];
        if (!c_next(&p, a, sizeof(a)) || !c_next(&p, b, sizeof(b)) ||
            !c_next(&p, z, sizeof(z))) return CUA_E_NOARG;
        c.a = c_atoi(a); c.b = c_atoi(b); c.c = c_atoi(z);
        if (c.a < 0 || c.b < 0) return CUA_E_USAGE;
        break;
    }
    case CUA_V_KEY: {
        /* 空格分隔的键名序列归一并成逗号分隔，交给 exec 顺序注入 */
        char tok[16]; int o = 0;
        while (c_next(&p, tok, sizeof(tok))) {
            int n = c_len(tok);
            if (o + n + 2 >= CUA_ARG_MAX) break;
            if (o) c.arg[o++] = ',';
            for (int i = 0; i < n; i++) c.arg[o++] = tok[i];
            c.arg[o] = 0;
        }
        if (!o) return CUA_E_NOARG;
        break;
    }
    case CUA_V_TYPE:
        /* type 的参数是整行剩余文本（含空格），不再分词 */
        while (*p == ' ') p++;
        {
            int i = 0;
            while (p[i] && i < CUA_ARG_MAX - 1) { c.arg[i] = p[i]; i++; }
            c.arg[i] = 0;
        }
        if (!c.arg[0]) return CUA_E_NOARG;
        break;
    case CUA_V_SHOT:
        c_next(&p, c.arg, CUA_ARG_MAX);
        break;
    case CUA_V_QUIT:
        break;
    default:
        return CUA_E_USAGE;
    }

    return cua_run_queued(&c);
}
