# CC2（md5 `25b5164d…`）里 `pp_expand_line` / `pp_putc` 两处调用点的静态核对

对象：`artifacts/cc-bootstrap/R16/g1/cc2.ce`，`objdump -D -b binary -m i386 --adjust-vma=0x2000000`。
函数边界由"`push %ebp` + `mov %esp,%ebp`"成对识别，共 134 个函数。
- `pp_expand_line` 起点 **0x2006863**（由 `pp_putc` 调用点 0x200694d 归属得到）
- `pp_process` 起点 **0x2007221**（frame 3371 条指令）
- `pp_expand_line` 的调用者只有两处：0x20070b4（自身递归，宏展开）、**0x2009a3a**（在 pp_process 内）

## 调用点 A：0x2009a3a（`pp_expand_line(in+i, e-i, out, &o, ocap)`）
五次 `push` 后两次 `xchg` 式交换，最终栈顺序（自顶向下）：
| 实参 | 来源指令 | 槽 |
|---|---|---|
| line | `0x2009a03` 计算 `in+i` | — |
| len  | `0x2009a00` 计算 `e-i` | — |
| out  | `0x2009a01 lea 0x10(%ebp); mov (%eax)` | pp_process 的 `out` |
| o    | `0x2009a0a lea -0x1c(%ebp)` | pp_process 局部 `uint32_t o` |
| cap  | `0x2009a11 lea 0x1c(%ebp); mov (%eax)` | pp_process 的 `ocap` |

## 调用点 B：0x2009a84（`pp_putc('\n', out, &o, ocap)`）
| 实参 | 来源 |
|---|---|
| c=0x0a | `0x2009a45 mov $0xa,%eax` |
| out | `0x2009a4b lea 0x10(%ebp)` |
| o | `0x2009a54 lea -0x1c(%ebp)` |
| cap | `0x2009a5b lea 0x1c(%ebp)` |

## 结论
**两处调用点的实参传递在 CC2 里都是正确的**（`out`/`&o`/`ocap` 取的正是 pp_process 的形参与局部，没有错位）。
所以若 009 实测 `cap=139264`、`out=35,822,120`、`*o=0` 全部正常，则"实参传递错"这条也死，故障只能在 `pp_expand_line` 函数体内部（循环条件 / `pp_ident` / 宏路径 / 首个 `pp_putc` 之前的路径）。

`*olen = o` 的写回点：`0x2009ab3 lea 0x14(%ebp)`（与 `o` 同用 `-0x1c(%ebp)`），未发现第二套 `o` 槽。
