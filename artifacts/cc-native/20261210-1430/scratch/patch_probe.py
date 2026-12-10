#!/usr/bin/env python3
import re

p = 'scratch/cc_probe.c'
src = open(p, encoding='utf-8', errors='replace').read()

# bump token budgets so the probe source itself still fits its own lexer
src = src.replace('TOK_MAX = 28500,', 'TOK_MAX = 32000,')
src = src.replace('TOK_HEAP = 28500,', 'TOK_HEAP = 32000,')
src = src.replace('SRC_MAX = 139264,', 'SRC_MAX = 150000,')
src = src.replace('#define SRC_MAX (136 * 1024)', '#define SRC_MAX (150000)')

# --- probe globals (after g_msg) ---
anchor = 'static char g_msg[64];\n'
assert src.count(anchor) == 1
globals_block = (anchor +
    '/* probe: member-lookup failure context (diagnostic only) */\n'
    'static int g_pr_line, g_pr_objst, g_pr_mnlen, g_pr_nmemb;\n'
    'static int g_pr_sst, g_pr_sarr, g_pr_ssz, g_pr_nst, g_pr_nalias;\n'
    'static char g_pr_base[29], g_pr_mn[31], g_pr_tag[25], g_pr_list[480];\n'
    'static char g_pr_stab[320], g_pr_atab[320], g_pr_ctx[64];\n')
src = src.replace(anchor, globals_block)

# --- P1: gen_lvalue struct member branch ---
p1_old = '            if (moff < 0) { err_set("no such member"); return; }\n'
p1_new = (
'            if (moff < 0) {\n'
'                { stdef_t *dd = obj_st >= 0 ? &g_st[obj_st] : 0;\n'
'                  int q, L;\n'
'                  g_pr_line = (int)g_tok[g_ti].line;\n'
'                  g_pr_objst = obj_st; g_pr_mnlen = mn->len;\n'
'                  g_pr_sst = s->stidx; g_pr_sarr = s->is_arr; g_pr_ssz = s->sz;\n'
'                  g_pr_nst = g_nst; g_pr_nalias = g_nalias;\n'
'                  sncpy(g_pr_base, s->name, 28);\n'
'                  L = mn->len; if (L > 30) L = 30;\n'
'                  sncpy(g_pr_mn, mn->sp, L); g_pr_mn[L] = 0;\n'
'                  if (dd) {\n'
'                      g_pr_nmemb = dd->nmemb; sncpy(g_pr_tag, dd->tag, 24);\n'
'                      g_pr_list[0] = 0;\n'
'                      for (q = 0; q < dd->nmemb && q < 40; q++) {\n'
'                          int off = 0;\n'
'                          while (g_pr_list[off]) off++;\n'
'                          g_pr_list[off++] = 32;\n'
'                          sncpy(g_pr_list + off, &dd->m_name[q * 16], 15);\n'
'                      }\n'
'                  }\n'
'                }\n'
'                err_set("no such member"); return; }\n')
assert src.count(p1_old) == 2
src = src.replace(p1_old, p1_new, 1)

# --- P2: call-result arrow branch ---
p2_old = '                if (moff < 0) { err_set("no such member"); return; }\n'
p2_new = (
'                if (moff < 0) {\n'
'                    { stdef_t *dd = &g_st[s->stidx];\n'
'                      int q, L;\n'
'                      g_pr_line = (int)g_tok[g_ti].line;\n'
'                      g_pr_objst = s->stidx; g_pr_mnlen = mn->len;\n'
'                      sncpy(g_pr_base, s->name, 28);\n'
'                      L = mn->len; if (L > 30) L = 30;\n'
'                      sncpy(g_pr_mn, mn->sp, L); g_pr_mn[L] = 0;\n'
'                      g_pr_nmemb = dd->nmemb; sncpy(g_pr_tag, dd->tag, 24);\n'
'                      g_pr_list[0] = 0;\n'
'                      for (q = 0; q < dd->nmemb && q < 40; q++) {\n'
'                          int off = 0;\n'
'                          while (g_pr_list[off]) off++;\n'
'                          g_pr_list[off++] = 32;\n'
'                          sncpy(g_pr_list + off, &dd->m_name[q * 16], 15);\n'
'                      }\n'
'                    }\n'
'                    err_set("no such member"); return; }\n')
assert src.count(p2_old) == 1
src = src.replace(p2_old, p2_new, 1)

# --- dump in ce_main g_err block ---
dump_anchor = '        api->write(" B\\n");\n        return 1;\n'
assert src.count(dump_anchor) == 1
dump_new = (
'        api->write(" B\\n");\n'
'        api->write("  PR line="); api->print_int(g_pr_line);\n'
'        api->write(" base="); api->write(g_pr_base);\n'
'        api->write(" obj_st="); api->print_int(g_pr_objst);\n'
'        api->write(" sst="); api->print_int(g_pr_sst);\n'
'        api->write(" sarr="); api->print_int(g_pr_sarr);\n'
'        api->write(" ssz="); api->print_int(g_pr_ssz);\n'
'        api->write(" mn.len="); api->print_int(g_pr_mnlen);\n'
'        api->write(" mn="); api->write(g_pr_mn);\n'
'        api->write(" tag="); api->write(g_pr_tag);\n'
'        api->write(" nmemb="); api->print_int(g_pr_nmemb);\n'
'        api->write(" list="); api->write(g_pr_list);\n'
'        api->write("\\n  ST:");\n'
'        { int q; for (q = 0; q < g_pr_nst; q++) {\n'
'            api->write(" ["); api->print_int(q); api->write("=");\n'
'            api->write(g_st[q].tag); api->write(",n=");\n'
'            api->print_int(g_st[q].nmemb); api->write("]"); } }\n'
'        api->write("\\n  AL:");\n'
'        { int q; for (q = 0; q < g_pr_nalias; q++) {\n'
'            api->write(" ["); api->write(g_alias[q].name);\n'
'            api->write(",sz="); api->print_int(g_alias[q].sz);\n'
'            api->write(",ptr="); api->print_int(g_alias[q].ptr);\n'
'            api->write(",st="); api->print_int(g_alias[q].stidx);\n'
'            api->write("]"); } }\n'
'        { int ln=1; char *p=g_src; char *ls=g_src;\n'
'          while (*p && ln < g_pr_line) { if (*p == 10) { ln++; ls = p + 1; } p++; }\n'
'          { int q = 0; while (*ls && *ls != 10 && q < 62) { g_pr_ctx[q++] = *ls++; }\n'
'            g_pr_ctx[q] = 0; } }\n'
'        api->write("  CTX="); api->write(g_pr_ctx); api->write("\\n");\n'
'        return 1;\n')
src = src.replace(dump_anchor, dump_new)

open(p, 'w', encoding='utf-8').write(src)
print("patched ok")
