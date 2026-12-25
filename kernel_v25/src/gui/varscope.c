/*
 * varscope.c -- 作用域语义变量解析纯函数（见 gui/varscope.h）。
 * 无内核依赖；宿主单测与内核布局路径共用。
 */
#include "gui/varscope.h"
#include <string.h>

static const char *skip_ws(const char *s) {
    while (*s == ' ' || *s == '\t') s++;
    return s;
}

static int name_eq(const char *a, const char *b) {
    return strncmp(a, b, 23) == 0 && (a[23] == 0 || b[23] == 0);
}

const vs_var_t *vs_lookup(const vs_scope_t *sc, const char *name) {
    for (const vs_scope_t *s = sc; s; s = s->parent) {
        for (int i = 0; i < s->nvars; i++) {
            if (name_eq(s->vars[i].name, name)) return &s->vars[i];
        }
    }
    return 0;
}

static int copy_lit(char *out, int outsz, const char *s, int len) {
    if (len >= outsz) return -1;
    memcpy(out, s, (size_t)len);
    out[len] = 0;
    return 0;
}

/* 从 inner（不含外层括号）里取出变量名与 fallback 子串。
 * name_out 指向 inner 内名字起点；*name_len 为长度；fallback_out 可空。 */
static void split_var(const char *inner, const char **name_out, int *name_len,
                      const char **fb_out, int *fb_len) {
    const char *p = skip_ws(inner);
    if (p[0] == '-' && p[1] == '-') p += 2;       /* 跳过 "--" */
    const char *ns = p;
    while (*p && *p != ',' && *p != ' ' && *p != ')') p++;
    *name_out = ns;
    *name_len = (int)(p - ns);
    if (fb_out) {
        if (*p == ',') {
            p = skip_ws(p + 1);
            const char *fs = p;
            while (*p && *p != ')') p++;
            *fb_out = fs;
            *fb_len = (int)(p - fs);
        } else {
            *fb_out = 0;
            *fb_len = 0;
        }
    }
}

typedef struct {
    char names[VS_MAX_DEPTH][24];
    int  n;
} vs_chain_t;

static int chain_has(vs_chain_t *c, const char *name, int len) {
    for (int i = 0; i < c->n; i++) {
        if ((int)strlen(c->names[i]) == len && strncmp(c->names[i], name, (size_t)len) == 0)
            return 1;
    }
    return 0;
}

static int resolve_r(const vs_scope_t *sc, const char *expr, vs_chain_t *chain,
                     uint8_t *out_type, char *out, int outsz) {
    expr = skip_ws(expr);
    if (strncmp(expr, "var(", 4) != 0) {
        return copy_lit(out, outsz, expr, (int)strlen(expr));
    }

    const char *open = expr + 4;
    const char *close = strchr(open, ')');
    if (!close) return -1;

    const char *name_p; int name_len;
    const char *fb_p;   int fb_len;
    split_var(open, &name_p, &name_len, &fb_p, &fb_len);
    if (name_len <= 0 || name_len >= 23) return -1;

    char name[24];
    if (copy_lit(name, sizeof(name), name_p, name_len) != 0) return -1;

    if (chain_has(chain, name_p, name_len)) return -1;   /* 成环 */

    const vs_var_t *v = vs_lookup(sc, name);
    if (!v) {
        if (!fb_p) return -1;                            /* 未定义且无 fallback */
        char fb[32];
        if (copy_lit(fb, sizeof(fb), fb_p, fb_len) != 0) return -1;
        return resolve_r(sc, fb, chain, out_type, out, outsz);
    }

    if (chain->n >= VS_MAX_DEPTH) return -1;
    memcpy(chain->names[chain->n], v->name, 23);
    chain->names[chain->n][23] = 0;
    chain->n++;

    if (out_type) *out_type = v->type;
    return resolve_r(sc, v->value, chain, out_type, out, outsz);
}

int vs_resolve(const vs_scope_t *sc, const char *expr,
               uint8_t *out_type, char *out, int outsz) {
    if (!expr || !out || outsz <= 0) return -1;
    vs_chain_t chain;
    chain.n = 0;
    return resolve_r(sc, expr, &chain, out_type, out, outsz);
}
