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
