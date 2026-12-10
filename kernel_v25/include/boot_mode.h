#ifndef BOOT_MODE_H
#define BOOT_MODE_H

/*
 * boot_mode.h -- 引导源判定 + 全局只读契约（T-32 预览模式线）
 *
 * 契约文档：docs/developer/93-设计规格/kernel/预览模式-引导源与只读判定契约-2026-12-10.md
 *
 * 口径（用户已拍板）：
 *   ISO 只作安装介质，允许进入「预览模式」：界面可浏览可点，所有写盘操作
 *   返回只读错误并给明确提示；完整功能只在硬盘安装态。
 *
 * 判定优先级（判据必须写清，改这里先改文档）：
 *   1. 非 Multiboot 加载（mb_magic 不是 0x2BADB002）      -> FULL
 *      reason=no-mb-info
 *   2. 内核命令行显式 catos.mode=preview|full            -> 按值
 *      reason=cmdline:catos.mode=<v>
 *   3. catos.mode= 存在但值非法（含空值）                -> PREVIEW（fail-safe 只读）
 *      reason=cmdline-invalid:<sanitized>
 *   4. 无 catos.mode，但 Multiboot 提供了 boot_device：
 *        (dev & 0xF0) == 0x80（第一块 BIOS 硬盘）        -> FULL
 *        其余（CD 0x9F/0xE0、软盘 0x00、网络…）          -> PREVIEW
 *      reason=bootdev:0xNN
 *   5. 其余（Multiboot 有效但没给 boot_device）          -> PREVIEW
 *      reason=unknown-source
 *
 * ISO 侧由 GRUB 显式注入 catos.mode=preview（build/patch_work_iso.py 改写
 * 内嵌 grub.cfg），不依赖 BIOS 给 CD 的盘号；硬盘侧由安装线 loader 传
 * catos.mode=full（接口要求见契约文档 §3）。
 */

#include <stdint.h>

#define BOOT_MODE_FULL     0
#define BOOT_MODE_PREVIEW  1

#define BOOT_MB1_MAGIC     0x2BADB002u
#define BOOT_MB_FLAG_BOOTDEV 0x00000002u
#define BOOT_MB_FLAG_CMDLINE 0x00000004u

/* Multiboot 1 信息结构前半段（只读这两个字段；MB1 布局固定） */
#define BOOT_MB_OFF_BOOTDEV  12u
#define BOOT_MB_OFF_CMDLINE  16u

/* 当前启动模式：BOOT_MODE_FULL / BOOT_MODE_PREVIEW */
int boot_mode(void);
/* 便捷谓词：1 = 预览态（全局只读），0 = 完整态 */
int boot_mode_is_preview(void);
/* "full" / "preview"，用于串口探针 */
const char *boot_mode_name(void);
/* 判定依据字符串（无空格，可直接进串口一行） */
const char *boot_mode_reason(void);

/* 内核入口最早期调用：解析 Multiboot 信息、定模式并打串口一行
 * PREVIEW:mode=preview|full reason=<...> */
void boot_mode_init(uint32_t mb_magic, uint32_t mb_info);

/* ---- 纯逻辑分类器（宿主单测直接调，不碰内核全局） ----
 * mb_magic   : kernel_main 的 EAX
 * has_cmdline: Multiboot flags bit2 且指针有效
 * cmdline    : 可为 NULL
 * has_bootdev: Multiboot flags bit1
 * boot_device: BIOS 盘号（has_bootdev 为 0 时忽略）
 * 返回 BOOT_MODE_*，并把 reason 写进 reason[cap]（总是 NUL 结尾）。
 */
int boot_mode_classify(uint32_t mb_magic, int has_cmdline, const char *cmdline,
                       int has_bootdev, uint32_t boot_device,
                       char *reason, int reason_cap);

/* 在空格/制表符分隔的命令行里找 key=value；找到返回 1，并把 value 拷进
 * val（最多 cap-1 字节）。找不到返回 0。 */
int boot_mode_token(const char *cmdline, const char *key, char *val, int cap);

#endif /* BOOT_MODE_H */
