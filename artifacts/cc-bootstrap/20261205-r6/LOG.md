# R6 固定点第三刀（12:10 午间轮）LOG

- 工作树：`/home/user/work/catos-cc-boot`，分支 `feat/cc-bootstrap`，基线 HEAD `43ad837`（R5）
- 时间盒：100 min；本轮在预算耗尽前收口，未启动新构建/重跑门禁
- 环境：0 个 qemu-system 实例起手；收工前再次确认无残留

## 四件事进度

### ① 宿主探针卡点（原记 line 640）—— 根因已查明，未修通
- **R5 误判纠正**：卡点不是“语句后中段局部声明”。用最小用例 `mix.c/mix2.c/mix3.c`（先语句后块内声明、for 嵌套块声明、复刻 pp_resolve 片段）全部编译通过，证明通用中段声明不是缺口。
- **真实缺口**：`kernel_v25/extapp/cc.c` 的 `pp_putc` 内 `(*o)++;`——**括号包裹的解引用左值未被当左值**。变体隔离：`*o = 5;` OK、`*o++;` OK、`(*o) = 5;` FAIL、`(*o)++;` FAIL。`gen_postfix` 括号分支把内层 `*o` 当右值加载，外层 `)` 之后的 `++`/赋值找不到左值地址。
- 全 cc.c 扫描 `(*<字母>`：唯一括号解引用左值站点就是该行；其余 `*a`/`sizeof(*s)`/`(*name)(...)` 不是左值自增。
- 尝试：在 postfix 括号分支加聚焦 `(*id)++/--` 试验分支——最小用例越过第 1 行，但函数体收尾解析错位（第 2 行 `int` 报 `expected ;`），未跑通；该试验代码已**回退**，cc.c 本轮净改动为 0。
- 探针结果（evidence/self-probe.txt）：`114687 bytes, 24850 tokens`，停在 `cc: line 640: expected ; [punct ;]`。
- 缺口登记为 B3 语言面：需让左值管线穿透括号（`(*expr)` 透传左值地址，而不是 gen_expr 当右值），并配 `(*id)++/--`、`(*id)=v` 两条路径。
- conformance 用例未新增（待真支持后在 `gen_cases.py` 落：括号解引用自增/赋值、相关下标读）。

### ② stage1 #PF 定位 —— 已定位到映射边界 + 故障指令；具体溢出变量未定位
- 证据目录 `evidence/pf/`：`header.txt`（CE01 头字段实算）、`disasm.txt`（eip 0x38f6 反汇编）、`layout.md`（三问 + 已排除项）。
- 结论：cr2=0x02024000 = `USER_IMAGE_BASE 0x2000000 + span 0x24000`，是 image/bss 映射区间之后的第一未映射页；故障指令 `mov %cl,(%esi,%eax,1)` 为向 image 相对缓冲追加字节的循环，写到 bss 尾 0x20231c4 之外。
- 未取得：QEMU monitor 动态寄存器/TLB（本轮未起一次性 guest）；具体全局变量名与“bss 计量不足 (a) / 越界写 (b)”分支未切开。如实记“未定位到变量级”，未用疑似布局顶账。

### ③ 128 KiB 源预算 —— 算式与三组合已算完，组合 C 选定，未落地
- 详见 `evidence/budget.md`。
- 112 KiB 档余量 +11,832 B；128 KiB 档合计 1,053,120 B，超 1 MiB payload 4,552 B。
- 组合 A（压 token 到 24,469）**不可行**（实测 24,850 token）；组合 B（压 sym 到 856）风险高；**组合 C 选定**：堆抬 1.25 MiB（`USER_HEAP_MAX 0x140000`），栈顶抬到 `0x2340000`，隔离带保持 896 KiB。
- 未落地：未改 paging.h/cc.c，未 `build.sh iso`，未跑 `--strict` RC=0。

### ④ 补 4 门 + 销 T-2026-12-05-01 —— 未开始
- 沿用 R5：10/14 GREEN，`ce / stack-ztwo / stack-window / stack-menu` 4 门 NOT RUN（`evidence/gate/status.md`）。
- T-01 未销项：堆/栈 VMA 不重叠 + 14/14 GREEN 判据本轮未达成；组合 C 落地后两段 VMA 与门禁需按新布局重跑。

## 改动文件清单（本轮净改动）
- 新增 `artifacts/cc-bootstrap/20261205-r6/`（本 LOG + evidence/self-probe.txt + evidence/pf/* + evidence/budget.md + evidence/gate/status.md）。
- `kernel_v25/extapp/cc.c`：**无净改动**（试验分支与临时调试转储块均已回退/移除，`git diff` 为空，宿主 cc 重新构建通过）。
- 未触碰 `artifacts/gui-p3a/dmg-evidence.txt`（非本任务产出）。

## 每步耗时
- ① 根因隔离 + 试验/回退：约 38 min
- ② 静态头/加载器/反汇编定位：约 22 min
- ③ 预算三组合测算：约 10 min
- ④ 状态核对与证据归档：约 12 min
（墙钟为估算；本轮被预算上限收口，未含 guest 启动与构建耗时。）

## 下一刀（R7）建议顺序
1. 真支持括号解引用左值：左值管线穿透 `(` `)`，打通 `(*id)++/--` 与 `(*id)=v`；探针越过 pp_putc，记录下一处失败行；`gen_cases.py` 补 2 例。
2. 起一次性 QEMU，monitor 抓 `info registers` / `info tlb`，转储 esi/eax/edi 指向全局，切开 #PF 是 bss 计量不足还是越界写。
3. 落地组合 C（paging.h 两行 + cc.c SRC_MAX 两处），`build.sh iso` + `--strict` RC=0。
4. 分片补 4 门凑 14/14，按新布局重跑堆/栈 VMA 核对，销 T-2026-12-05-01。
