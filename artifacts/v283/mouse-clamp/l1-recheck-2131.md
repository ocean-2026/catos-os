# L1 收口复审报告（只读，限时）

- 复审时间：2026-12-04 21:31 (UTC+8)
- 复审对象：提交 `db8d33c`；门禁 `artifacts/gate/20261204-210128/`；交付 ISO `catos-v2.83.iso`
- 范围：仅三件事 —— ①内联汇编正确性；②固定顺序与关中断窗口自洽性；③交付 ISO 含修复并可达极限。
- 纪律：未改仓库、未 commit/push；独立复验换端口 **4726**，证据落 `/tmp/mclamp-l1/`。

## 总结论：**通过**（可推送 / 可同步到 D:\CatOs）

未发现阻塞项。三项复审口径全部成立，证据见下。仅留 2 条低危观察项（O1/O2），不阻断本次推送。

---

## 1. 内联汇编正确性 —— ✅ 通过

源码：`kernel_v25/src/mouse.c:271-289`

```c
uint32_t efl;
__asm__ volatile("pushfl; popl %0" : "=r"(efl));
__asm__ volatile("cli");
...
if (efl & 0x200u) __asm__ volatile("sti");
```

独立反汇编（`kernel_v25/build/mouse.o`，`_mouse_clamp` @ 0x200；构建旗标 `-m32 -O2`，`kernel_v25/build.sh:30`）：

```
200: push esi / push ebx
20a: pushf            ; 9c
20b: pop  esi         ; 5e   <- %0 落到 esi（通用寄存器，非 esp）
20c: cli              ; fa
20d: mov  ebx, ds:0x8 ; 读 abs_x（cli 之后首个全局访问）
... 回拉落点 ...
26a: mov  ds:0x10, edx ; 发布 m_max_x
270: mov  ds:0xc,  eax ; 发布 m_max_y
264: and  esi, 0x200
275: je   278          ; IF 原本为 0 则跳过 sti
277: sti               ; fb
278: pop ebx / pop esi / ret
```

逐条核对：

| 核对点 | 结论 | 证据 |
|---|---|---|
| `%0` 是否可能落到 esp / 被优化器破坏 | ✅ 不会。GCC `-m32` 的 `"=r"` 可分配集不含 esp；实际分配 `esi`。`pushf/popl %0` 读 EFLAGS 入寄存器，不写 esp | 反汇编 `20b: pop esi`；`mouse.c:272` |
| 栈平衡 | ✅ 平衡。`pushf` 压 4B / `pop esi` 弹 4B；序言 `push esi/ebx` 与尾声 `pop ebx/esi` 成对 | 反汇编 `200-201` / `278-27a` |
| 恢复 IF 判据 0x200 | ✅ 正确。EFLAGS bit 9 = IF；`and esi,0x200` 后 `je` 跳过 sti，仅原 IF 置位才 `sti` | `mouse.c:288`；反汇编 `264, 275, 277` |
| 嵌套 / 已关中断调用是否被误开 | ✅ 不会。入口 IF=0 时 `efl&0x200=0`，不执行 sti，返回时保持 IF=0，与入口状态一致；`cli` 对已关中断者为空操作 | `mouse.c:288`；反汇编 `275 je 278` |
| cli 是否先于任何全局访问 | ✅ 是。首个全局读 `ds:0x8` 在 `cli`（20c）之后（20d）；优化器未把访问提到 cli 之前 | 反汇编顺序 `20c → 20d` |

**观察项 O1（低，建议性）**：三段 `__asm__ volatile` 均未加 `"memory"` 冲突列表。当前 `-O2` 产物经反汇编确认顺序正确；但为防后续重构 / LTO 把全局读写重排到 cli 窗口外，建议给存 EFLAGS 的 asm 补 `"memory"` clobber。不阻断。

## 2. 固定顺序「回拉→发布上限」与 IRQ12 窗口 —— ✅ 通过

源码：`mouse.c:274-286`；唯一调用方 `render.c:685`（`switch_backend`）。

### 2.1 四种输入自洽性

`nx = (px_w>0) ? px_w-1 : m_max_x`，`ny` 同理；先把 `abs_x/abs_y` 回拉到 `[0,nx]/[0,ny]`，再发布 `m_max_x=nx / m_max_y=ny`。

| 输入 | 推演 | 结论 |
|---|---|---|
| 扩大（小→大） | 新上限更宽；既有落点 ≤ 旧上限 < 新上限，回拉为空操作；发布更宽 ceiling | ✅ 自洽 |
| 缩小（大→小） | 先把越界落点拉到新边界内，再发布收缩后的 ceiling；ISR 看不到「新上限+旧越界落点」 | ✅ 自洽 |
| 同尺寸 | nx/ny == 旧上限；回拉空操作；原值回写 | ✅ 自洽 |
| 0 / 负尺寸 | 保留旧上限（`nx=旧 m_max_x`），落点按旧边界回拉，ceiling 回写旧值；不塌成 0/1 像素边 | ✅ 自洽 |

反汇编佐证：回拉在 `22b-25f`（`cmp edx,ebx / mov ds:0x8,edx` 等），发布在 `26a/270`，回拉先于发布。

### 2.2 IRQ12 在 cli 窗口内是否无法插入

