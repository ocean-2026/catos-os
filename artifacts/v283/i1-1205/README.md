# I1 写盘验证报告（feat/i1-write-1205，基线 9f16fdb）

- 日期：2026-12-05（Asia/Shanghai）
- 工作树：`/home/user/work/catos-i1`
- 分支：`feat/i1-write-1205`（基线 commit `9f16fdb`）
- 目标：把系统装到一块 QEMU 新建的独立磁盘镜像上，拔掉 ISO 冷启动进桌面/Shell，读 `/bin` 证明根文件系统可用。
- 起止：07:33:05 → 07:49（用时约 16 分钟）；08:50 前已完成验证并 kill 全部自有 QEMU。

## 1. 红线合规（逐项核对）

| 红线 | 执行情况 |
| --- | --- |
| 只在 QEMU 新建的独立 `.img` 上操作 | 是。唯一被 QEMU 挂载的盘是本次新建的 `img/catos-i1-256m.img`（及其 `/tmp` 本地暂存副本）。 |
| 绝不碰真实盘 / 宿主机块设备 | 是。未访问任何 `/dev/sd*`、`/dev/hd*`、loop 设备；QEMU 仅以 `-drive …,format=raw,if=ide` 挂镜像文件。 |
| 不碰 `D:\CatOs` | 是。本环境为 Linux，全程未涉及该 Windows 路径。 |
| 不碰既有 shipped 卷 | 是。`kernel_v25/catos_disk.img`（64 MiB 出厂卷）从未被 QEMU 打开，仅作结构对照读取。 |
| 端口独占 | 仅用 monitor `tcp:127.0.0.1:4543`、VNC `:43`、自有串口文件；未使用 `:40/:41/:42`。结束按 PID kill 自有 QEMU，`pgrep -af qemu-system` 无残留。 |
| 不改版本号 2.83 / ABI / 块 kind | 是。未改任何内核源码、ABI 或块类型定义。 |
| 只改本工作树代码、禁止 push | 是。未 push；仓库源码树干净，新增内容仅在 `artifacts/v283/i1-1205/` 下。 |

## 2. 产物镜像

| 项 | 值 |
| --- | --- |
| 路径 | `artifacts/v283/i1-1205/img/catos-i1-256m.img` |
| 格式 | raw（`truncate -s 256M` 稀疏盘；本机 QEMU 安装未附带 `qemu-img`，故用等价 raw 稀疏创建，大小以 `stat`/宿主读取记录） |
| 大小 | 268,435,456 字节（256 MiB） |
| 终态 sha256（冷启动回写后） | `840182af51bfe159dab9539ee4bb4e712a7646c4322bffa514a9a6c9c17c0ea9` |
| 写盘前 sha256（全零稀疏） | `a6d72ac7690f53be6ae46ba88506bd97302a093f7108472bd9efc3cefda06484` |
| 首次 format 落盘后 sha256 | `bd58694f79b0fe110ccd9a6013061fe0eab3d55b8e740b1cbc4ab1ae544d5f4c` |
| 宿主侧结构校验 | 扇区 0 签名 `55 AA`；扇区 1 BPB：bps=512、spc=1、rsv=32、nf=2；非零字节 265,880；`hello.ce / vprobe.ce / cc.ce / node.ce / calc.ce` 均在盘内。 |

> 创建前已 `ls` 确认 `artifacts/v283/i1-1205/` 目录存在后再建盘。

## 3. 安装源（本工作树构建，一次）

- 构建命令：`sh build.sh iso`（入口 `build.sh` → `kernel_v25/build.sh iso`）
- ISO：`kernel_v25/catos.iso`，12,496,896 字节，sha256 `0b7afddbf531e837c5553b70a5cd05491696d4eb7d5956fb81e71f4fa0e28c0c`
- 内核：`kernel_v25/build/kernel.bin`，1,729,700 字节，sha256 `76f380247cee58f8823b72c2453e7f45adcacf3a1da0af67a5a0df4831b8deff`

## 4. 实际执行的 QEMU 命令行

QEMU：`/home/user/.local/bin/qemu-system-i386`（QEMU 6.2.0，包装脚本注入本地库路径）。
镜像先复制到 `/tmp/catos_i1_stage_<pid>/disk.img` 本地暂存（`/home/user` 为 hpvs_fs 网络文件系统，QEMU 对其上镜像的 OFD 写锁会失败；与 `tests/qemu_driver.py` 的 `_stage_image` 同一规避手法），写盘结束后再拷回 artifacts。

### 4.1 安装会话（ISO + 新盘，`format` 写盘）

```
qemu-system-i386 -m 256 -no-reboot -net none -display none -vga vmware \
  -monitor tcp:127.0.0.1:4543,server,nowait -vnc :43 \
  -serial file:…/evidence/install-serial.log \
  -drive file:<stage>/disk.img,format=raw,if=ide,index=0,media=disk \
  -cdrom …/kernel_v25/catos.iso -boot order=d
```

Shell 内操作：等待 `S9 shell prompt ready` → `format` → 轮询到 `Proceed? (y/n)` 提示后答 `y` → 等待回到 prompt → `clear` → `ls /bin`。
（`format` 流程：格式化 IDE 盘为 FAT32，建顶层目录 `/dev /etc /bin /sbin /lib /usr /home /root /tmp /var /proc /sys /mnt /boot`，`ce_install_builtins()` 把 `/bin` 应用与文档落盘，`ce_install_pkg_repo()` 播种 `/pkg`。）

