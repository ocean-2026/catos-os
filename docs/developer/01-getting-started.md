# 上手：30 分钟把 CatOS 跑起来

本文命令都在 Ubuntu 云主机上实测过（基线 `3e1be9b`，v2.82）。如果你在 Windows 上构建，`build.sh` 注释里也保留了 MinGW 口径，但官方开发环境是 Linux + gcc 32 位。

## 1. 环境

需要：

- `gcc` 能编 32 位（`-m32`）。实测 gcc 11.4。
- `ld`、`objcopy`、`nm`（binutils）。
- `qemu-system-i386`，以及 `python3`（门禁与打包脚本都靠它）。
- 本项目约定 QEMU 在 `/home/user/bin`，所以每条命令前都 `export PATH=/home/user/bin:$PATH`。

检查：

```
export PATH=/home/user/bin:$PATH
gcc --version | head -1
qemu-system-i386 --version | head -1
python3 --version
```

## 2. 构建

```
cd kernel_v25
sh build.sh iso          # kernel.bin + catos.iso
```

实测耗时：**干净构建 39 秒**（本机，单核顺序编译，约 60 个 .c）。产物：

| 文件 | 大小（参考） |
|---|---|
| `build/kernel.pe` | PE/COFF 中间物，链接布局检查吃它 |
| `build/kernel.bin` | 扁平镜像，约 1.6 MB |
| `catos.iso` | 约 12.3 MB（GRUB 模板 + 追加内核载荷） |

`build.sh` 的三种目标：

```
sh build.sh           # 默认：kernel.bin + ISO
sh build.sh kernel    # 只出 kernel.bin
sh build.sh iso       # kernel.bin + ISO
sh build.sh disk      # 额外打包 catos_disk.img（FAT32，预放 /bin 与示例）
```

构建日志会列出每个 `.ce` 应用和内核源文件的编译结果，最后打印 `OK -> catos.iso`。

## 3. 跑起来

文本模式（最快，不需要图形）：

```
qemu-system-i386 -kernel build/kernel.bin -m 256
```

从 ISO 启动（更接近交付形态）：

```
qemu-system-i386 -cdrom catos.iso -m 256
```

带磁盘（应用走盘内 `/bin` 而不是内嵌回落）：

```
sh build.sh disk
qemu-system-i386 -cdrom catos.iso -m 256 -hda catos_disk.img
```

图形桌面探针口径（800×600×24bpp，门禁也用这套）：

```
qemu-system-i386 -smp 1 -cpu qemu32 -vga vmware -m 256 -cdrom catos.iso
```

进系统后，shell 里输入 `gui` 进入块桌面（若盘内有 `/etc/autostart` 且构建时开了 `GUI_AUTOSTART=1`，会直接进）。`help` 看命令表。

## 4. 截一张图（比拍手机屏靠谱）

启动时把 HMP monitor 挂到 unix socket：

```
qemu-system-i386 -smp 1 -cpu qemu32 -vga vmware -m 256 -cdrom catos.iso \
  -monitor unix:/tmp/qmon,server,nowait
```

发命令截屏（PPM），再转 PNG：

```
printf 'screendump /tmp/shot.ppm\n' | socat - unix-connect:/tmp/qmon
python3 -c "from PIL import Image; Image.open('/tmp/shot.ppm').save('/tmp/shot.png')"
```

这就是仓库里所有 `artifacts/*shots*` 帧的来源。改界面时先自拍一张，肉眼确认，再谈门禁。

## 5. 第一次改代码

最小的可见改动：`src/gui/chrome.c` 里任务栏 Start 按钮的文案（`trs("Start","开始")`）。改完重建、重跑、截屏，你会看到任务栏第一个按钮变了。

更典型的一次改动是加图标：

```c
/* chrome.c 构造 Start */
blk_spec start = spec_panel(LAYER_CHROME, 64, 24, 0);
start.pad_l = 0;
start.icon  = 8;      /* 走 icons.c 的内置字形表 */
start_id = b_button(taskbar_id, &start, trs("Start","开始"));
```

`paint.c` 的 `BLK_BUTTON` 分支会优先用 `img`（SVG），否则用 `icon` 画内置字形。这条路径是现成的，不用碰绘制代码。

## 6. 改完怎么证明没坏

至少跑这几道：

```
sh tools/gate_all.sh --no-build
```

它会用现有 `build/kernel.pe` 跑十四道门禁并在 `artifacts/gate/<时间戳>/` 留证据。完整规则见 [07 门禁与证据](07-gates-and-evidence.md)。**别手写 SUMMARY，别复制旧证据目录改名**——证据目录名就是时间戳，伪造会被抓。

## 7. 三个会让你浪费半小时的坑

1. **`ld: cannot find entry symbol _ce_main`** —— 十有八九不是源码坏了，而是 `extapp/build/*.o` 里有 **0 字节**的半截目标文件（并发构建或构建被中断留下的）。`ls -l extapp/build/*.o` 看大小，`rm -f extapp/build/*.o` 重来。这条现在 `build_ce.sh` 有断言，但断言之前留下的脏文件仍会踩。
2. **前台跑长命令会被收尸** —— 构建/门禁要 `setsid nohup` 脱离当前工具调用的生命周期，否则跑到 6~7 分钟被掐，日志里出现 `RESULT = ABORTED`。
3. **机器会间歇性重启** —— 云主机不是稳定长跑环境，长任务要能断点续：分片跑、`--out` 复用目录、`--finalize` 收口。别假设“一次跑完”。

## 8. 收工前

- `git status --short` 除了你的改动应该是空的（`artifacts/` 与 ISO 按规则不入库，除非是登记过的证据）。
- 改动 + 证据一起提交，commit 信息写清“改了什么、为什么、门禁编号与 payload sha”。
- 见 [09 编码规范](09-conventions.md) 与 [12 交付流程](12-workflow.md)。
