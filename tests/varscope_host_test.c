/* varscope_host_test.c -- 作用域变量解析纯函数宿主单测。
 * 用法：sh tests/varscope_host_test.sh；RC 0 全过，1 有用例失败。
 * 判据与 docs/developer/93-设计规格/gui/block-vars-and-relations-2026-12-25.md 一致。
 */
#include <stdio.h>
#include <string.h>
#include "gui/varscope.h"

static int g_fail, g_pass;

static void expect(int cond, const char *name, const char *detail) {
    if (cond) { g_pass++; printf("PASS %s\n", name); }
    else      { g_fail++; printf("FAIL %s%s%s\n", name, detail && detail[0] ? " :: " : "", detail ? detail : ""); }
}

static int resolve(const vs_scope_t *sc, const char *expr, uint8_t *type, char *out, int sz) {
    return vs_resolve(sc, expr, type, out, sz);
}

int main(void) {
    /* 祖：bg 主题色 + gap 间距 */
    const vs_var_t g_vars[] = {
        { "bg",   VS_COLOR, "#1E1E26" },
        { "gap",  VS_SPACE, "8" },
    };
    vs_scope_t grand = { 0, g_vars, 2 };

    /* 父：覆写 bg，继承 gap */
    const vs_var_t p_vars[] = {
        { "bg",   VS_COLOR, "#2A2A34" },
    };
    vs_scope_t parent = { &grand, p_vars, 1 };

    /* 子：panel 引用父链 bg */
    const vs_var_t c_vars[] = {
        { "panel", VS_COLOR, "var(--bg, #000000)" },
    };
    vs_scope_t child = { &parent, c_vars, 1 };

    char buf[40]; uint8_t ty; int rc;

    /* 1. 字面量透传 */
    rc = resolve(&child, "#3A3A48", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "#3A3A48") == 0, "literal color", buf);

    /* 2. 本作用域变量 */
    rc = resolve(&child, "var(--panel)", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "#2A2A34") == 0 && ty == VS_COLOR, "own-scope var", buf);

    /* 3. 沿父链继承（父覆写 bg，子取父值） */
    rc = resolve(&child, "var(--bg)", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "#2A2A34") == 0, "inherited override", buf);

    /* 4. 继承祖级未覆写项 */
    rc = resolve(&child, "var(--gap)", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "8") == 0 && ty == VS_SPACE, "inherited grandparent", buf);

    /* 5. 未定义 + fallback */
    rc = resolve(&child, "var(--nope, #ABCDEF)", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "#ABCDEF") == 0, "fallback literal", buf);

    /* 6. 未定义且无 fallback → -1 */
    rc = resolve(&child, "var(--nope)", &ty, buf, sizeof(buf));
    expect(rc == -1, "undefined no fallback", "");

    /* 7. 成环：a -> b -> a */
    const vs_var_t cyc[] = {
        { "a", VS_COLOR, "var(--b)" },
        { "b", VS_COLOR, "var(--a)" },
    };
    vs_scope_t cyc_scope = { 0, cyc, 2 };
    rc = resolve(&cyc_scope, "var(--a)", &ty, buf, sizeof(buf));
    expect(rc == -1, "cycle detected", "");

    /* 8. 嵌套 fallback：x 引用未定义的 y，回退字面量 */
    const vs_var_t nx[] = {
        { "x", VS_COLOR, "var(--y, #111111)" },
    };
    vs_scope_t nx_scope = { 0, nx, 1 };
    rc = resolve(&nx_scope, "var(--x)", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "#111111") == 0, "nested fallback", buf);

    /* 9. 跨级链：子引用祖级未被父覆写的项（gap）已在 4 覆盖；再查祖 bg 直连父链外 */
    rc = resolve(&parent, "var(--bg)", &ty, buf, sizeof(buf));
    expect(rc == 0 && strcmp(buf, "#2A2A34") == 0, "parent own var", buf);

    printf("\n%d pass, %d fail\n", g_pass, g_fail);
    return g_fail ? 1 : 0;
}
