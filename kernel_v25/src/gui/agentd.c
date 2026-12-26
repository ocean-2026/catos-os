/*
 * agentd.c -- CatOS 内置 computer-use bridge（agent-use-computer M1）v2.96。
 *
 * 传输：COM1（同一 polled 115200 UART，ser_write 出 / ser_try_getc 入）。
 *   宿主 -> 客态：按行 JSON 请求  {"id":N,"method":"...","params":{...}}\n
 *   客态 -> 宿主：按行 JSON 响应  @@RPC {"id":N,"result":{...}}\n
 *                                   @@RPC {"id":N,"error":{"code":C,"message":"..."}}\n
 *   响应行以 "@@RPC " 前缀打标，宿主按行过滤即可（其它行是内核日志）。
 *
 * 方法（白名单，硬编码分发，无通用内核读写）：
 *   ping                                -> {"pong":1,"version":"2.96.0","enabled":1}
 *   bridge.status / bridge.audit        -> 开关状态 / 最近审计环
 *   bridge.enable / bridge.disable / bridge.estop
 *   wait            {"ms":N}            -> 在轮询环里睡眠 N ms（仍响应急停热键）
 *   screen.capture  {"x":,"y":,"w":,"h":} -> RLE(base64) RGB + cursor
 *   input.mouse     {"action":"move|click|double|drag|scroll", ...}
 *   input.key       {"action":"type|press|hotkey", ...}
 *   window.list                          -> registry 窗口标题/rect/focused/z/type
 *   app.launch      {"name":"settings"} -> 复用 CLI CUA 开窗表（cua_launch_app）
 *
 * 约束（沿用 cua.c 的边界口径）：
 *   - 鼠标事件进 mouse.c 的真实事件环（synth=1 打标），由 gui_pump_input 按
 *     真实命中 / 拖拽 / 缩放状态机消费；键盘走 kbd_feed_byte_synth 的真实
 *     scancode 环（解码 -> kb_getkey_timed -> 焦点 / key_hook / 菜单加速键）。
 *   - 像素只读 gfx24_getpx（与 GUI 画笔同一读回通道），坐标与窗口 rect 同源。
 *   - 不开任意内存读写 / 任意 shell 命令；app.launch 只认 cua 的固定白名单。
 *   - 安全：默认开；bridge.disable 关；Ctrl+Alt+X 全局急停（keyboard.c 入口
 *     消费并置位）；每次请求写一条审计记录并串口打 AGENTD:audit。
 */
#include "gui/gui.h"
#include "gui_int.h"
#include "gui/block.h"
#include "render.h"
#include "gfx24.h"
#include "kvheap.h"
#include "task.h"
#include "keyboard.h"
#include "mouse.h"
#include "serial_log.h"
#include <stdint.h>
#include <stddef.h>

#ifndef CATOS_VERSION
#define CATOS_VERSION "2.96.0"
#endif

#define AG_MAX_LINE   1200
#define AG_AUDIT_N    16
#define AG_AUDIT_ML   20
#define AG_TXT_MAX    96

/* ---- 状态 ---------------------------------------------------------------- */

void agent_poll_quiet(void);             /* 定义见文件末尾（wait 期间轮询） */

static int  ag_enabled = 1;              /* 1 = bridge 接受操作类请求 */
static char ag_line[AG_MAX_LINE];
static int  ag_len;

typedef struct {
    uint32_t seq;
    char     method[AG_AUDIT_ML];
    uint8_t  ok;
    uint8_t  synth;
} ag_audit_t;
static ag_audit_t ag_audit[AG_AUDIT_N];
static uint32_t ag_audit_seq, ag_audit_head;

/* ---- 小工具：长度 / 比较 / 输出 ------------------------------------------ */

static int ag_slen(const char *s) { int n = 0; if (s) while (s[n]) n++; return n; }

static int ag_seq(const char *a, const char *b) {
    if (!a || !b) return 0;
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a == (unsigned char)*b;
}

static int ag_pfx(const char *s, const char *p) {
    while (*p) { if (*s != *p) return 0; s++; p++; }
    return 1;
}

static void ag_u(uint32_t v) {
    char b[12]; int n = 0;
    if (!v) { ser_putc('0'); return; }
    while (v) { b[n++] = (char)('0' + v % 10u); v /= 10u; }
    while (n) ser_putc(b[--n]);
}

static void ag_i(int v) {
    if (v < 0) { ser_putc('-'); ag_u((uint32_t)(-v)); }
    else ag_u((uint32_t)v);
}

