# 006 验证结果：**假设被推翻**（2026-12-07 17:1x–17:4x）

## 做了什么
`006-decl-split.patch`（`cc.c:696` `int n=slen(in), i=0;` 拆成两句）落地 → `build.sh`（kernel sha `59227bca…`）→ 单实例 QEMU 一次启动：stage1 出 CC2，再用 CC2 编 67 B / 38 B / 314 B 三个极小源。

## 判据（写死的）
- 成立：`pp_len>0` 且 `g_ntok>0`
- 推翻：仍 `0 tokens`

## 结果：**推翻**
```
s2_t1_noinclude  67 bytes,  0 tokens  → page fault eip=0x02018eaf cr2=0x0
s2_t3_define     38 bytes,  0 tokens  → page fault eip=0x02018eaf cr2=0x0
s2_t4_line_scan 314 bytes,  0 tokens  → page fault eip=0x02018eaf cr2=0x0
s2_t2_include    58 bytes  → cc: preprocess: include not found（指令通路正常）
```
CC2 的代码 119,171 B / data 88,154 B / image 207,349 B，与 006 之前**完全一致** → 说明 cc 对"多声明符初始化"生成的代码本来就相同，该语法不是根因。

## 追加取到的新事实（run2，临时打点后已回退）
循环**确实在执行**且行边界正确：
```
stage1(cc.ce): L i=0 e=2 / L i=3 e=60 / L i=61 e=107
stage2(CC2)  : L i=0 e=33 / L i=34 e=66        (T1.C)
```
→ 行扫描（`cc.c:697-699`）没问题，`i` 也在前进；但输出仍是 0 字节。

## 因此收窄到"写不进去"
`pp_expand_line` → `pp_putc`（`cc.c:654-658`）：
```
if (*o >= cap) { err_set("preprocess buffer full"); return; }   // cc.c:655 静默早退
out[*o] = (char)c; (*o)++;
```
`*o` 若在 CC2 里读到 ≥cap 的垃圾值，就**每次静默早退**：缓冲区一个字节不写、`o` 不增、最后 `*olen=o=0`、也没有任何提示——与观测完全一致。下一步就查这个解引用：`&o`（`uint32_t` 局部）传参后在 CC2 侧的地址/取值是否正确。
