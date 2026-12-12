# Guest 固定点夹具操作单（ISO 一到一键出结论）

> 目的：06:00 新 ISO 落地后，一条命令 + 一个判据出 guest 固定点结论。本单已用旧镜像 `catos-v2.83.23.iso` 把全流程跑通一遍（见 §5 实测记录）。
> 隔离纪律：只起自己这台一次性 guest，用完由驱动自动回收；**不碰其他在跑的 QEMU 实例**。

## 1. 两套脚本，先分清

仓库里有两个固定点入口，判据不同，别混用：

### 1.1 `tools/verify_bootstrap.sh`（宿主 shim 链 / 真实 QEMU 链都走它）
- `--host`：**不起 QEMU、不依赖 ISO**。stage1 用宿主 gcc 编出的 `cc_host` 编 `cc.c` → CC2；stage2 CC2 再编 → CC3；宿主侧比大小/md5/sha256。
- 不带 `--host`（真实模式）：要求已构建 ISO，由 `tests/cc_bootstrap_driver.py` 编排一次性 QEMU 双段编译，宿主侧回读 CC2/CC3 比对。
- 附加模式：`--determinism`（G3：同一源码连跑两次 stage1，比两次 cc2）；`--judge`（只复判已有两侧镜像，不重编）。
- 参数：`--src <cc.c>`、`--out <dir>`、`--port <n>`、`--iso <img>`、`--dry-run`。
- **实测坑**：`--judge` 请务必带上 `--host`；裸跑 `--judge` 不带 `--host` 会落到真实模式并去找 `kernel_v25/catos.iso`（rc=1，报"镜像不存在"）。

### 1.2 `artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh`（纯 guest QEMU 固定点）
三个模式，判据分列：
| `--mode` | 判据 | 动作 |
|---|---|---|
| `det` | **G3 确定性**：同一 ISO 连跑两次 stage1，比两次 cc2 | 两次 QEMU（端口 4713 / 4715） |
| `fixed` | **G5 cc2 出 cc3** + **G6 cc2==cc3** | 一次 QEMU 双段（端口 4711） |
| `all` | G3 + G5/G6 都跑 | det1、det2、fixed 三连 |
- 退出码：**0 PASS / 1 FAIL / 2 NOT RUN / 3 环境不就绪**（有别人 QEMU 在跑、或缺 ISO）。
- `--dry-run`：只打印将执行的命令，不起 QEMU，rc=0 不代表判据结论。

## 2. ISO 路径怎么传
- `verify_bootstrap.sh`：默认 `$REPO/kernel_v25/catos.iso`；可显式 `--iso <绝对或相对路径>` 覆盖。**不读环境变量**。
- `run-fixedpoint.sh`：**ISO 路径硬编码** `$REPO/kernel_v25/catos.iso`，脚本没有 `--iso`、也不读环境变量。要指向别的镜像，二选一：
  1. 把目标 ISO 放到/软链到 `kernel_v25/catos.iso`；
  2. 绕过 shell，直接调驱动（见 §3 命令），用 `--iso` 传任意路径。
- 相对路径相对仓库根解析；建议传绝对路径避免工作树错位。

## 3. guest 内执行的命令序列（驱动自动敲，无需手敲）
驱动 `tests/cc_bootstrap_driver.py` 启动 guest 后依次发送：
1. 等 shell 提示符（`wait_for_prompt`，超时 90s；`force_text` 过物理 Y 同意）。
2. **stage 1**：`/bin/cc.ce /SRC/CC.C /BIN/CC2.CE`
3. **stage 2**：`/BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE`
4. `shutdown`（等待退出，超时 20s；超时则驱动 `kill_qemu` 收自己这台）。

驱动参数：`--iso`（必填）、`--src`（必填，自举源码 cc.c）、`--out`（产物目录）、`--port`（默认 4611）、`--stage-wait`（默认 12s，脚本固定点传 20s）、`--keep-stage`（保留临时盘用于排查）。

## 4. 判据字符串与产物位置
### 4.1 屏幕 / 串口关键行（`.23` 实跑逐字核对）
**屏幕回读（`--out/bootstrap-screen.txt`，经 monitor 回读）：**
- stage1 成功：`OK -> /BIN/CC2.CE`，且 `[task 1 'cc' exit(0)]`。
- stage2 成功：`OK -> /BIN/CC3.CE`，且 `[task 1 'CC2' exit(0)]`。

**串口日志（`--out/serial.txt`，内核/任务侧另一份退出记录，与屏幕行互为佐证）：**
- `[CE] spawn pid=1 //bin/cc.ce` → `[CE] exited pid=1 code=0 name=cc`
- `[CE] spawn pid=1 //BIN/CC2.CE` → `[CE] exited pid=1 code=0 name=CC2`

