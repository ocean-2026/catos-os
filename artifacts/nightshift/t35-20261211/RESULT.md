# T-2026-12-10-35 收口证据（2026-12-11 00:03–00:35）

## 结论

ce 门 A11 夜间红灯是**门禁判据缺口**，不是内核回归。修判据后全量 14 门 GREEN，交付候选 ISO 按三段式出件。

## 凭据：旧判据为什么错

`artifacts/gate/NIGHT-20261211/ce-j8/A11-pipe-abuse.txt` 原文（本轮未改写，原样留档）：

```
  ATK-DONE
  [task 1 'ATKPIPE' exit(0)]
root@catos:/# faultinfo
  boot: previous boot did not finish cleanly (boot #0x00000001)
root@catos:/#
```

`faultinfo` **有应答**且**提示符回来了**。旧判据 `alive = ("last fault" in txt) or ("fault recorded" in txt)` 只认故障记录，于是把"答复内容不是故障记录"读成 "the console is dead" → C5 → ce 红 → 整轮 RED。

## 修法（`tests/crash_attack.py`，提交 `a89a5fe`）

1. `PROMPT_RE` 由 `catos:[^\n]*\$` 改为 `catos:[^\n]*[#$]`（root 提示符是 `#`）。
2. 新增 `shell_liveness(txt)`：`alive = fault_dump or prompt_back`；`boot_dirty`（`previous boot did not finish cleanly`）单独记录，不再当"无应答"。
3. `rec.detail` 增加"只回了引导洁净度行（prompt back=…）"，便于下一轮不重复误读。

### 这是修判据、不是放宽红线（三组反向断言）

`liveness_assert.py` / `liveness_assert.out`（宿主合成字符串，不依赖 QEMU）：

- 空屏 → `alive=False`，仍映射 C5；
- 只有 boot 洁净度行、无提示符 → 不因该行判活；
- 有提示符（`root@catos:/#`）或 `last fault:` → `alive=True`。

## 门禁证据（真跑）

`artifacts/gate/NIGHT-20261211b/`（分片 8 片 + finalize，--no-build 复用同一构建）：

```
booted payload sha256 = 199701bf46293f7a5af5e64e053ab560abec7203ba6e330455229f12b27c2b32
logs verified   = 14/14
log content     = OK
pixel groups    = all groups PASS
source HEAD     = a89a5fe66ca9aa16593316a2d77c43944d1484bd
install-boot    = NOT_RUN   (第 15 门，不计入 14/14)
RESULT = GREEN
```

- ce 门：`RESULT=PASS`；A11 `OK`（49.9 s，detail 含 "prompt back=True"）、A16 `OK`（10/10 拒绝）。
- `check_link_layout.py kernel_v25/build/kernel.pe --strict` RC=0；`[link] _bss_end = 0x01a41898`，arena 窗口 `[0x02000000,0x02800000)`。
- 门禁时工作树有一条未跟踪项（本证据目录），内核源码零改动：`git diff --stat HEAD -- kernel_v25/` 为空；被测判据指纹见 `liveness_assert.out` 同批记录。
- 交付候选：`catos-v2.83.10.iso` 12,775,424 B / `42bf0f368809d61c…`，`verify_iso_payload` = MATCH，与门禁首行 sha 三方一致。

## 顺带收口（问题清单 §37）

| 编号 | 裁定 | 依据 |
|---|---|---|
| #56 | 关闭（gfind 复用原型符号，`kernel_v25/extapp/cc.c:2719`） | 随合并 `c83188d` 进入本载荷，14/14 GREEN + strict RC=0 |
| #57 | 关闭（空 case 体跳转回填，`cc.c:2292-2344`） | 同上；宿主 `pick()` 357→199 见 §36 |
| #58 | 构建/门禁侧关闭（`g_ex_psz` 步长缩放，`cc.c:1000/1271-1273`） | 同上；**QEMU 内 cc2==cc3 真链路仍未跑**，留 B1 轮 |

## 仍未关（不许当已通过）

