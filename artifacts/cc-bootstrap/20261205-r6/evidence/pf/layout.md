# stage1 #PF 定位记录

## 故障样本（R5 日志，原样）
```
[task 1 'cc' killed: page fault at eip=0x020038f6 cr2=0x02024000]
```

## 静态证据（本轮从 shipped `kernel_v25/extapp/bin/cc.ce` 头 + task.c 加载器实算）

CE01 头（20 B，小端）：

| 字段 | 偏移 | 值 |
|---|---|---|
| magic | 0 | `CE01` |
| entry | 4 | 0x0 |
| bss_size | 8 | 0x14bb8 (84,920 B) |
| api_offset | 12 | 0xe608 |
| image_size | 16 | 0xe60c (58,892 B) |

加载器（`kernel_v25/src/task.c` 3830 行）：
```c
uint32_t span = (img + bss + 0xFFF) & ~0xFFFu;
for (off = 0; off < span; off += 4096) task_map_page(... USER_IMAGE_BASE + off ...);
```
- `USER_IMAGE_BASE = 0x2000000`（paging.h:90）
- `span = (0xe60c + 0x14bb8 + 0xfff) & ~0xfff = 0x24000`（144 KiB）
- 映射区间：`[0x2000000, 0x2024000)`
- 代码段 `[0x2000000, 0x200e60c)`；bss 段 `[0x200e60c, 0x20231c4)`
- **0x2024000 正是映射区间之后的第一页**（最后一页 `0x2023000–0x2023fff` 已映射）。

## 故障指令反汇编（eip 相对偏移 0x38f6，见 disasm.txt）
```
38f3: 8b 75 dc    mov   -0x24(%ebp),%esi
38f6: 88 0c 06    mov   %cl,(%esi,%eax,1)   ; 故障指令：写 [esi + eax]
38f9: 8b 07       mov   (%edi),%eax
38fb: 83 c0 01    add   $0x1,%eax
38fe: 89 07       mov   %eax,(%edi)          ; (*edi)++ 计数
3900: 39 da       cmp   %ebx,%edx
3902: 75 e4       jne   38e8                 ; 追加拷贝循环
```
寻址模式：`esi`=局部缓冲基址，`eax`=`(*edi)` 下标，`edi`=计数变量指针；典型的“向增长缓冲追加字节”循环。故障写地址 `esi+eax = 0x2024000`，即缓冲写到映射边界。

## 三问回答

### ① 这页属于谁的段？
**不属于代码、也不在已映射的 .data/.bss 内。** 代码段止于 0x200e60c，bss 尾止于 0x20231c4；cr2=0x2024000 距 bss 尾还有 0xe3c B，落在 bss 尾部之后、image 槽之外的未映射空隙。cc 运行时的源/token/代码工作集按设计从用户堆 `0x2100000` 取（cc.c 2843 行注释“working sets from the heap”），**不是**该 image/bss 段。

### ② 谁应该映射它？
CE 加载器只按头里的 `image_size + bss_size` 算 `span`（task.c:3830），映射到 span 边界为止。image/bss 段之外的页，加载器**不**负责映射；应由该缓冲所在的段（bss）把容量算进 `bss_size`，或由堆分配（0x2100000 起）提供。

### ③ 为什么没映射？
**已定位到根因层级**：故障缓冲（image 相对、落在 bss 内的基址）写到了 `bss_size` 预留边界之外，访问越过 bss 尾 0x20231c4 抵达 span 末页之后的 0x2024000。两种可能尚未在本轮切开：
- (a) 编译器生成该 cc.ce 时，某个 bss 全局数组的容量/长度计量不足：源侧新增串槽/缓冲变长，但 `bss_size` 没有跟着增长；
- (b) 该缓冲被越界写到段外（下标/长度计算错误）。

**未定位到的部分**：具体是哪一个全局变量（cc.ce 无符号表）、是 (a) 还是 (b)，本轮没有用 QEMU monitor 动态采样区分。

## 已排除项
- 不是用户堆越界：堆基址 0x2100000，cr2=0x2024000 在 image 段区间内，不在堆。
- 不是栈故障：栈区间 `[0x22e0000, 0x2300000)`（paging.h），cr2 不在其中；故障指令也不是栈访问。
- 不是未分配 PDE/段表损坏：加载器对 span 内每页都 `task_map_page`，0x2024000 在 span 之外，属“按设计未映射”，不是映射漏做。
- eip=0x020038f6 在代码段 `[0,0xe60c)` 内，取指正常，故障发生在数据写。

## 本轮未取得、下一刀需补的动态证据
- 一次性 QEMU 起来后，monitor `info registers`（CR0/CR2/CR3/EIP/ESP/EFLAGS）、`info tlb`（或 `info mem`），直接证明 0x2024000 对应 PTE 为 0 / 非 Present。
- 故障时转储 `esi`、`eax`、`edi` 指向的计数与容量全局，对照反汇编 0x3910 起的全局符号（0x2020f80 计数、0x200e604 容量、0x2020f84 下一槽）定位具体缓冲。

## 判定
**已定位到映射边界 + 故障指令与寻址模式；未定位到具体溢出变量与 (a)/(b) 分支。** 未用“疑似布局”顶账：上面的段边界、span、故障指令均由 shipped 头字段与加载器实算/反汇编得出。