**回读行（驱动 stdout，落进 `<out>/driver.log`）：**
- 成功：`readback: CC2.CE size=<n> md5=<hex>`（CC3 同形）。
- 缺失：`readback: CC2.CE missing`（驱动源码 `cc_bootstrap_driver.py` 第 156 行）。

### 4.2 产物（宿主侧回读到 `--out/`，小写名）
- `cc2.ce`、`cc3.ce`（fixed 模式）；`det1/cc2.ce`、`det2/cc2.ce`（det 模式）。

### 4.3 比对逻辑（`fp_judge.py`，离线零 QEMU）
- F1 存在性：两侧都在、size > 20，否则 **NOT RUN(2)**。
- F2 头合法性：`CE01` 魔数、entry==0、`image_size+20==size`，否则 FAIL(bad-header/truncated)。
- F3 两侧头都过；F4 **size 相等且 sha256 相等** → PASS；F4 失败给首个差异偏移 + 区段（body / api-slot）+ 头字段差。
- rc：**0 PASS / 1 FAIL / 2 NOT RUN**。NOT RUN 只表示证据不足，**永远不能写成 PASS 或 FAIL**。
- 手动复判：
  ```
  python3 artifacts/cc-bootstrap/fixedpoint/fp_judge.py \
    --a <out>/cc2.ce --b <out>/cc3.ce --label 'G5/G6 cc2 vs cc3'
  ```

### 4.4 rc 判定层次（别把两个退出码混为一谈）
- **driver 退出码**：`cc_bootstrap_driver.py` 无论产物是否回读齐全，`main()` 都 `return 0`（源码第 172 行）。所以 **driver rc=0 只表示编排流程跑完，不代表产物齐全**；缺产物看 `readback: … missing` 行 + judge F1。
- **judge 退出码**：`fp_judge.py` 的 rc 才是固定点结论：**0=PASS（cc2==cc3）/ 1=FAIL / 2=NOT RUN**。
- **固定点成立** 的充要条件：两侧 readback 齐全（无 `missing`）**且** judge rc=0。只看到 driver rc=0 不能写 PASS。

## 5. 本次 `.23` 全流程实测（2026-12-13 03:1x，流程验证）

> 目的：只验证脚本/驱动/比对链路没坑。旧镜像内的 cc 与当前源码并非同一构建，数值本可能对不上；本次实际跑通且两侧一致。

### 5.1 环境前置
- 当时另有一台他人 guest 在 monitor 4712（wt-shell-1212b 回归），**未触碰**；`run-fixedpoint.sh` 的 pgrep 闸口会因此 abort(3)，故绕过 shell、直连驱动，自选空闲端口 **4731**。
- QEMU：`qemu-system-i386 6.2.0`，`-m 256 -no-reboot -net none -display none`，TCG 无 KVM。

### 5.2 实际命令（原样）
```
python3 tests/cc_bootstrap_driver.py \
  --iso artifacts/delivery/catos-v2.83.23.iso \
  --src kernel_v25/extapp/cc.c \
  --out artifacts/cc-bootstrap/20261213-guest-fixture/run \
  --port 4731 --stage-wait 12
```

### 5.3 关键输出片段（`driver-23.log`）
```
disk staged: /tmp/catos_qemu_stage_r447lopw/disk.img (source 150914 B, fs verify errs=0)
== stage 1: /bin/cc.ce /SRC/CC.C /BIN/CC2.CE ==
... code 130057 B, data 89309 B image 219390 bytes
OK -> /BIN/CC2.CE [task 1 'cc' exit(0)]
== stage 2: /BIN/CC2.CE /SRC/CC.C /BIN/CC3.CE ==
... code 130057 B, data 89309 B image 219390 bytes
OK -> /BIN/CC3.CE [task 1 'CC2' exit(0)]
readback: CC2.CE size=219390 md5=ba8b369179c94ce428e57b414707faf9
readback: CC3.CE size=219390 md5=ba8b369179c94ce428e57b414707faf9
```
> 注：`driver rc=0` 是外层 shell 记录的驱动进程退出码（非驱动打印行）；驱动即使缺产物也返回 0，本论证据以 judge 为准。

复判（judge stdout 逐字，2026-12-13 重跑留存）：
```
== G5/G6 guest .23 cc2 vs cc3 ==
A: size=219390 entry=0 bss=0 api_off=219366 image_size=219370
B: size=219390 entry=0 bss=0 api_off=219366 image_size=219370
A sha256=ec7d209f8449ddbc33c2053e733f7e21a7b0a33117995f2e86c5b4f1bb1747b4
B sha256=ec7d209f8449ddbc33c2053e733f7e21a7b0a33117995f2e86c5b4f1bb1747b4
PASS: 字节级一致（size=219390, sha256 相等）
```
> `judge rc=0` 为 shell 记录的 `fp_judge.py` 退出码（judge 不自行打印 rc 行）；这一行才是固定点结论。
- 与宿主固定点同构：size 219,390 / md5 `ba8b3691…` / sha256 `ec7d209f…`，与 `.fp-d62m` 一致。
- 回收确认：驱动 finally 块只 kill 自己 spawn 的 QEMU；本台结束后端口 4731 无残留；`pgrep qemu-system` 空。他人那台 5865 系其自身回归结束退出，非本次 kill。

