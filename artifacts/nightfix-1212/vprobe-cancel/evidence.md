# T-2026-12-12-04 证据：instwiz Esc 取消恢复 IB:ui-confirm + 退 Shell

- 日期：2026-12-12 08:2x（NIGHT-20261212c）
- 分支：`feat/integrate-1212`
- 载荷：`kernel.bin` sha256 前 16 位 `9de7219e29681ecf`（全量 `9de7219e29681ecfdb7290ab1ab38d8fd0be3209f8ebeab5197d16ac4bfcd3e5`）；`catos.iso` `f3a46b6b083d2323`
- 提交：`93c96fa`（instwiz 产品侧）、`870fde3`（测试次序微调，单列说明）；**仅本地 commit，未 push**

## 1. 现象（修前定性，不重查）

wizard-first 会话（光盘启动 + 目标盘未成型）串口实测：

```
IB:ui-open → IB:ui-step=lang → IB:ui-step=disk → IB:ui-step=confirm
→ IB:install-begin target=0 sectors=131072 → IB:install-ok
```

**没有 `IB:ui-confirm`**；驱动 `reach_text_shell` 的 `esc → ret → ret` 期望「Esc 弹确认框、Enter 取消」，但按键被当作“下一步”，向导被推进成真实安装，`reach_text_shell` 等 120 s 拿不到 prompt → vprobe rc=3 / e3 超时。

## 2. 根因（两层，实测钉死）

1. **instwiz 确认浮层语义回归**：浮层内 Esc 走 `iw_continue()`（返回向导），而不是取消退出；确认浮层里只有 Enter 能 `iw_quit("cancel to=shell")`，第二次取消路径断在 Esc。
2. **门禁调用次序**（实测证明修好 instwiz 后仍需微调，故单列 commit `870fde3`）：`vprobe_regress.py` / `e3_regress.py` 在 `reach_text_shell()` 之前先调 `force_text(s)`。`force_text` 的盲打 `text / ret / y / ret`（最多 3 轮）在 wizard-first 会话里被向导键钩吞掉：两个 Ret 把 lang→disk→confirm 一路推进，confirm 步的 Ret 直接触发 `iw_btn_install()` 真实装盘；等 `reach_text_shell` 的 Esc+Enter 到达时 `iw_installing=1` 已吞键，取消无从触发。调试复刻（端口 4472）串口序列：

```
IW:key 116/101/120/116 (text) → 10 → IB:ui-step=disk
IW:key 121 (y) → 10 → IB:ui-step=confirm
IW:key 116/101/120/116 → 10 → IB:install-begin … IB:install-ok
```

对照复刻（先 `reach_text_shell` 后 `force_text`，端口 4473）：

```
IB:ui-open
IB:ui-step=lang
IW:key code=27 step=0 confirm=0
IB:ui-confirm cancel
IW:key code=10 step=0 confirm=1
IB:ui-cancel to=shell
REACH_SHELL= True
```

## 3. 修复口径

### 3.1 instwiz 产品侧（`kernel_v25/src/gui/instwiz.c`，`93c96fa`）

- 非确认态 Esc → `iw_ask_cancel()`：发 `IB:ui-confirm cancel`，落二次确认浮层（单次 Esc 不能直接退出，防误触）。
- 确认浮层内：**Esc（第二次取消）或 Enter 都走 `iw_quit("cancel to=shell")`** 退到文本 Shell；「继续安装」按钮 `iw_btn_continue` 返回向导。
- 未改 `tests/qemu_driver.py` 的 `esc → ret → ret` 按键序列。

### 3.2 测试次序微调（`870fde3`，单列 commit）

- `vprobe_regress.py` / `e3_regress.py`：`force_text(s)` 从 `reach_text_shell()` 之前移到成功退到 Shell 之后；盲打不再经过向导钩子。
- `reach_text_shell` 本身的按键序列、超时判据一字未改。

## 4. 修后门禁串口（干净构建，新鲜空盘）

### vprobe（`vprobe-boot.serial.txt`，门 `artifacts/gate/NIGHT-20261212c/vprobe.log`）

```
IB:installed=no
IB:ui-open
IB:ui-confirm cancel
IB:ui-cancel to=shell
```

无 `IB:install-begin`、无 `IB:install-ok`。

结果：`steps=10 ok=10 fail=0`
（format / bin-has-vprobe / fr / cat / hw / str / strcpy / wr / fw / pw 全 PASS），**vprobe GREEN 10/10**。

### e3（`e3-boot.serial.txt`，门 `artifacts/gate/NIGHT-20261212c/e3.log`）

```
IB:installed=no
IB:ui-open
IB:ui-confirm cancel
IB:ui-cancel to=shell
```

无 `IB:install-begin`。

结果：`steps=2 ok=2 fail=0`（badptr / conc 全 PASS），**e3 GREEN 2/2**。

## 5. 复跑命令（原样）

```
sh tools/gate_all.sh --no-build --subset "vprobe" --out artifacts/gate/NIGHT-20261212c
sh tools/gate_all.sh --no-build --subset "e3"     --out artifacts/gate/NIGHT-20261212c
```

构建：`sh build.sh iso`（默认配置；未清 `kernel_v25/build`）。

## 6. 遗留 / 观察项

- 其余 `tests/*.py` 中调用 `force_text` 的套件（桌面/像素/类探针）走已装盘或 preview 会话，本轮未逐一排查；如出现同类向导误推进，按本次次序口径处理。
- 未纳入本轮 commit：`artifacts/render-1211/`、`artifacts/delivery/*.bundle`、工作树 `chrome.c` 他人 WIP 探针夹具，保持原样。