1. `install-boot` 第 15 门：连续两轮绿后再议并入计数，本轮 NOT_RUN。
2. #58 / §18 B1 的 QEMU 内固定点真链路：需独占 QEMU 跑 `run-fixedpoint.sh --mode all`；B1 常量（`a4e4c69`）**不得并入已验载荷**，走 `artifacts/cc-bootstrap/20261211-heap1m/RUNBOOK.md`。
3. T-23 正式安装器盘态、T-32 收尾、T-34 记事本/设置行预览态真实点击取证：均需各自窗口，本轮未动。
4. 仍未判定项只有一条（B1 固定点真链路），缺的是"独占 QEMU 的一轮真跑"，未跑前不写通过。

## 提交

`87ea22e`（门禁台账）→ `982d509`（问题清单 §37）→ `ad74aa5`（待办总表回填）；均为本地提交，22:00–06:00 窗口内**未 push**、未同步 `D:\CatOs`、未使用任何凭证。

---

## 子代理复核记录（2026-12-11 00:06–00:31，feat/install-line）

### 复核方式与执行命令

开工时 detached nohup 分片轮（`/tmp/gateB.sh`）已在本工作树独占 QEMU；经裁定走 A 路：**不起第二个 qemu**，只读等待其自然跑完 + `--finalize`，复用 `artifacts/gate/NIGHT-20261211b/` 证据。本轮我亲自执行的宿主侧命令：

```
python3 -m py_compile tests/crash_attack.py                         # RC=0
python3 artifacts/nightshift/t35-20261211/liveness_assert.py        # 6/6 PASS
python3 kernel_v25/tools/check_link_layout.py \
    kernel_v25/build/kernel.pe --strict                              # RC=0
```

门禁侧命令（分片轮，逐片 RC=0，FINALIZE RC=0）：

```
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset ce
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset e3
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset vprobe
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset pixel
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset "drag dedup kinds"
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset "stack-stack stack-region stack-flip"
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset "stack-ztwo stack-window stack-menu"
sh tools/gate_all.sh --no-build --out artifacts/gate/NIGHT-20261211b --subset link
sh tools/gate_all.sh --finalize --out artifacts/gate/NIGHT-20261211b
```

### 构建与 strict 校验结果

- 构建：`(cd kernel_v25 && sh build.sh iso)`，`build.log` 末尾 `EXIT=0`；ISO 12,775,424 B。
- booted payload（镜像内 kernel.bin）sha256：
  `199701bf46293f7a5af5e64e053ab560abec7203ba6e330455229f12b27c2b32`（offset 10725376，size 2007416，`RESULT=MATCH`）。
- ISO sha256：`42bf0f368809d61c051737e456ba86bc5ffa16019e0502a0db9c1dbbceb839f2`；PE sha256：`bc6246b24646ca98dd42a9c54a8f26dd29e677e147ffbd86f0a296deeaa52167`。
- strict：**RC=0**，`_bss_end = 0x01a41898`，arena window `[0x02000000, 0x02800000)`，`layout OK`。

### 被测判据文件指纹

```
075a7325d472768255fbd8572d75ee57734120d962b252f9e012bf5a0874eff2  tests/crash_attack.py
```

工作树 blob 与 `a89a5fe:tests/crash_attack.py` 摘要一致。**内核源码零改动**：
`git diff --stat 6d07ecd HEAD -- kernel_v25/` 为空；`a89a5fe` 只碰测试判据，`87ea22e` 只碰证据。

### 宿主合成断言（`liveness_assert.out`，6 组全 PASS）

| # | 合成屏幕 | 期望 alive | 实测 | prompt_back | boot_dirty |
|---|---|---|---|---|---|
| 1 | user `$` 提示符 + `last fault` | alive | True | True | False |
| 2 | 仅 boot 洁净度行 + root `#` 提示符（无 fault） | alive | True | True | True |
| 3 | 空屏（无 fault、无提示符） | 非 alive | False | False | False |
| 4 | 仅 boot 洁净度行、无提示符、无 fault（守卫） | 非 alive | False | False | True |
| 5 | 只有 fault 记录、无提示符（守卫） | alive | True | False | False |
| 6 | root `#` 提示符、无 fault（守卫旧正则漏 `#`） | alive | True | True | False |