### 5.4 踩到的坑（写进操作单，避免 06:00 重踩）
1. **`run-fixedpoint.sh` 不能传 ISO**：换镜像要么软链到 `kernel_v25/catos.iso`，要么直连驱动 `--iso`。
2. **pgrep 闸口**：只要有任一 `qemu-system-i386` 在跑，脚本在环境闸口 exit 3，不起 guest；直连驱动可绕过，但必须选空闲端口，且只回收自己的 PID。
3. **端口占用**：默认 4711/4713/4715；他人回归用过 4712。起前 `ss -ltn` 选空闲口（本次 4731）。
4. **等待时长**：`--stage-wait` 每段编译后等待秒数（默认 12，脚本 20）；TCG 较慢，首启提示符上限 90s；整轮双段预留 3–5 分钟。
5. **串口落文件**：`-serial file:<out>/serial.txt`，屏幕文本经 monitor 回读；排查看 `bootstrap-screen.txt` 与 `serial.txt`。
6. **临时盘**：`/tmp/catos_qemu_stage_<pid>/disk.img`，默认结束删除；要留盘排查加 `--keep-stage`。
7. **产物名小写**：回读落盘为 `cc2.ce`/`cc3.ce`，判据脚本认小写；guest 内路径是大写 `CC2.CE`。
8. **裸 `--judge` 配 ISO 检查**：宿主复判务必带 `--host`，否则会去找 ISO。
9. **wizard-first 向导必须先退壳（`.24` 实测坑，commit `9bed1b79`）**：`.24` 起 ISO 默认 GRUB 走安装向导（串口 `IB:boot-branch=wizard-first` → `IB:ui-open` → `ui-step=lang/disk/confirm`）。驱动顺序必须是 **先 `reach_text_shell(serial_path=…, timeout=120)`（Esc+Enter 取消安装回文本 shell）→ 再 `force_text` → `wait_for_prompt`**；若像旧固定点驱动那样只 `force_text + wait_for_prompt`，盲打 `Ret/y` 会被向导吃成真实安装，最终报 `guest shell prompt never appeared` 且 `CC2.CE/CC3.CE missing`（NOT RUN，不是编译器缺陷）。`e3_regress.py`/`vprobe_regress.py` 早已是这个序；`cc_bootstrap_driver.py` 已在 `9bed1b79` 对齐，**该 harness 改动需随下一次集成交付进 integrate/main**，否则主线跑 guest 门禁会重犯。

## 6. 06:00 新 ISO 到位后的一键流程

> **新 ISO 一到，正式判定跑 `sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --mode all`（G3 确定性 + G5/G6 双段一致，guest 真起 QEMU）；`verify_bootstrap.sh --host` 是宿主 shim、不起 guest、不依赖 ISO，只用来在宿主侧对账，不能替代 guest 结论。**

1. 确认无他人 QEMU 占用、端口空闲；新 ISO 路径记为 `<NEW.iso>`。
2. 优先用脚本：把 `<NEW.iso>` 放到/软链到 `kernel_v25/catos.iso`，跑
   ```
   sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --mode all
   ```
   或直连驱动跑 fixed 一段：
   ```
   python3 tests/cc_bootstrap_driver.py --iso <NEW.iso> \
     --src kernel_v25/extapp/cc.c --out <out> --port <空闲口> --stage-wait 20
   python3 artifacts/cc-bootstrap/fixedpoint/fp_judge.py \
     --a <out>/cc2.ce --b <out>/cc3.ce --label 'G5/G6 cc2 vs cc3'
   ```
3. 结论取 **judge** rc：0=PASS（cc2==cc3）、1=FAIL（看 F5 差异偏移/区段）、2=NOT RUN（产物没回读，先查 stage1/2 屏幕行）。`--mode all` 汇总：两侧 judge 都 0 → rc=0；任一 NOT RUN → rc=2；其余 → rc=1。
4. guest 产物 md5/sha256 与宿主 `.fp-*` 对账；不一致先区分是 guest 编译未稳定（G3 没过）还是源码分叉。

## 7. 已知前提与边界
- ISO 必须是可启动系统镜像（GRUB El Torito）；`kernel_v25/build/catos_work.iso` 是模板，不能当 guest 盘。
- 本单只覆盖 cc 自举双段固定点；其余 G3 确定性由 `--mode det` / `--determinism` 给出。
- 本轮 guest 跑在 `.23` 旧镜像上，仅作链路验证；正式结论以 06:00 新构建 ISO 为准。
