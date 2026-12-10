/* preview_mode_host_test.c -- T-32 预览模式判定契约的宿主侧单测。
 *
 * 只编译 src/boot_mode.c 的纯逻辑（-DCATOS_HOST_TEST 关掉内核串口），
 * 不依赖内核、不启 QEMU。判据必须与
 * docs/developer/93-设计规格/kernel/预览模式-引导源与只读判定契约-2026-12-10.md 一致。
 *
 * 用法：sh tests/preview_mode_host_test.sh
 * RC：0 全过；1 有用例失败。
 */
#include <stdio.h>
#include <string.h>

#include "boot_mode.h"

static int g_fail;
static int g_pass;

static void expect(int cond, const char *name, const char *detail) {
    if (cond) {
        g_pass++;
        printf("PASS %s\n", name);
    } else {
        g_fail++;
        printf("FAIL %s%s%s\n", name,
               detail && detail[0] ? " :: " : "",
               detail ? detail : "");
    }
}

static void case_mode(const char *name, uint32_t magic, int has_cmd,
                      const char *cmd, int has_dev, uint32_t dev,
                      int want_mode, const char *want_reason) {
    char reason[64];
    int m = boot_mode_classify(magic, has_cmd, cmd, has_dev, dev,
                               reason, (int)sizeof(reason));
    char buf[160];
    snprintf(buf, sizeof(buf), "mode=%d reason=%s", m, reason);
    int ok = (m == want_mode) && (strcmp(reason, want_reason) == 0);
    expect(ok, name, ok ? "" : buf);
}

int main(void) {
    /* 1. 显式参数优先 */
    case_mode("cmdline preview", BOOT_MB1_MAGIC, 1, "catos.mode=preview",
              1, 0x80, BOOT_MODE_PREVIEW, "cmdline:catos.mode=preview");
    case_mode("cmdline full beats disk-device probe", BOOT_MB1_MAGIC, 1,
              "quiet catos.mode=full splash", 1, 0x9F,
              BOOT_MODE_FULL, "cmdline:catos.mode=full");
    case_mode("cmdline preview with tab separators", BOOT_MB1_MAGIC, 1,
              "a=1\tcatos.mode=preview\tb=2", 1, 0x80,
              BOOT_MODE_PREVIEW, "cmdline:catos.mode=preview");

    /* 2. 非法值 = 只读兜底 */
    case_mode("invalid value -> preview", BOOT_MB1_MAGIC, 1,
              "catos.mode=bogus", 1, 0x80,
              BOOT_MODE_PREVIEW, "cmdline-invalid:bogus");
    case_mode("empty value -> preview", BOOT_MB1_MAGIC, 1,
              "catos.mode=", 1, 0x80,
              BOOT_MODE_PREVIEW, "cmdline-invalid:");
    case_mode("value sanitized (no spaces)", BOOT_MB1_MAGIC, 1,
              "catos.mode=pre view", 1, 0x80,
              BOOT_MODE_PREVIEW, "cmdline-invalid:pre");

    /* 3. 无参数按 boot_device */
    case_mode("no cmdline, CD bootdev 0x9f -> preview", BOOT_MB1_MAGIC, 1,
              "quiet", 1, 0x9F, BOOT_MODE_PREVIEW, "bootdev:0x9f");
    case_mode("no cmdline, El Torito 0xe0 -> preview", BOOT_MB1_MAGIC, 1,
              "", 1, 0xE0, BOOT_MODE_PREVIEW, "bootdev:0xe0");
    case_mode("no cmdline, first hard disk 0x80 -> full", BOOT_MB1_MAGIC, 1,
              "", 1, 0x80, BOOT_MODE_FULL, "bootdev:0x80");
    case_mode("no cmdline, second hard disk 0x81 -> full", BOOT_MB1_MAGIC, 1,
              "", 1, 0x81, BOOT_MODE_FULL, "bootdev:0x81");

    /* 4. 来源不明 / 非 Multiboot */
    case_mode("no cmdline, no bootdev -> preview", BOOT_MB1_MAGIC, 0, "",
              0, 0, BOOT_MODE_PREVIEW, "unknown-source");
    case_mode("non-multiboot loader -> full (disk stage1/stage2)", 0,
              0, "", 0, 0, BOOT_MODE_FULL, "no-mb-info");
    case_mode("bad magic ignores cmdline", 0xDEADBEEF, 1,
              "catos.mode=preview", 1, 0x9F, BOOT_MODE_FULL, "no-mb-info");

    /* 5. token 边界：不能把 xcatos.mode= / catos.mode2= 当命中 */
    {
        char v[24];
        expect(boot_mode_token("xcatos.mode=preview", "catos.mode", v, sizeof(v)) == 0,
               "token rejects prefixed key", "");
        expect(boot_mode_token("catos.mode2=preview", "catos.mode", v, sizeof(v)) == 0,
               "token rejects suffixed key", "");
        int hit = boot_mode_token("foo=bar catos.mode=full", "catos.mode", v, sizeof(v));
        expect(hit == 1 && strcmp(v, "full") == 0, "token finds exact key", v);
        hit = boot_mode_token("foo=bar", "catos.mode", v, sizeof(v));
        expect(hit == 0, "token misses absent key", "");
    }

    printf("\nSUMMARY pass=%d fail=%d\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
