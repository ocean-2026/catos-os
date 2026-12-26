#ifndef KEYBOARD_H
#define KEYBOARD_H

#include <stdint.h>

#define KB_BUF 256

/* Special keys returned by kb_getkey (all > 0xFF so they never collide
 * with ASCII).  Used by the nano-style editor. */
#define KB_UP      0x100
#define KB_DOWN    0x101
#define KB_LEFT    0x102
#define KB_RIGHT   0x103
#define KB_HOME    0x104
#define KB_END     0x105
#define KB_DEL     0x106
#define KB_INS     0x107
#define KB_PGUP    0x108
#define KB_PGDN    0x109
#define KB_F1      0x110
#define KB_F2      0x111
#define KB_F3      0x112
#define KB_F4      0x113
#define KB_F5      0x114
#define KB_F6      0x115
#define KB_F7      0x116
#define KB_F8      0x117
#define KB_F9      0x118
#define KB_F10     0x119
#define KB_F11     0x11A
#define KB_F12     0x11B
/* v2.21 T51: Ctrl+E0-arrow combinations.  Plain arrows drive history and
 * cursor movement in the line editor; Ctrl+Up/Down drive console
 * scrollback.  They are distinct codes so no modifier state leaks out of
 * kb_getkey() into callers. */
#define KB_CTRL_UP    0x120
#define KB_CTRL_DOWN  0x121
#define KB_CTRL_LEFT  0x122
#define KB_CTRL_RIGHT 0x123
#define KB_CTRL_PGUP  0x124
#define KB_CTRL_PGDN  0x125
#define KB_TAB        0x110
#define KB_CTRL_C     0x03   /* v2.28: ^C -- kb_readline cancels, ret 2 */
#define KB_CTRL_Z     0x1A   /* v2.60: ^Z -- suspend foreground job to bg */
/* v2.62: double-tap Shift toggles the pinyin IME (F2 still works).
 * Emitted by kb_getkey()/kb_getkey_timed() on the second Shift make within
 * IME_SHIFT_DBL_TICKS; never collides with ASCII or other special keys. */
#define KB_IME_TOGGLE 0x126

void kb_init(void);
void kb_irq(void);            /* PS/2 IRQ1: enqueue scancodes, wake waiters */
void kbd_feed_byte(uint8_t sc);/* v2.57: shared enqueue (PS/2 + aux routing) */
void kbd_feed_byte_synth(uint8_t sc); /* v2.96: agent bridge synthetic scancode (tagged) */
int  kb_last_key_synth(void);   /* v2.96: last decoded key came from the bridge */
int  kb_estop_requested(void);  /* v2.96: Ctrl+Alt+X 急停热键（读即清） */
void kb_usb_feed(uint8_t sc); /* USB HID: set-1 scancode from usb_uhci.c   */
int  kb_peek(void);           /* non-blocking: a scancode is pending */
int  kb_alt(void);            /* v2.83: 1 = Alt 按住（只读，菜单加速键） */
int  kb_shift(void);          /* v2.93: 1 = Shift 按住（只读，Shift+Tab 反向遍历） */
int  kb_key_pending(void);    /* v2.76: true only for a real make code */
int  kb_getkey_timed(uint32_t ticks);  /* real key within N ticks, else -1 */
/* Blocking: returns one key as either an ASCII code (0..255, Ctrl+letter
 * comes back as ^A..^Z i.e. 0x01..0x1A) or one of the KB_* special codes. */
int  kb_getkey(void);
/* SAK (Ctrl+Alt+Del) request flag, raised at the scancode layer and
 * swallowed there.  `sak_requested()` consumes and clears the flag. */
int  sak_requested(void);
void sak_request_clear(void);
/* v2.28: TAB completion hook.  The shell registers a completer; the line
 * editor calls it on TAB with the full draft line and the cursor offset.
 * Return 1 when `out` holds a replacement line (cursor follows the new
 * end), 0 for no change; a non-empty `bar` is painted on the row below
 * the input line (candidate list). */
typedef int (*rl_complete_fn)(const char *line, int cur,
                              char out[KB_BUF], char bar[160]);
void kb_set_completer(rl_complete_fn fn);
int  kb_hist_count(void);              /* v2.31: history listing */
const char *kb_hist_get(int i);        /* 0 = oldest */
/* Line mode used by the shell: echoes input, returns 1 on Enter with the
 * line copied into buf (NUL-terminated, max len-1 chars); returns 2 on
 * Ctrl+C (line cancelled, buf cleared). */
int  kb_readline(char *buf, int len);
/* T52: same line reader but every printable key echoes '*' instead of the
 * character -- for password entry.  Backspace erases one star. */
int  kb_readline_masked(char *buf, int len);

#endif
