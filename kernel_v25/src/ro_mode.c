#include "ro_mode.h"
#include "bootdev.h"
#include "vga.h"

extern void ser_write(const char *s);

static int g_on = 0;
static int g_touched = 0;

const char *ro_mode_banner(void) {
    return "预览模式：只读体验，改动不会写盘 / preview: read-only";
}

void ro_mode_init(void) {
#ifdef CATOS_PREVIEW_DEFAULT
    g_on = 1;
#endif
    if (bootdev_flag("preview")) g_on = 1;
    if (bootdev_flag("full")) g_on = 0;

    ser_write("ROMODE:");
    ser_write(g_on ? "preview-on (writes blocked)" : "off");
    ser_write(g_on ? " -- save/settings/install/useradd will be refused\n" : "\n");
    if (g_on) {
        vga_write("preview mode: read-only session, disk writes are blocked\n");
        vga_write("  预览模式：界面可正常浏览与点击，保存/设置/安装/建用户均不落盘\n");
    }
}

int ro_mode_active(void) { return g_on; }

void ro_mode_set(int on) {
    g_on = on ? 1 : 0;
    g_touched = 1;
    vga_write(g_on ? "preview: on (read-only, writes blocked)\n"
                   : "preview: off (writes allowed)\n");
    ser_write(g_on ? "ROMODE:set on\n" : "ROMODE:set off\n");
}

void ro_mode_block(const char *what) {
    vga_write("preview mode: write blocked -- ");
    vga_write(what ? what : "write");
    vga_write("\n  预览模式：已拦截，未写入磁盘；关闭预览（preview off）后重试\n");
    ser_write("ROMODE:block ");
    ser_write(what ? what : "write");
    ser_write("\n");
}