/* JSON 字符串输出（带引号；转义 " \ 与 <0x20）。 */
static void ag_jstr(const char *s) {
    ser_putc('"');
    if (s) {
        for (; *s; s++) {
            unsigned char c = (unsigned char)*s;
            if (c == '"') ser_write("\\\"");
            else if (c == '\\') ser_write("\\\\");
            else if (c == '\n') ser_write("\\n");
            else if (c == '\r') ser_write("\\r");
            else if (c == '\t') ser_write("\\t");
            else if (c < 0x20) { ser_write("\\u00"); static const char hx[] = "0123456789abcdef"; ser_putc(hx[(c >> 4) & 15]); ser_putc(hx[c & 15]); }
            else ser_putc((char)c);
        }
    }
    ser_putc('"');
}

/* ---- 极简 JSON 取值（扁平对象；只服务本协议） ---------------------------- */

static const char *ag_ws(const char *p) {
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
    return p;
}

/* 在 s 里找 "key" :  返回值起始指针（跳过空白）；找不到返回 0。 */
static const char *ag_val(const char *s, const char *key) {
    int kl = ag_slen(key);
    const char *p = s;
    if (!p) return 0;
    while (*p) {
        if (*p != '"') { p++; continue; }
        {
            const char *q = p + 1;
            int i = 0;
            while (i < kl && q[i] && q[i] == key[i]) i++;
            if (i == kl && q[i] == '"') {
                const char *r = ag_ws(q + i + 1);
                if (*r == ':') return ag_ws(r + 1);
            }
            /* 跳过整个字符串字面量 */
            q = p + 1;
            while (*q && *q != '"') { if (*q == '\\' && q[1]) q++; q++; }
            if (!*q) break;
            p = q + 1;
        }
    }
    return 0;
}

static int ag_int(const char *v, int def) {
    int neg = 0, any = 0; long r = 0;
    if (!v) return def;
    if (*v == '-') { neg = 1; v++; }
    while (*v >= '0' && *v <= '9') { r = r * 10 + (*v - '0'); v++; any = 1; if (r > 100000000L) break; }
    if (!any) return def;
    return neg ? (int)(-r) : (int)r;
}

