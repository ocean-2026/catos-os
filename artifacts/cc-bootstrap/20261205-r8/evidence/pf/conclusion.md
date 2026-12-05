# R8 #PF 变量级定位结论

## 故障帧（R7 一次性 QEMU monitor/串口抓取，ring3 cs=0x1b）

```
eip=0x020068b5  cr2=0x02024000
eax=0x6ec0  ecx=0x7b  edx=0x4b  ebx=0x7019
ebp=0x022ffddc  esi=0x02120010  edi=0x0201d140  esp=0x012c5634
```

故障指令 `0x68b5: movb $0xa,(%edi,%eax,1)`（追加循环写换行符）。
`cr2 = edi + eax = 0x201d140 + 0x6ec0 = 0x2024000`，即后备缓冲基址 + 下标。

## 符号对齐（`nm -n` 对带链接 VMA 的中间产物 `build/cc.exe`）

`edi=0x201d140` 精确命中符号 **`g_pp_static`**（预处理展开后备字符缓冲）：

| 项 | 值 |
|---|---|
| 符号 | `g_pp_static` |
| VA（修复前 cc.exe） | `0x201d140` |
| 声明尺寸 | `0x2000` = 8,192 B |
| 命中偏移 | `0x0`（缓冲起点） |
| 写入下标 | `0x6ec0` = 28,352 B |
| 缓冲容量 | 8,192 B |
| 越界 | `0xc5c` = **3,164 B** |

> 修复后重新链接，`g_pp_static` 排布随 g_pp scratch 计入预算而平移到 `0x201d2c0`
> （见 `nm.txt`）；对齐结论以修复前帧为准。

## 分类：(b) 定长静态/后备缓冲越界写（非 bss 计量少算）

- **不是** (a) bss/span 计量不足：bss 段按所发射内容正确计量，span `0x24000` 成立。
- **是** (b) 后备缓冲过小 + 追加路径缺有效边界检查：
  1. `g_pp`（预处理展开 scratch）在八项堆请求**之后**才分配，且此前未计入堆预算；
  2. 1 MiB 堆近满 → `api->alloc(SRC_MAX)` 失败 → 回退 8,192 B `g_pp_static`；
  3. `pp_expand_line(...)` 与换行 `pp_putc('\n',...)` 硬编码传 `cap=0xFFFFFFFF`（无界），
     后备缓冲被写穿，踩穿相邻 bss 后出映射 span，在首个未映射页 `0x2024000` 触发 #PF。

## 修法（具体到行，`kernel_v25/extapp/cc.c`）

1. **`pp_putc`（650–653）**：存储前硬检查
   `if (*o >= cap) { err_set("preprocess buffer full"); return; }`，
   越界即报错退出，不再在索引越界后仍自增写穿。
2. **`pp_process`（689–690）**：签名加 `uint32_t ocap` 形参。
3. **递归 include（749–752）**：子进程传 `sizeof(hout)`；拷贝循环加
   `if (o + ho > ocap) { err_set("include overflow"); return 0; }`。
4. **主流程（800–801）**：`pp_expand_line` / 换行 `pp_putc` 由 `0xFFFFFFFFu` 改为传 `ocap`。
5. **顶层调用（2996）**：传 `g_pp_cap`（后备/堆缓冲实际容量）。

## 复现：#PF 已消失

重建 ISO 后跑 `cc_bootstrap_driver.py`（端口 4619，stage `20261205-r8/stage`）：

- 串口/屏幕**不再出现** `page fault at eip=... cr2=0x02024000`；
- stage1 干净 `exit(1)`，诊断推进到下一道容量闸：
  先 `cc: lexer: source too complex`（token 池，已扩到 28,000），
  再 `cc: line 822: data section full`（`DATA_MAX`，按 R8 约束留 R9）。

**结论：变量 `g_pp_static`；越界 3,164 B；修法为 pp 路径全链路硬边界检查；复现确认 #PF 已消失。**
