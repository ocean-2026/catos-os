# 构建与链接

构建不用 make，一个 `build.sh` 串到底；链接用一份手写 PE/COFF 脚本；打包 ISO 靠“模板 + 追加”。三段都朴素，但每段都有一个“不知道就会浪费一天”的点。

## build.sh

```
sh build.sh           # 默认：kernel.bin + ISO
sh build.sh kernel    # 只出 kernel.bin
sh build.sh iso       # kernel.bin + ISO
sh build.sh disk      # apps + catos_disk.img（FAT32，预放 /bin 与应用）
```

执行顺序（看日志的 `== ... ==` 标记）：

1. 编译 `extapp/*.ce` 应用，打包 `extapp/pkg/*.catpkg`
2. 编译 CSO2 共享对象（`libmath.so`、`rel8.so`）
3. `gen_builtin.py` 把应用生成 `src/builtin_apps.inc`（内嵌回落）
4. 逐个编译内核 `.c`
5. 先做一次**临时链接**拿符号表（`src/symtab.inc`）
6. 正式链接成 `build/kernel.pe`
7. `objcopy -O binary` 出 `build/kernel.bin`
8. `build/patch_work_iso.py` 把 bin 追加到 GRUB 模板，出 `catos.iso`

编译参数关键项：

```
-m32 -ffreestanding -fno-pic -fno-stack-protector -fleading-underscore
-mno-red-zone -mno-sse -mno-sse2 -mno-mmx -mno-80387 -O2 -std=c99
-DuECC_WORD_SIZE=4 -U_WIN32 -U_WIN64
```

两个容易误解的：

- `-fleading-underscore` 是为了和 `cpu.s` / `boot.s` 的符号约定一致（汇编按 MinGW 风格导出 `_` 前缀）。去掉它，汇编里的 `_kernel_main` 就对不上。
- `-U_WIN32 -U_WIN64` 是防止 vendored 的 uECC 走进 Windows CryptoAPI 分支。一旦走进，PE 会多出 `.idata` 导入段，`objcopy` 就从 `0x400` 开始扁平化而不是 `.text` 的 `0x1000000`，结果 `kernel.bin` 开头不再是 multiboot magic，GRUB 直接报 `no multiboot header`。这个现象很像“链接脚本坏了”，实际是编译宏。

可选开关：

- `BENCH=1`：编进 `perf.c` / `bench_*.c`，shell 多出 `bench` 命令。
- `GUI_AUTOSTART=1`：盘内无 `/etc/autostart` 时开机直接进块桌面。

## 链接布局（pe.ld）

```
. = 0x1000000;          /* 镜像基址，multiboot 头必须在扁平后第 0 字节 */
ENTRY(_start)
.text : { *(.multiboot) *(.text) *(.rodata*) *(.rdata*) *(.eh_frame*) }
.data : { *(.data*) }
.bss  : {
    _gdt = .; . = +56;      /* 描述符表钉在 bss 最低槽 */
    _idt = .; . = +2048;
    _tss = .; . = +104;
    *(.keytabs) *(COMMON) *(.bss*)
}
```

为什么把 GDT/IDT/TSS 钉在最前：bss 会增长，如果这些表被推到 `[0x2000000, 0x2800000)` 的用户竞技场窗口，切换 CR3 后可能被覆盖。这是实际踩过的坑，不是理论风险。

`.rdata` / `.eh_frame` 被折进 `.text`，是为了防止 ld 把它们排到 `.text` 前面，把 multiboot 头挤出第 0 字节。

## 链接布局门禁

```
python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict
```

它吃的是 **PE** 不是 bin（bin 已经丢了节信息）。`--strict` 下 RC=0 才算过。它还会打印一类警告：

```
[link][warn] static `fat_cache` ... sits in the arena window; verify it is never dereferenced on a caller CR3
```

这类警告的意思是“某个静态大对象落在了用户竞技场窗口内，如果它在切换 CR3 后被解引用就会炸”。当前 `fat_cache / tcp / slots / bitmap / g_ser / S` 都在白名单式的人工确认范围内，属于已知可接受项；**新增静态大对象落进这个窗口要单独解释**，更稳妥的做法是挪去 `kvmalloc`。

`.bss` 末尾（`_bss_end`）是另一个观察点：每次 bss 明显增长（比如把数组挪出 bss、或加了大表），记一下数值变化，便于回归时判断“内核变胖是因为什么”。

## ISO 打包与三方一致

`catos.iso` = GRUB 模板（`build/catos_work.iso`，El Torito no-emulation）+ 追加的 `kernel.bin`。所以 ISO 里那份内核载荷的起始偏移是固定的（当前 `OFFSET=10725376`），长度等于 bin 长度。

验证工具：

```
python3 tools/verify_iso_payload.py kernel_v25/catos.iso kernel_v25/build/kernel.bin
```

输出 `ISO_BLOB_SHA256=...`、`ISO_BLOB_OFFSET=... SIZE=...`、`RESULT=MATCH`。它靠载荷中段 512 字节锚点定位，不依赖时间戳——因为“ISO 比 bin 新”只能证明顺序，不能证明是同一份。

构建链一共三根箭头（缺一根就是假绿）：

```
kernel.pe --objcopy--> kernel.bin --append--> catos.iso 内的载荷
```

三者的 sha 必须一致；门禁日志首行盖的就是这个 sha。

## 磁盘镜像

```
sh kernel_v25/build.sh disk
```

产 `catos_disk.img`（64 MiB，MBR + FAT32，含 `/bin`、`/boot`、`/appdevelop`、`/pkg`），由 `build/mkdisk.py` 生成。盘内 `/bin` 存在时系统优先用盘内应用，不存在才回落到内嵌镜像。

写盘能力只有 ATA PIO + LBA28（上限 128 GiB），且**写盘不可逆**：没有事务、没有日志、没有快照。测试脚本涉及写盘时要想清楚怎么恢复。

## 构建产物哪些入库

- `.iso`、`kernel.bin`、`kernel.pe`、`extapp/bin/*.ce`、`.o`：**不入库**。
- `artifacts/gate/<时间戳>/` 是证据，**入库**（它是“跑过了”的唯一凭证）。
- `artifacts/*shots*/` 里的帧，作为交付/评审证据时入库；重拍后旧帧要么删要么改名 `-stale`。

## 构建耗时参考

干净构建（含全部 CE 应用、内核、ISO 打包）实测 **39 秒**，单核顺序。如果某次构建突然变成几分钟，先看是不是在跑 `disk` 目标（多了镜像打包），再看是不是 `.o` 有 0 字节导致反复重试。