static int ag_hexv(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* 取字符串值（v 指向 '"'）。返回 1 = 取到。 */
static int ag_str(const char *v, char *out, int cap) {
    int n = 0;
    if (!v || *v != '"') return 0;
    v++;
    while (*v && *v != '"') {
        unsigned char c = (unsigned char)*v;
        if (c == '\\' && v[1]) {
            v++;
            if (*v == 'n') c = '\n';
            else if (*v == 't') c = '\t';
            else if (*v == 'r') c = '\r';
            else if (*v == 'u' && ag_hexv(v[1]) >= 0 && ag_hexv(v[2]) >= 0 && ag_hexv(v[3]) >= 0 && ag_hexv(v[4]) >= 0) {
                int cp = (ag_hexv(v[1]) << 12) | (ag_hexv(v[2]) << 8) | (ag_hexv(v[3]) << 4) | ag_hexv(v[4]);
                v += 4;
                if (cp < 0x80) c = (unsigned char)cp;
                else if (cp < 0x800) {
                    if (n + 2 < cap) { out[n++] = (char)(0xC0 | (cp >> 6)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
                    v++; continue;
                } else {
                    if (n + 3 < cap) { out[n++] = (char)(0xE0 | (cp >> 12)); out[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
                    v++; continue;
                }
            } else c = (unsigned char)*v;   /* \" \\ \/ 等 */
        }
        if (n + 1 < cap) out[n++] = (char)c;
        v++;
    }
    if (*v == '"') v++;
    if (cap > 0) out[n < cap ? n : cap - 1] = 0;
    return 1;
}

/* 直接取字符串值（返回静态轮转缓冲，供 window.list 输出 title 等）。 */
static const char *ag_sv(const char *v) {
    static char rr[4][AG_TXT_MAX];
    static int ri;
    char *o = rr[ri = (ri + 1) & 3];
    if (!ag_str(v, o, AG_TXT_MAX)) { o[0] = 0; }
    return o;
}

/* ---- 审计 ---------------------------------------------------------------- */

static void ag_audit_add(const char *method, int ok, int synth) {
    ag_audit_t *r = &ag_audit[ag_audit_head];
    int i = 0;
    r->seq = ++ag_audit_seq;
    while (method && method[i] && i < AG_AUDIT_ML - 1) { r->method[i] = method[i]; i++; }
    r->method[i] = 0;
    r->ok = (uint8_t)(ok ? 1 : 0);
    r->synth = (uint8_t)(synth ? 1 : 0);
    ag_audit_head = (ag_audit_head + 1) % AG_AUDIT_N;
    ser_write("AGENTD:audit seq="); ag_u(r->seq);
    ser_write(" method="); ser_write(r->method);
    ser_write(" ok="); ser_putc(ok ? '1' : '0');
    if (synth) ser_write(" synth=1");
    ser_write("\n");
}

/* ---- 响应输出 ------------------------------------------------------------ */

static void ag_reply_head(long id) {
    ser_write("@@RPC {\"id\":"); 
    if (id < 0) { ser_putc('-'); ag_u((uint32_t)(-id)); } else ag_u((uint32_t)id);
    ser_write(",\"result\":");
}

static void ag_err(long id, int code, const char *msg) {
    ser_write("@@RPC {\"id\":");
    if (id < 0) { ser_putc('-'); ag_u((uint32_t)(-id)); } else ag_u((uint32_t)id);
    ser_write(",\"error\":{\"code\":"); ag_i(code);
    ser_write(",\"message\":"); ag_jstr(msg);
    ser_write("}}\n");
}

static void ag_end(void) { ser_write("}\n"); }

/* ---- 屏幕/指针信息 ------------------------------------------------------- */

static int ag_scr_w(void) { int w = gfx24_info(GFX_INFO_WIDTH); return (w > 0 && w <= 4096) ? w : DISP_W; }
static int ag_scr_h(void) { int h = gfx24_info(GFX_INFO_HEIGHT); return (h > 0 && h <= 4096) ? h : DISP_H; }

static const char *ag_cursor_name(int s) {
    switch (s) {
    case 0: return "arrow";
    case 1: return "move";
    case 2: return "hres";
    case 3: return "vres";
    case 4: return "dres";
    default: return "arrow";
    }
}

static void ag_cursor_json(void) {
    int cx = 0, cy = 0, sh = gui_cursor_shape_get();
    gui_cursor_get(&cx, &cy);
    ser_write("\"cursor\":{\"x\":"); ag_i(cx);
    ser_write(",\"y\":"); ag_i(cy);
    ser_write(",\"shape\":"); ag_i(sh);
    ser_write(",\"name\":"); ag_jstr(ag_cursor_name(sh));
    ser_putc('}');
}

/* ---- screen.capture ------------------------------------------------------ */

static void ag_b64_flush(const uint8_t *p, uint32_t chunk) {
    static const char b64[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    char ob[84];
    int o = 0;
    for (uint32_t k = 0; k < chunk; k += 3) {
        uint32_t rem = chunk - k;
        uint32_t v = (uint32_t)p[k] << 16;
        if (rem > 1) v |= (uint32_t)p[k + 1] << 8;
        if (rem > 2) v |= (uint32_t)p[k + 2];
        ob[o++] = b64[(v >> 18) & 63];
        ob[o++] = b64[(v >> 12) & 63];
        ob[o++] = (rem > 1) ? b64[(v >> 6) & 63] : '=';
        ob[o++] = (rem > 2) ? b64[v & 63] : '=';
    }
    ob[o] = 0;
    ser_write(ob);
}

static void ag_do_capture(long id, const char *pv) {
    int sw = ag_scr_w(), sh = ag_scr_h();
    int x = 0, y = 0, w = sw, h = sh;
    if (pv) {
        x = ag_int(ag_val(pv, "x"), 0);
        y = ag_int(ag_val(pv, "y"), 0);
        w = ag_int(ag_val(pv, "w"), sw);
        h = ag_int(ag_val(pv, "h"), sh);
    }
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= sw) x = sw - 1;
    if (y >= sh) y = sh - 1;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (w > sw - x) w = sw - x;
    if (h > sh - y) h = sh - y;
    {
        /* RLE 最坏每像素 4 字节（count+RGB）。 */
        uint32_t cap = (uint32_t)w * (uint32_t)h * 4u + 16u;
        uint8_t *buf = (uint8_t *)kvmalloc(cap, 16);
        uint32_t n = 0;
        int run = 0;
        uint32_t last = 0;
        if (!buf) { ag_err(id, -32003, "out of memory"); return; }
        for (int yy = 0; yy < h; yy++) {
            for (int xx = 0; xx < w; xx++) {
                uint32_t rgb = gfx24_getpx(x + xx, y + yy) & 0xFFFFFFu;
                if (run && rgb == last && run < 255) { run++; continue; }
                if (run) {
                    buf[n++] = (uint8_t)run;
                    buf[n++] = (uint8_t)((last >> 16) & 0xFF);
                    buf[n++] = (uint8_t)((last >> 8) & 0xFF);
                    buf[n++] = (uint8_t)(last & 0xFF);
                }
                last = rgb; run = 1;
            }
        }
        if (run) {
            buf[n++] = (uint8_t)run;
            buf[n++] = (uint8_t)((last >> 16) & 0xFF);
            buf[n++] = (uint8_t)((last >> 8) & 0xFF);
            buf[n++] = (uint8_t)(last & 0xFF);
        }
        ag_reply_head(id);
        ser_write("{\"x\":"); ag_i(x);
        ser_write(",\"y\":"); ag_i(y);
        ser_write(",\"width\":"); ag_i(w);
        ser_write(",\"height\":"); ag_i(h);
        ser_write(",\"format\":\"rle\",\"encoding\":\"base64\",\"rle_bytes\":"); ag_u(n);
        ser_write(",\"data\":\"");
        {
            uint32_t i = 0;
            while (i < n) {
                uint32_t chunk = (n - i >= 57) ? 57 : (n - i);
                ag_b64_flush(buf + i, chunk);
                i += chunk;
            }
        }
        ser_write("\",");
        ag_cursor_json();
        ser_write("}}\n");
        kvmfree(buf);
    }
}

/* ---- input.mouse --------------------------------------------------------- */

static const char *ag_param(const char *line, const char *key) {
    const char *pv = ag_val(line, "params");
    return pv ? ag_val(pv, key) : 0;
}

static int ag_mouse(int x, int y, int *ox, int *oy) {
    int sw = ag_scr_w(), sh = ag_scr_h();
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x > sw - 1) x = sw - 1;
    if (y > sh - 1) y = sh - 1;
    *ox = x; *oy = y;
    return 1;
}

static void ag_do_mouse(long id, const char *line) {
    char act[16];
    int x, y, ok = 1;
    if (!ag_str(ag_param(line, "action"), act, sizeof(act))) {
        ag_err(id, -32602, "missing action"); return;
    }
    x = ag_int(ag_param(line, "x"), 0);
    y = ag_int(ag_param(line, "y"), 0);
    ag_mouse(x, y, &x, &y);

    if (ag_seq(act, "move")) {
        mouse_synth_move(x, y);
    } else if (ag_seq(act, "click") || ag_seq(act, "rclick")) {
        uint8_t mask = MOUSE_BTN_LEFT;
        char btn[8];
        if (ag_str(ag_param(line, "button"), btn, sizeof(btn)) && ag_seq(btn, "right")) mask = MOUSE_BTN_RIGHT;
        mouse_synth_move(x, y);
        mouse_synth_button(x, y, mask, 1);
        mouse_synth_button(x, y, mask, 0);
    } else if (ag_seq(act, "double")) {
        mouse_synth_move(x, y);
        mouse_synth_button(x, y, MOUSE_BTN_LEFT, 1);
        mouse_synth_button(x, y, MOUSE_BTN_LEFT, 0);
        mouse_synth_button(x, y, MOUSE_BTN_LEFT, 1);
        mouse_synth_button(x, y, MOUSE_BTN_LEFT, 0);
    } else if (ag_seq(act, "down") || ag_seq(act, "up")) {
        mouse_synth_move(x, y);
        mouse_synth_button(x, y, MOUSE_BTN_LEFT, ag_seq(act, "down"));
    } else if (ag_seq(act, "drag")) {
        int tx = ag_int(ag_param(line, "to_x"), x), ty = ag_int(ag_param(line, "to_y"), y);
        ag_mouse(tx, ty, &tx, &ty);
        mouse_synth_move(x, y);
        mouse_synth_button(x, y, MOUSE_BTN_LEFT, 1);
        for (int s = 1; s <= 8; s++) {
            int mx = x + (tx - x) * s / 8;
            int my = y + (ty - y) * s / 8;
            mouse_synth_move(mx, my);
        }
        mouse_synth_button(tx, ty, MOUSE_BTN_LEFT, 0);
    } else if (ag_seq(act, "scroll")) {
        int dz = ag_int(ag_param(line, "dz"), ag_int(ag_param(line, "dy"), 0));
        if (dz > 15) dz = 15;
        if (dz < -15) dz = -15;
        mouse_synth_wheel(x, y, dz);
    } else {
        ok = 0;
    }
    if (!ok) { ag_err(id, -32602, "unknown mouse action"); ag_audit_add("input.mouse", 0, 1); return; }
    ser_write("AGENTD:inject kind=mouse action="); ser_write(act);
    ser_write(" x="); ag_i(x); ser_write(" y="); ag_i(y); ser_write(" synth=1\n");
    ag_reply_head(id);
    ser_write("{\"ok\":true,\"action\":"); ag_jstr(act);
    ser_write(",\"x\":"); ag_i(x); ser_write(",\"y\":"); ag_i(y);
    ser_write("}"); ag_end();
    ag_audit_add("input.mouse", 1, 1);
}

/* ---- input.key ----------------------------------------------------------- */

/* PS/2 set-1 scancode（非 E0 前缀）。0 = 未知。 */
static uint8_t ag_sc_plain(unsigned char c) {
    if (c >= 'a' && c <= 'z') {
        static const uint8_t t[26] = { 0x1E,0x30,0x2E,0x20,0x12,0x21,0x22,0x23,0x17,0x24,0x25,0x26,0x32,
                                       0x31,0x18,0x19,0x10,0x13,0x1F,0x14,0x16,0x2F,0x11,0x2D,0x15,0x2C };
        return t[c - 'a'];
    }
    if (c >= 'A' && c <= 'Z') return ag_sc_plain((unsigned char)(c + 32));
    if (c >= '1' && c <= '9') return (uint8_t)(0x02 + (c - '1'));
    switch (c) {
    case '0': return 0x0B;
    case '-': return 0x0C; case '=': return 0x0D; case '[': return 0x1A; case ']': return 0x1B;
    case '\\': return 0x2B; case ';': return 0x27; case '\'': return 0x28; case '`': return 0x29;
    case ',': return 0x33; case '.': return 0x34; case '/': return 0x35; case ' ': return 0x39;
    case '\n': case '\r': return 0x1C;
    case '\t': return 0x0F;
    case '\b': return 0x0E;
    default: return 0;
    }
}

/* 需要 Shift 的符号 -> 基础键 scancode。 */
static uint8_t ag_sc_shifted(unsigned char c) {
    switch (c) {
    case '!': return 0x02; case '@': return 0x03; case '#': return 0x04; case '$': return 0x05;
    case '%': return 0x06; case '^': return 0x07; case '&': return 0x08; case '*': return 0x09;
    case '(': return 0x0A; case ')': return 0x0B; case '_': return 0x0C; case '+': return 0x0D;
    case '{': return 0x1A; case '}': return 0x1B; case '|': return 0x2B; case ':': return 0x27;
    case '"': return 0x28; case '~': return 0x29; case '<': return 0x33; case '>': return 0x34;
    case '?': return 0x35;
    default: return 0;
    }
}

static int ag_shifted(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return 1;
    return ag_sc_shifted(c) != 0;
}

#define AG_MOD_CTRL  1
#define AG_MOD_ALT   2
#define AG_MOD_SHIFT 4

static void ag_tap_with_mods(uint8_t sc, int ext, int mods) {
    if (mods & AG_MOD_SHIFT) kbd_feed_byte_synth(0x2A);
    if (mods & AG_MOD_CTRL)  kbd_feed_byte_synth(0x1D);
    if (mods & AG_MOD_ALT)   kbd_feed_byte_synth(0x38);
    if (ext) kbd_feed_byte_synth(0xE0);
    kbd_feed_byte_synth(sc);
    if (ext) kbd_feed_byte_synth(0xE0);
    kbd_feed_byte_synth((uint8_t)(sc | 0x80));
    if (mods & AG_MOD_ALT)   kbd_feed_byte_synth(0xB8);
    if (mods & AG_MOD_CTRL)  kbd_feed_byte_synth(0x9D);
    if (mods & AG_MOD_SHIFT) kbd_feed_byte_synth(0xAA);
}

/* 键名 -> scancode（ext=1 表示要先发 0xE0）。成功返回 1。 */
static int ag_key_by_name(const char *n, uint8_t *sc, int *ext) {
    *ext = 0;
    if (!n || !*n) return 0;
    if (!n[1]) {
        unsigned char c = (unsigned char)n[0];
        uint8_t s = ag_sc_plain(c);
        if (!s) s = ag_sc_shifted(c);
        if (!s) return 0;
        *sc = s; return 1;
    }
    if (ag_seq(n, "enter") || ag_seq(n, "ret") || ag_seq(n, "return")) { *sc = 0x1C; return 1; }
    if (ag_seq(n, "esc") || ag_seq(n, "escape")) { *sc = 0x01; return 1; }
    if (ag_seq(n, "tab"))     { *sc = 0x0F; return 1; }
    if (ag_seq(n, "space"))   { *sc = 0x39; return 1; }
    if (ag_seq(n, "backspace") || ag_seq(n, "bksp")) { *sc = 0x0E; return 1; }
    if (ag_seq(n, "delete") || ag_seq(n, "del"))  { *sc = 0x53; *ext = 1; return 1; }
    if (ag_seq(n, "insert") || ag_seq(n, "ins"))  { *sc = 0x52; *ext = 1; return 1; }
    if (ag_seq(n, "home"))    { *sc = 0x47; *ext = 1; return 1; }
    if (ag_seq(n, "end"))     { *sc = 0x4F; *ext = 1; return 1; }
    if (ag_seq(n, "pageup") || ag_seq(n, "pgup")) { *sc = 0x49; *ext = 1; return 1; }
    if (ag_seq(n, "pagedown") || ag_seq(n, "pgdn")) { *sc = 0x51; *ext = 1; return 1; }
    if (ag_seq(n, "up"))      { *sc = 0x48; *ext = 1; return 1; }
    if (ag_seq(n, "down"))    { *sc = 0x50; *ext = 1; return 1; }
    if (ag_seq(n, "left"))    { *sc = 0x4B; *ext = 1; return 1; }
    if (ag_seq(n, "right"))   { *sc = 0x4D; *ext = 1; return 1; }
    if (n[0] == 'f' && n[1] >= '1' && n[1] <= '9' && !n[2]) { *sc = (uint8_t)(0x3B + (n[1] - '1')); return 1; }
    if (ag_seq(n, "f10")) { *sc = 0x44; return 1; }
    if (ag_seq(n, "f11")) { *sc = 0x57; return 1; }
    if (ag_seq(n, "f12")) { *sc = 0x58; return 1; }
    return 0;
}

static int ag_parse_mods(const char *s) {
    int m = 0;
    char tok[8]; int ti = 0;
    if (!s) return 0;
    for (;;) {
        char c = *s;
        if (c == '+' || c == 0) {
            tok[ti] = 0; ti = 0;
            if (ag_seq(tok, "ctrl") || ag_seq(tok, "control")) m |= AG_MOD_CTRL;
            else if (ag_seq(tok, "alt")) m |= AG_MOD_ALT;
            else if (ag_seq(tok, "shift")) m |= AG_MOD_SHIFT;
            if (c == 0) break;
        } else if (ti < 7) tok[ti++] = c;
        s++;
    }
    return m;
}

static void ag_do_key(long id, const char *line) {
    char act[12];
    if (!ag_str(ag_param(line, "action"), act, sizeof(act))) { ag_err(id, -32602, "missing action"); return; }

    if (ag_seq(act, "type")) {
        char txt[AG_TXT_MAX];
        int n = 0;
        if (!ag_str(ag_param(line, "text"), txt, sizeof(txt))) { ag_err(id, -32602, "missing text"); return; }
        for (const char *p = txt; *p; p++) {
            unsigned char c = (unsigned char)*p;
            uint8_t sc = ag_sc_plain(c);
            int shift = 0;
            if (!sc) { sc = ag_sc_shifted(c); shift = sc ? 1 : 0; }
            else if (c >= 'A' && c <= 'Z') shift = 1;
            if (!sc) continue;
            if (shift) kbd_feed_byte_synth(0x2A);
            kbd_feed_byte_synth(sc);
            kbd_feed_byte_synth((uint8_t)(sc | 0x80));
            if (shift) kbd_feed_byte_synth(0xAA);
            n++;
        }
        ser_write("AGENTD:inject kind=key action=type n="); ag_i(n); ser_write(" synth=1\n");
        ag_reply_head(id);
        ser_write("{\"ok\":true,\"action\":\"type\",\"n\":"); ag_i(n);
        ser_write("}"); ag_end();
        ag_audit_add("input.key", 1, 1);
        return;
    }
    if (ag_seq(act, "press")) {
        char kn[16]; uint8_t sc = 0; int ext = 0;
        if (!ag_str(ag_param(line, "key"), kn, sizeof(kn)) || !ag_key_by_name(kn, &sc, &ext)) {
            ag_err(id, -32602, "unknown key"); ag_audit_add("input.key", 0, 1); return;
        }
        ag_tap_with_mods(sc, ext, ag_shifted((unsigned char)(kn[1] ? 0 : kn[0])) ? AG_MOD_SHIFT : 0);
        ser_write("AGENTD:inject kind=key action=press key="); ser_write(kn); ser_write(" synth=1\n");
        ag_reply_head(id);
        ser_write("{\"ok\":true,\"action\":\"press\",\"key\":"); ag_jstr(kn);
        ser_write("}"); ag_end();
        ag_audit_add("input.key", 1, 1);
        return;
    }
    if (ag_seq(act, "hotkey")) {
        char mods[24], kn[16]; uint8_t sc = 0; int ext = 0; int m;
        int hs = ag_str(ag_param(line, "mods"), mods, sizeof(mods));
        if (!hs) mods[0] = 0;
        if (!ag_str(ag_param(line, "key"), kn, sizeof(kn)) || !ag_key_by_name(kn, &sc, &ext)) {
            ag_err(id, -32602, "unknown key"); ag_audit_add("input.key", 0, 1); return;
        }
        m = ag_parse_mods(mods);
        if (ag_shifted((unsigned char)(kn[1] ? 0 : kn[0]))) m |= AG_MOD_SHIFT;
        ag_tap_with_mods(sc, ext, m);
        ser_write("AGENTD:inject kind=key action=hotkey mods="); ser_write(mods);
        ser_write(" key="); ser_write(kn); ser_write(" synth=1\n");
        ag_reply_head(id);
        ser_write("{\"ok\":true,\"action\":\"hotkey\",\"mods\":"); ag_jstr(mods);
        ser_write(",\"key\":"); ag_jstr(kn);
        ser_write("}"); ag_end();
        ag_audit_add("input.key", 1, 1);
        return;
    }
    ag_err(id, -32602, "unknown key action");
    ag_audit_add("input.key", 0, 1);
}

/* ---- window.list --------------------------------------------------------- */

static void ag_do_winlist(long id) {
    inst_rec_t rec[GUI_REG_CAP];
    int n = inst_iterate(rec, GUI_REG_CAP);
    uint32_t focused = 0;
    for (int i = 0; i < n; i++) if (rec[i].active) focused = rec[i].inst_id;
    ag_reply_head(id);
    ser_write("{\"screen\":{\"w\":"); ag_i(ag_scr_w());
    ser_write(",\"h\":"); ag_i(ag_scr_h());
    ser_write("},\"focused\":"); ag_u(focused);
    ser_write(",\"count\":"); ag_i(n);
    ser_write(",\"windows\":[");
    for (int i = 0; i < n; i++) {
        block *r = btable_get(rec[i].root);
        const char *kn = (rec[i].kind > 0 && rec[i].kind < INST_KIND_MAX && k_inst_kinds[rec[i].kind].name)
                         ? k_inst_kinds[rec[i].kind].name : "?";
        if (i) ser_putc(',');
        ser_write("{\"id\":"); ag_u(rec[i].inst_id);
        ser_write(",\"kind\":"); ag_jstr(kn);
        ser_write(",\"title\":"); ag_jstr(rec[i].title ? rec[i].title : "");
        if (r) {
            ser_write(",\"x\":"); ag_i(r->x); ser_write(",\"y\":"); ag_i(r->y);
            ser_write(",\"w\":"); ag_i(r->w); ser_write(",\"h\":"); ag_i(r->h);
            ser_write(",\"z\":"); ag_i(r->z);
            ser_write(",\"visible\":"); ag_i(r->visible ? 1 : 0);
        } else {
            ser_write(",\"x\":0,\"y\":0,\"w\":0,\"h\":0,\"z\":0,\"visible\":0");
        }
        ser_write(",\"focused\":"); ag_i(rec[i].active ? 1 : 0);
        ser_putc('}');
    }
    ser_write("]}}\n");
}

/* ---- app.launch ---------------------------------------------------------- */

static void ag_do_launch(long id, const char *line) {
    char name[20], path[64];
    int rc;
    if (!ag_str(ag_param(line, "name"), name, sizeof(name))) { ag_err(id, -32602, "missing name"); return; }
    path[0] = 0;
    if (!ag_str(ag_param(line, "path"), path, sizeof(path))) path[0] = 0;
    rc = cua_launch_app(name, path[0] ? path : 0);
    if (rc != 0) {
        ag_err(id, -32602, rc == 2 ? "unknown app name" : "launch failed");
        ag_audit_add("app.launch", 0, 1);
        return;
    }
    ser_write("AGENTD:launch name="); ser_write(name); ser_write("\n");
    ag_reply_head(id);
    ser_write("{\"ok\":true,\"name\":"); ag_jstr(name);
    ser_write("}"); ag_end();
    ag_audit_add("app.launch", 1, 1);
}

/* ---- wait ---------------------------------------------------------------- */

static void ag_do_wait(long id, const char *line) {
    int ms = ag_int(ag_param(line, "ms"), 0);
    if (ms < 0) ms = 0;
    if (ms > 3000) ms = 3000;
    {
        int ticks = ms / 10;
        for (int t = 0; t < ticks; t++) {
            agent_poll_quiet();
            task_sleep_ticks(1);
        }
    }
    ag_reply_head(id);
    ser_write("{\"waited_ms\":"); ag_i(ms);
    ser_write("}"); ag_end();
    ag_audit_add("wait", 1, 0);
}

/* ---- bridge.* / ping ----------------------------------------------------- */

static void ag_do_status(long id) {
    ag_reply_head(id);
    ser_write("{\"enabled\":"); ag_i(ag_enabled);
    ser_write(",\"version\":"); ag_jstr(CATOS_VERSION);
    ser_write(",\"audit_count\":"); ag_u(ag_audit_seq);
    ser_write("}"); ag_end();
}

static void ag_do_audit(long id) {
    uint32_t n = ag_audit_seq < AG_AUDIT_N ? ag_audit_seq : AG_AUDIT_N;
    ag_reply_head(id);
    ser_write("{\"count\":"); ag_u(ag_audit_seq);
    ser_write(",\"entries\":[");
    for (uint32_t i = 0; i < n; i++) {
        uint32_t idx = (ag_audit_head + AG_AUDIT_N - n + i) % AG_AUDIT_N;
        ag_audit_t *r = &ag_audit[idx];
        if (i) ser_putc(',');
        ser_write("{\"seq\":"); ag_u(r->seq);
        ser_write(",\"method\":"); ag_jstr(r->method);
        ser_write(",\"ok\":"); ag_i(r->ok);
        ser_write(",\"synth\":"); ag_i(r->synth);
        ser_putc('}');
    }
    ser_write("]}}\n");
}

static void ag_estop(const char *why) {
    ag_enabled = 0;
    ser_write("AGENTD:estop by="); ser_write(why); ser_write("\n");
    ag_audit_add("bridge.estop", 1, 0);
}

/* ---- 分发 ---------------------------------------------------------------- */

static int ag_dispatch(const char *line) {
    const char *p = ag_ws(line);
    long id = 0;
    char method[24];
    const char *iv;
    if (*p != '{') return 0;
    iv = ag_val(p, "id");
    if (iv) {
        if (*iv == '"') id = (long)ag_int(iv + 1, 0);
        else id = (long)ag_int(iv, 0);
    }
    if (!ag_str(ag_val(p, "method"), method, sizeof(method))) {
        ag_err(id, -32600, "missing method");
        ag_audit_add("?", 0, 0);
        return 0;
    }
    /* 控制类：禁用态也受理 */
    if (ag_seq(method, "ping")) {
        ag_reply_head(id);
        ser_write("{\"pong\":1,\"version\":"); ag_jstr(CATOS_VERSION);
        ser_write(",\"enabled\":"); ag_i(ag_enabled);
        ser_write("}"); ag_end();
        ag_audit_add("ping", 1, 0);
        return 0;
    }
    if (ag_seq(method, "bridge.status")) { ag_do_status(id); ag_audit_add(method, 1, 0); return 0; }
    if (ag_seq(method, "bridge.audit"))  { ag_do_audit(id);  ag_audit_add(method, 1, 0); return 0; }
    if (ag_seq(method, "bridge.enable")) {
        int en = 1;
        const char *pv = ag_val(p, "params");
        if (pv) { const char *v = ag_val(pv, "enable"); if (v) en = ag_int(v, 1) ? 1 : 0; }
        ag_enabled = en ? 1 : 0;
        ser_write("AGENTD:bridge enabled="); ag_i(ag_enabled); ser_write("\n");
        ag_reply_head(id); ser_write("{\"enabled\":"); ag_i(ag_enabled); ser_write("}"); ag_end();
        ag_audit_add(method, 1, 0);
        return 0;
    }
    if (ag_seq(method, "bridge.disable")) {
        ag_enabled = 0;
        ser_write("AGENTD:bridge enabled=0\n");
        ag_reply_head(id); ser_write("{\"enabled\":0}"); ag_end();
        ag_audit_add(method, 1, 0);
        return 0;
    }
    if (ag_seq(method, "bridge.estop")) {
        ag_estop("rpc");
        ag_reply_head(id); ser_write("{\"enabled\":0,\"estop\":true}"); ag_end();
        return 0;
    }
    if (!ag_enabled) {
        ag_err(id, -32001, "bridge disabled (estop or bridge.disable)");
        ag_audit_add(method, 0, 0);
        return 0;
    }
    {
        const char *pv = ag_val(p, "params");
        if (ag_seq(method, "screen.capture")) { ag_do_capture(id, pv); ag_audit_add(method, 1, 0); return 0; }
        if (ag_seq(method, "input.mouse"))    { ag_do_mouse(id, p); return 0; }
        if (ag_seq(method, "input.key"))      { ag_do_key(id, p); return 0; }
        if (ag_seq(method, "window.list"))    { ag_do_winlist(id); ag_audit_add(method, 1, 0); return 0; }
        if (ag_seq(method, "app.launch"))     { ag_do_launch(id, p); return 0; }
        if (ag_seq(method, "wait"))           { ag_do_wait(id, p); return 0; }
    }
    ag_err(id, -32601, "method not found");
    ag_audit_add(method, 0, 0);
    return 0;
}

/* ---- 轮询入口 ------------------------------------------------------------ */

/* 读串口 RX（不派发新请求，wait 期间用：先收字节，派发由下一拍 agent_poll 完成）。
 * M1 简化：wait 期间只收行缓冲，不嵌套派发。 */
void agent_poll_quiet(void) {
    for (int i = 0; i < 32; i++) {
        int c = ser_try_getc();
        if (c < 0) break;
        if (c == '\r') continue;
        if (c == '\n') {
            ag_line[ag_len] = 0;
            if (ag_len > 0) ag_dispatch(ag_line);
            ag_len = 0;
            continue;
        }
        if (ag_len < AG_MAX_LINE - 1) ag_line[ag_len++] = (char)c;
        else ag_len = 0;
    }
}

/* 桌面单拍（gui_idle_step）每拍调用：急停热键 + 串口行收集/派发。 */
void agent_poll(void) {
    if (kb_estop_requested()) ag_estop("hotkey");
    for (int i = 0; i < 64; i++) {
        int c = ser_try_getc();
        if (c < 0) break;
        if (c == '\r') continue;
        if (c == '\n') {
            ag_line[ag_len] = 0;
            if (ag_len > 0) ag_dispatch(ag_line);
            ag_len = 0;
            continue;
        }
        if (ag_len < AG_MAX_LINE - 1) ag_line[ag_len++] = (char)c;
        else ag_len = 0;
    }
}

int agent_enabled_get(void) { return ag_enabled; }