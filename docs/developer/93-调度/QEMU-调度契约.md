# QEMU 与构建资源调度契约（多代理并行期，2026-12-14 起）

MainAgent 是资源仲裁者。四条并行线共用一台云主机、一套 QEMU/BIOS、一块 256 MB 客态内存，
**唯一真正稀缺的资源是 QEMU 实例（尤其门禁里的 pixel/drag/locktest 段）**。任何代理绕过本契约
直启 QEMU，都会让其它代理的门禁结论失真（表现为 8~15 fps 的假红/假绿）。

## 1. 工作树与分支（已建好，直接进）

| 线 | 工作树 | 分支 | 主要产出 |
|---|---|---|---|
| `pf-hunt` | `/home/user/work/pf-hunt-1214` | `feat/pf-hunt-1214` | #PF 根因 / 最小复现 / 修复 |
| `gui-safety` | `/home/user/work/gui-safety-1214` | `feat/gui-safety-1214` | 越界夹紧 + 选区字段 + clamp |
| `gui-anim` | `/home/user/work/gui-anim-1214` | `feat/gui-anim-1214` | 帧节拍 + fling + stagger |
| `cc-b5` | `/home/user/work/cc-b5-1214` | `feat/cc-b5-1214` | 回收刀 + fn 宏 + 300/300 |

硬规则：

1. **只在自己的工作树里改文件**。不许碰 `/home/user/Doubao/chats/38453665424926722/CatOs`（main 工作树，归 MainAgent）。
2. **只 commit 到自己的分支，禁止 push，禁止 merge 到 main**。合并由 MainAgent 统一做。
3. 各自 `artifacts/` 天然隔离（相对路径落在各自工作树），**不要写绝对路径到别人的 artifacts**。
4. 构建产物各自 `kernel_v25/build/`，互不影响；ISO 也各自 `kernel_v25/catos.iso`。

## 2. QEMU 租约（强制）

```sh
sh tools/qemu_lease.sh acquire <owner> 20     # 阻塞直到拿到，默认最多等 20 分钟
... 跑 QEMU / 门禁 ...
sh tools/qemu_lease.sh release <owner>        # 失败也要释放
sh tools/qemu_lease.sh status
```

- `owner` 用线名：`pf-hunt` / `gui-safety` / `gui-anim` / `cc-b5`。
- 单次持有 **≤25 分钟**；批处理按"每批 ≤20 分钟微批次"切，批间主动 release 让别人插队。
- 租约到期自动失效，不需要属主在场；**到点还占着**会被下一个 acquire 回收，届时你的门禁会被打断——所以自己看着时间。
- 只有 MainAgent 可以 `force` 强制接管（用于某条线卡死时）。

## 3. 端口与串口（防撞）

| 线 | monitor 端口段 | 串口日志 |
|---|---|---|
| `pf-hunt` | 4741–4750 | `artifacts/<线>/serial-*.log` |
| `gui-safety` | 4701–4710 | 同上 |
| `gui-anim` | 4721–4730 | 同上 |
| `cc-b5` | 4761–4770 | 同上 |

- 端口用完即关（`-monitor tcp:...,server,nowait` 关进程即释放）。
- 禁止使用 4444/4481/4760（已被既有探针/门禁占用）。
- 禁止共用磁盘暂存镜像名：一律 `/tmp/catos_<线>_*.img`。

## 4. 优先级与抢占

1. `pf-hunt`（#PF 阻塞一切重绘类验证，最高优先；动画线在 PF 未闭前不得宣称"性能达标"）
2. `gui-safety`（越界写是安全项，仅次于崩溃）
3. `gui-anim`（性能/手感）
4. `cc-b5`（客态自举那一段才需要 QEMU，其余全离线）

抢占语义：高优先线 acquire 时若发现低优先线持有租约，**不直接抢**，先等 ≤10 分钟；
仍不放则通知 MainAgent 仲裁（MainAgent 可 `force`）。低优先线一旦看到 `status` 显示被别人 force，必须立刻停 QEMU 动作、保存现场。

## 5. 门禁纪律（避免 4 倍成本）

- 开发中只跑**相关子集**：`sh tools/gate_all.sh --no-build --out <dir> --subset "<门名>"`。
- 每条线**完成时跑一次全量 15 门**（带构建），拿租约跑，跑完立刻 release。
- `--finalize` 要求该片带构建，否则新假红 `missing:build`。
- pixel 门偶发落 640x400 回退模式（假红），补跑一次即绿；**判假红前先看 `frame=`**。
- 门禁日志必须过 `tools/gate_logcheck.py` 的内容级校验，不许只看退出码。

## 6. 交付给 MainAgent 的格式

每条线收尾必须给：分支名 + HEAD sha + 改动文件清单 + 度量（前后对比数字）+ 门禁目录路径 + 未解决项。
MainAgent 据此逐条合并、跑合并态全量 15 门、出 ISO、走双审。

## 7. 已知环境坑（别重复踩）

- 跑 QEMU/门禁前必须 `PATH=/home/user/bin:$PATH`（非交互 shell 不读 `~/.bashrc`）。
- 云主机可能整机重启；长任务用 `setsid nohup ... &` + 短轮询，别在前台 `wait`。
- `verify_iso_payload.py <iso> <blob>` 才是真实文件名（`verify_iso_pe.py` 是旧名）。
- ISO 无盘启动会进 install-first 向导，探针等 shell 会超时——测试要带已格式化磁盘。

## 8. 第七轮线表（2026-12-14 21:20 重派）

第一轮四线（pf-hunt / gui-safety / gui-anim / cc-b5）派单后 78 分钟：零 commit、零源码改动，子代理目录只落 1 个、轨迹自 19:58 起不再更新。判定**派单未落地**，三条 organizer 查回 `entity not found`（早已不活跃）。本轮改为**单执行体直接动手**。

| 线 | 工作树 | 分支 | 基线 | QEMU 需求 |
|---|---|---|---|---|
| pf-hunt | `/home/user/work/pf-hunt-1214` | `feat/pf-hunt-1214` | `f298b4e8` | 最高优先，可长持 |
| gui-fix | `/home/user/work/gui-fix-1214` | `feat/gui-fix-1214` | `c4cbd7a3` | 收尾短窗（pixel / 选区门） |
| audio-codec | `/home/user/work/audio-codec-1214` | `feat/audio-codec-1214` | `c4cbd7a3` | 收尾短窗 |
| smp-uplift | `/home/user/work/smp-uplift-1214` | `feat/smp-uplift-1214` | `c4cbd7a3` | 单窗 `-smp 2` |

排队未开：`cc-b5`（B5 300/300 + fn 宏预算）、`net-proof`（网络实测证据，≤15 分钟窗口）。

### 本轮新增硬规则

- organizer 必须**自己执行**，不得再下派；每批 ≤20 分钟，**20 分钟内必须落第一个 commit**（WIP 也算）。
- 首次回报必须含：已改文件清单 + `git log --oneline -1` + 下一步；空手回报视为未开工。
- 不需要 QEMU 的阶段先做，把租约窗口尽量留给 pf-hunt。
- 禁止 push、禁止改 `main`、禁止跨线改文件。