源码断言保留：`if rec["result"] == "OK" and not alive` 仍在 `run_one()`，真·无应答依旧落 C5。

### 14 门逐门结论（payload `199701bf`）

| # | 门禁 | 结论 | 依据 |
|---|---|---|---|
| 1 | ce | GREEN | 单源检查 PASS；A11 OK、A16 OK；N5 fsck 11/11 PASS |
| 2 | e3 | GREEN | steps=2 ok=2 fail=0（badptr、conc） |
| 3 | vprobe | GREEN | steps=10 ok=10 fail=0 |
| 4 | pixel | GREEN | 10 组全 PASS：dark/dots/dots-hc/dots-term/tbar-keys/dlg/corner/st-grow/im-grow/br-grow |
| 5 | drag | GREEN | SUMMARY 2/2 PASS（deny、drag） |
| 6 | dedup | GREEN | RESULT=PASS np=1 im=1 unknown=0 |
| 7 | kinds | GREEN | KINDS ok n=6 miss=0 |
| 8 | stack-stack | GREEN | STACK_BUTTON=GREEN |
| 9 | stack-region | GREEN | REGION_CLOSE=GREEN |
| 10 | stack-flip | GREEN | RAISE_FLIP=GREEN |
| 11 | stack-ztwo | GREEN | ZORDER_TERM=GREEN |
| 12 | stack-window | GREEN | WINDOW_INK=GREEN |
| 13 | stack-menu | GREEN | MENU_SEL_ROW=GREEN |
| 14 | link | GREEN | strict layout OK，RC=0 |

14 份日志首行 SHA256 全部等于 `199701bf…27c2b32`；SUMMARY `logs verified = 14/14`、`log content = OK`、`RESULT = GREEN`。第 15 门 install-boot NOT_RUN，不计入 14/14。

### ce 门 A11 / A16 detail 原文

- **A11 pipe-abuse → OK**：
  > attack completed (ATK-DONE); faultinfo answered the boot-cleanliness line only (prompt back=True)

  CPU `EIP=01000312 IF=True stuck=False`（与上轮 RED 快照同 EIP、同 IF：行为未变，变的只是判据）。
  上轮 RED detail 原文：
  > attack completed (ATK-DONE) -- but the shell no longer answers faultinfo: the console is dead

- **A16 ce-loader → OK**：
  > all 10 crafted headers rejected

  8 个回 `cannot load (err -5)`；BAD5/BADA 由自身 ring3 fault 被杀（eip=0x02000000），提示符均回来。summary.json：`2 attacks, 0 not-OK, 185.4 s`。

### 收口四条核对

- [x] SUMMARY `logs verified = 14/14` 且 `RESULT = GREEN`
- [x] 14 份日志首行 sha 全部 = `199701bf…27c2b32`
- [x] `git diff --stat HEAD -- kernel_v25/` 为空
- [x] 工作树改动仅判据文件（已入 `a89a5fe`）+ 本次证据目录，无其它源码改动

### 关闭判定与残留

**T-2026-12-10-35 能关。** 仍需人眼/真机确认（不阻断）：

1. A11 活性仅由提示符 + boot 洁净度行佐证；建议人眼再交互一条普通命令（如 `ls /bin`），确认 shell 不是只回显提示符。
2. 本轮仅 `199701bf` 单轮 14/14；关键判据可再复跑一轮复核（非阻断）。
3. install-boot 第 15 门 NOT_RUN，待连续两轮稳定绿后再议并入。
4. A16 中 BAD5/BADA 为 ring3 自 fault 被杀而非 -5 拒绝，属 loader 既有容错口径，本轮未改动，备查。

### 提交号与工作树

- `a89a5fe` fix(tests) 判据修正（仅 `tests/crash_attack.py`）；`87ea22e` 门禁证据；`982d509` / `ad74aa5` docs 台账。
- 复核前工作树 CLEAN，仅本次新增证据目录未跟踪；提交后应 CLEAN。只 commit，未 push。