- `cli`（`mouse.c:273`）屏蔽可屏蔽中断，覆盖「读旧上限 → 算 nx/ny → 回拉落点 → 发布 ceiling」整段；`assemble_packet()` 走 IRQ12 顶半段（`mouse.c:215, 280-291`），窗口内无法抢占。✅
- cli 前已挂起（pending）的 IRQ12：PIC IRR 锁存，窗口结束 `sti` 后一次性执行一次 ISR；此时 ceiling 已发布、落点已回拉，ISR 按一致状态钳位，不会撕裂中间态。✅
- 窗口内到达 8042 的字节：IRQ 被屏蔽期间由 8042 / 控制器缓存，恢复后由 ISR 排空；该行为为既有硬件语义，cli 窗口为纳秒~微秒级，未引入新的丢字节路径。
- 调用上下文：唯一调用方 `render.c:685` 在任务态；本函数不假设调用方 IF 状态（见 §1 嵌套核对）。

## 3. 交付 ISO 含该修复 —— ✅ 通过

### 3.1 哈希链（命令实测）

| 项 | 记录 / 声称 | 实测 | 结论 |
|---|---|---|---|
| ISO sha256 | `a8ab05d5…3a6856` | `sha256sum catos-v2.83.iso` = `a8ab05d5bdba08df3c5083e1128d759ab1959a83b8a1412d619b3a06ee3a6856` | ✅ |
| 内嵌 payload | `2dcaf2b5…3902c`，offset 10725376，size 1749276 | `dd bs=1 skip=10725376 count=1749276 \| sha256sum` = `2dcaf2b53ca668d3b44abf79ef6c9707cf9c8a0c089976a5f4cdee589903902c` | ✅ |
| 门禁 sha.txt | `ISO_BLOB_SHA256=2dcaf2b5…`，`RESULT=MATCH` | `artifacts/gate/20261204-210128/sha.txt` 一致 | ✅ |

### 3.2 独立 QEMU 引导（端口 4726，交付 ISO）

命令：`tests/mouse_clamp_v283_probe.py --iso catos-v2.83.iso --expect 1024x768 --switch-to 800x600 --port 4726 --art /tmp/mclamp-l1`

```
MCLAMP symbols: _abs_x=0x119e40c _abs_y=0x119e408 _m_max_x=0x119e414 _m_max_y=0x119e410
MCLAMP boot  pos=(400,300) expect_surface=1024x768
MCLAMP corner pos=(1023,767) ceiling=(1023,767) expect=(1023,767)
MCLAMP pre-switch pos=(993,707) -> 800x600
MCLAMP post-switch pos=(639,399) ceiling=(799,599) bound=(799,599)
MCLAMP mouse-diag text-mode: 639 399 0 0 41
MCLAMP surface=1024x768 fails=0
MCLAMP result=0
PROBE_RC=0
```

- 落点极限 **(1023,767)**；独立 ceiling 断言 `_m_max_x/_m_max_y` = **(1023,767)**（不只是落点被钳住，内核上限确已随表面放开）。✅
- 1024→800 切换后落点 (639,399)、ceiling (799,599)，界内、客人存活。✅
- 串口 `/tmp/mclamp-l1/serial-1024x768.log`：`GFX:mode=1024x768x32 src=svga` → `GFX:mode=800x600x32 src=svga`。✅
- 启动首读 `pos=(400,300)` 与源码初值（`mouse.c:48`）吻合，旁证 `xp` 地址未错配。

### 3.3 门禁复核

- `artifacts/gate/20261204-210128/SUMMARY.txt`：`logs verified = 14/14`，`RESULT = GREEN`，payload `2dcaf2b5…3902c`。
- 逐日志裁决：ce 10/10 PASS、e3 2/2、vprobe 10/10、pixel/dedup/drag/kinds PASS、六个 stack 层各一项 GREEN 余 SKIP、link 仅 `[link][warn]` 无 FATAL。

### 3.4 卫生核对

- 提交 `db8d33c` 文件清单：`mouse.c`、探针、门禁/证据产物、docs、`tools/gate_all.sh`、INDEX/STATUS/README/指纹；**未触碰 `kernel_v25/include/` 头文件**（ABI 零改动）；版本号仍 `"2.83"`。
- 两提交 diff 扫描 `ghp_/token/password/AKIA` 等：无命中。
- 工作树 `kernel_v25/ tests/ tools/` 相对 HEAD 干净。

## 4. 遗留观察项（低，不阻断）

| 编号 | 级别 | 描述 | 建议 |
|---|---|---|---|
| O1 | 低 | 三段 cli/sti/pushfl 汇编未加 `"memory"` clobber；当前 -O2 产物顺序已由反汇编验证正确 | 后续给 asm 补 `"memory"` 冲突列表，防重构/LTO 重排 |
| O2 | 低 | 门禁记录 `source HEAD=2cacf6e`、`work tree DIRTY`：门禁跑在 L1 改动尚未提交的工作树上；本次已由 blob sha 链 + 独立引导闭环佐证 | 后续流程先提交再跑门禁，使 SUMMARY HEAD 与交付提交一致 |

## 5. 证据索引

- 源码：`kernel_v25/src/mouse.c:271-289`；调用方 `kernel_v25/src/render.c:685`
- 反汇编：`kernel_v25/build/mouse.o` `_mouse_clamp` @ 0x200
- 门禁：`artifacts/gate/20261204-210128/`（SUMMARY.txt / sha.txt / 14 份日志）
- 独立复验：`/tmp/mclamp-l1/serial-1024x768.log`、`corner-1024x768.ppm`、`switch-1024x768-to-800x600.ppm`
- 探针：`tests/mouse_clamp_v283_probe.py:117-128, 142-165, 179-196`
