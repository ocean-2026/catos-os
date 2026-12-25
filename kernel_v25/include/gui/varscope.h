#ifndef CATOS_GUI_VARSCOPE_H
#define CATOS_GUI_VARSCOPE_H

/*
 * varscope.h -- 作用域语义变量解析（阶段一纯函数切片，规格见
 * docs/developer/93-设计规格/gui/block-vars-and-relations-2026-12-25.md）。
 *
 * 本模块不依赖内核任何状态：变量表以不可变快照传入，解析沿父链查找，
 * 支持 var(--name, fallback) 引用、嵌套引用与循环保护。可被内核布局路径
 * 与宿主单测共同编译。
 *
 * 类型第一阶段固定四类；值以字符串形态保存，消费点按类型解释。
 */
#include <stdint.h>

enum {
    VS_COLOR = 0,
    VS_SPACE,
    VS_RADIUS,
    VS_FONT
};

typedef struct {
    char    name[24];      /* 不含 "--" 前缀；[a-z0-9-] */
    uint8_t type;          /* VS_* */
    char    value[32];     /* 字面量，或 "var(--x, ...)" 引用 */
} vs_var_t;

typedef struct vs_scope {
    const struct vs_scope *parent;   /* 父作用域，可空 */
    const vs_var_t       *vars;
    int                   nvars;
} vs_scope_t;

#define VS_MAX_DEPTH 8

/* 按名称沿父链查找变量；返回指针，未找到返回 0。 */
const vs_var_t *vs_lookup(const vs_scope_t *sc, const char *name);

/* 解析一个取值表达式：
 *   - 字面量（如 "#2A2A34"、"8"、"pill"、"body"）：原样拷出；
 *   - "var(--name)" / "var(--name, fallback)"：沿父链解析，未定义用 fallback；
 *   - 引用可嵌套；链长超过 VS_MAX_DEPTH 或成环返回 -1。
 * out_type 可空；成功返回 0，失败返回 -1（未定义且无 fallback / 环 / 缓冲不足）。
 */
int vs_resolve(const vs_scope_t *sc, const char *expr,
               uint8_t *out_type, char *out, int outsz);

#endif /* CATOS_GUI_VARSCOPE_H */
