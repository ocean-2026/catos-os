/*
 * ro_mode.c -- 只读会话（预览模式）闸门。
 *
 * 合流后的分工（T-31 安装线 + T-32 预览线）：
 *   boot_mode  —— 唯一的“我在什么模式下启动”判定（Multiboot 命令行 /
 *                 boot_device / 自有 stage2 magic），内核入口最早期定模式。
 *   ro_mode    —— 面向写入口的只读谓词：默认跟随 boot_mode，另给
 *                 `preview on|off` 留一个运行时覆盖位（排障/取证用）。
 *
 * 因此 ISO 的「试用」条目（GRUB 传 catos.mode=preview）与「安装」条目
 * （catos.mode=full，或硬盘 stage1/stage2 的 CAT1 magic）都只在一处判定，
 * 不会出现两套闸门各说各话。
 */
#include "ro_mode.h"
#include "boot_mode.h"
#include "vga.h"

extern void ser_write(const char *s);

/* -1 = 跟随 boot_mode；0/1 = `preview on|off` 的运行时覆盖。 */
static int g_override = -1;

const char *ro_mode_banner(void) {
    return "预览模式：只读体验，改动不会写盘 / preview: read-only";
}

void ro_mode_init(void) {
    /* boot_mode_init() 已在 kernel_main 最前面跑过；这里只把结论打到串口，
     * 让 ROMODE: 行与 PREVIEW:mode= 行能互相印证。 */
    ser_write("ROMODE:");
    ser_write(ro_mode_active() ? "preview-on (writes blocked)" : "off");
    ser_write(ro_mode_active()
                  ? " -- save/settings/install/useradd will be refused\n"
                  : "\n");
    /* 注意：ro_mode_init() 在 vga_init() 之前跑（模式判定必须最早），
     * 这里只能打串口；给用户看的横幅在 shell/GUI 起来之后再画。
     * （2026-12-10 合并轮实测：此处 vga_write 会在 preview 引导时把
     * 内核卡死在 vga 未初始化状态，只剩 4 行串口。） */
}

int ro_mode_active(void) {
    if (g_override >= 0) return g_override;
    return boot_mode_is_preview();
}

void ro_mode_set(int on) {
    g_override = on ? 1 : 0;
    vga_write(g_override ? "preview: on (read-only, writes blocked)\n"
                         : "preview: off (writes allowed)\n");
    ser_write(g_override ? "ROMODE:set on\n" : "ROMODE:set off\n");
}

void ro_mode_notice(const char *what) {
    /* 与 ro_mode_block 的区别：这里不是"想写被拦"，而是"这个动作只存在于
     * 安装态"。用户点 .catpkg 时给这句话，比"写入已拦截"准确。 */
    vga_write("preview mode: install/enrol actions need the installed system\n");
    vga_write("  预览模式：该操作只在硬盘安装态可用，安装介质上不会落盘\n");
    ser_write("ROMODE:note ");
    ser_write(what ? what : "note");
    ser_write("\n");
}

void ro_mode_block(const char *what) {
    vga_write("preview mode: write blocked -- ");
    vga_write(what ? what : "write");
    vga_write("\n  预览模式：已拦截，未写入磁盘；关闭预览（preview off）后重试\n");
    ser_write("ROMODE:block ");
    ser_write(what ? what : "write");
    ser_write("\n");
}
