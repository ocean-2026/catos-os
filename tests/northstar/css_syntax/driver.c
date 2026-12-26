/* driver.c -- semantic self-test for the lifted css_syntax module.
 * exit 42 when all assertions hold; 91..100 identify the failing check.
 * Names are the short forms used after the build.sh mechanical rename.
 * Our own test code; no upstream test content copied.
 */
#include <string.h>

int ce_main(int argc, char **argv)
{
    GPtrArray *arr;
    ns_css_component *c;
    gboolean valid;
    char *r;
    char term;
    const char *end;

    (void)argc;
    (void)argv;

    /* 1: a simple declaration parses valid. */
    if (!ns_css_value_valid("color: red")) return 91;

    /* 2: a stray closing bracket is invalid. */
    if (ns_css_value_valid(")")) return 92;

    /* 3: balanced block is self-contained; an open block is not. */
    if (!ns_css_self_contained("div { color: red; }", strlen("div { color: red; }"))) return 93;
    if (ns_css_self_contained("div {", strlen("div {"))) return 94;

    /* 4: "12px" parses as one DIMENSION component, number 12. */
    arr = ns_css_values_parse("12px", 4, &valid);
    if (!valid) return 95;
    if (arr->len != 1) return 96;
    c = (ns_css_component *)arr->pdata[0];
    if (c->type != NCC_DIMENSION) return 97;
    if (c->number != 12.0) return 98;
    g_ptr_array_free(arr, 1);

    /* 5: comment stripping removes the comment markers. */
    r = ns_css_strip_comments("a /* x */ b");
    if (strstr(r, "*") != 0) return 99;
    g_free(r);

    /* 6: scan stops at the first top-level terminator. */
    {
        const char *s = "a; b";
        end = s + strlen(s);
        ns_css_syntax_scan(s, end, ";", &term);
    }
    if (term != ';') return 100;

    return 42;
}
