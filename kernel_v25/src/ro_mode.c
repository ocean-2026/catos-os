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

void ro_mode_notice_account(const char *what) {
    /* 账户库 /etc/passwd 只存在于已安装卷上。这里不能说"关掉预览再试"：
     * ISO 会话无论怎么切都不会把账户留下，正确答案是"装到硬盘后再来"。
     * 与 ro_mode_block 分开，避免把"没写"说成"写被拦"。 */
    vga_write("preview mode: the account database lives on the installed system\n");
    vga_write("  预览模式：账户只在硬盘安装态保存，本次体验不会创建或修改用户\n");
    vga_write("  （安装到硬盘后，在完整系统里执行同样的命令即可生效）\n");
    ser_write("ROMODE:note account ");
    ser_write(what ? what : "account");
    ser_write("\n");
    /* 串口留一条机器可判的行：VGA 文案人读、这条给回归/探针读。
     * ISO 会话的 /etc 在内存盘上，事后搜 ATA 镜像搜不到任何东西，
     * 所以"确实没建"只能由内核自己声明。 */
    ser_write("ACCT:preview-block\n");
}

void ro_mode_notice_install(const char *what) {
    /* 安装器不是"写一个文件"，是整个盘重写：预览态不能跑，也不能说"关掉预览
     * 再试"——关掉预览的 ISO 会话仍会重写目标盘。正确动作是从启动菜单选
     * 「安装 CatOS」。已装盘上再点它则应说明"无需安装"。 */
    if (ro_mode_active()) {
        vga_write("preview mode: the installer rewrites a whole disk, so it does not run here\n");
        vga_write("  预览模式：安装器会重写目标硬盘，试用态不执行\n");
        vga_write("  要安装请重启，在启动菜单选择「安装 CatOS」\n");
        ser_write("ROMODE:note install ");
        ser_write(what ? what : "install");
        ser_write("\n");
        ser_write("INSTALL:preview-block\n");
        return;
    }
    /* 完整态下不要武断说"已安装"：ISO 的「安装(full)」条目也是 full，
     * 只是盘上还没系统。所以给条件式说明，两种情形都成立。 */
    vga_write("full mode: the installer runs from the install boot entry\n");
    vga_write("  完整态：安装器由启动菜单的「安装 CatOS」条目执行\n");
    vga_write("  已是硬盘安装态则无需再装；要重装请从安装介质启动\n");
    ser_write("ROMODE:note install full\n");
    ser_write("INSTALL:full\n");
}

void ro_mode_block(const char *what) {    vga_write("preview mode: write blocked -- ");
    vga_write(what ? what : "write");
    vga_write("\n  预览模式：已拦截，未写入磁盘；关闭预览（preview off）后重试\n");
    ser_write("ROMODE:block ");
    ser_write(what ? what : "write");
    ser_write("\n");
}