### 4.2 冷启动（无 ISO，仅新盘）

```
qemu-system-i386 -m 256 -no-reboot -net none -display none -vga vmware \
  -monitor tcp:127.0.0.1:4543,server,nowait -vnc :43 \
  -serial file:…/evidence/cold-serial.log \
  -drive file:<stage>/disk.img,format=raw,if=ide,index=0,media=disk \
  -kernel <stage>/kernel.bin
```

无 `-cdrom`、无安装介质；内核经 multiboot 直接加载。进 Shell 后 `gui` 进块桌面截屏，Esc 回 Shell，`clear` → `ls /bin`。

### 4.3 multiboot 头适配说明（仅 `/tmp` 副本，未改仓库内核）

本机 QEMU 6.2 的 raw multiboot 加载器按头内 `load_end - load_addr` 字节数 `fread()` 内核；而仓库 `kernel.bin` 头里的 `load_end/_bss_end` 指向保留 arena 虚拟地址（约 18 MiB 跨度），远超 1.73 MiB 的扁平文件，GRUB 按文件长度加载可容忍，QEMU 却报 `fread() failed`。

适配方式：在 `/tmp` 暂存副本上把 multiboot 头偏移 20（`load_end_addr`）与偏移 24（`bss_end_addr`）钳为 `load_addr(0x1000000) + 文件长度`。**仓库 `kernel.bin` 与任何源码均未改动**；该适配由 `run_i1.py::make_stage_kernel()` 完成，可复现。

## 5. 验收结果

| 验收项 | 结果 | 证据 |
| --- | --- | --- |
| 冷启动（无 ISO）到 Shell prompt / 桌面 | 通过 | `cold-serial.log`：`[btime] 750ms S9 shell prompt ready`；桌面截图 `cold-desktop.png`（Start 按钮 + 右下角时钟任务栏）。 |
| 冷启动挂载的是新盘根文件系统 | 通过 | `cold-serial.log`：`V0 probe_volume enter` → `V1 FAT cache loaded` → `V2 mirror verify done`；`FAT:clean-mark=ok vol=0`。 |
| `/bin` 有内容（非空、非 mount fail） | 通过 | 冷启动 `ls /bin` 返回 `--- 32 entries`；`cold-ls-bin.txt`、`cold-shell.png`。 |
| 冷启动读到的是盘内目录项，非安装会话冒充 | 通过 | 冷启动串口 `builtin: kept user-modified /bin/…`（盘内既有条目被保留，而非重新播种）；`/bin` 条目在宿主镜像内可检索到。 |
| 冷启动截图 + 串口日志两份证据 | 通过 | `evidence/cold-desktop.png`、`evidence/cold-shell.png`、`evidence/cold-serial.log`。 |

### 5.1 冷启动 `/bin` 清单（屏幕末行可见项，共 32 条）

```
netinfo.ce  ocntools.ce  perms.ce  punctest.ce  sink_ce.ce  sndtest.ce
spinner.ce  stackovf.ce  sysinfo.ce  vprobe.ce  zhdemo.ce
--- 32 entries
root@catos:/#
```

完整可见文本见 `evidence/cold-ls-bin.txt`；安装会话对照见 `evidence/install-ls-bin.txt`（同为 32 entries）。

## 6. 证据清单（`evidence/`）

| 文件 | 说明 |
| --- | --- |
| `cold-serial.log` / `cold-serial.txt` | 无 ISO 冷启动串口全量打点（K0…S9、FAT probe/mirror、clean-mark）。`.txt` 为可入库副本。 |
| `cold-ls-bin.txt` | 冷启动 `ls /bin` 屏幕文本（32 entries）。 |
| `cold-shell.png` | 冷启动 Shell 截图：`/bin` 列表 + `root@catos:/#` 提示符。 |
| `cold-desktop.png` | 冷启动 `gui` 块桌面截图：深色桌面、鼠标指针、左下 Start、右下时钟。 |
| `install-serial.log` / `install-serial.txt` | 安装会话串口打点（含 format 后二次 `fs_init`、FAT 缓存、builtins/pkg 播种、clean poweroff）。`.txt` 为可入库副本。 |
| `install-ls-bin.txt` | 安装会话 `ls /bin` 屏幕文本（32 entries，对照用）。 |
| `install-shell.png` | 安装会话 Shell 截图（对照用）。 |
| `../run_i1.py` | 本次验证自动化驱动（install / cold 两阶段，含 `/tmp` 暂存与 multiboot 头适配）。 |

> `*.img`、`*.log` 按仓库 `.gitignore` 规则不入库，仅留存在本目录；其路径、大小、sha256 已在本报告记录。

## 7. 未完成 / 偏差

- 无“无盘冷启动”未完成项：无 ISO 冷启动已到达 Shell prompt 并进块桌面，`/bin` 已从盘内读出。
- 偏差：本机 QEMU 未附带 `qemu-img`，镜像以 `truncate` 创建；raw 格式与 `qemu-img create -f raw` 等价。
- 偏差：冷启动内核经 `-kernel` 多引导加载（非 BIOS 直接引导硬盘扇区）；本仓库内核为扁平 multiboot 二进制，盘上未写 MBR 引导链，这是既有架构，本次未改动。
- 仓库源码零改动，故无独立“代码修复 commit”；证据与驱动脚本见提交记录。
