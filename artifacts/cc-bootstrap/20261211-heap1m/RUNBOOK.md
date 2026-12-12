# B1（堆 2 MiB + cc 容器扩容）单独轮 RUNBOOK

- 适用轮次：2026-12-11 06:10 解禁轮（或 parent 排定的下一个独占 QEMU 窗口）
- 现状：常量已落 `feat/cc-bootstrap2`，commit `a4e4c69`（代码）+ `1e80424`（要点），**未合 install-line、未过 kernel 重链 / strict / 14 门 / QEMU 真链路**
- 为什么必须单独一轮：`catos-v2.83.10.iso`（payload `199701bf…`）刚验过 14/14 GREEN，B1 改的是内核用户堆几何 + cc 容器常量，属内核面变更，不许混进已验载荷

---

## 0. 口径（先读，防止把三件事混成一件）

| 项 | 判据 | 不成立时的说法 |
|---|---|---|
| 构建 | `build.sh iso` RC=0，`verify_iso_payload` = MATCH | 构建失败，不是"门禁红" |
| 布局 | `check_link_layout.py <pe> --strict` RC=0 且打印 `layout OK` | **必须带 pe 路径**，只给 `--strict` 会 exit 0 假通过（§34 已踩） |
| 门禁 | 14 份日志首行 sha == payload == 镜像载荷 | PARTIAL/ABORTED/NOT RUN 一律不算通过 |
| 自举真链路 | `run-fixedpoint.sh --mode all` 出 cc3，`fp_judge.py` PASS（cc2 与 cc3 md5+sha256 相等） | 只到宿主 `cmp` 不算；缺 cc3 = NOT RUN |

---

## 1. 起一棵干净工作树（别在 install-line 主树上改）

```sh
cd /home/user/work
git -C catos-merge worktree add ../b1-heap1m -b feat/b1-heap1m ad74aa5   # install-line HEAD
cd ../b1-heap1m
```

只取 B1 的两个文件（**排除** a4e4c69 里的 CURRENT.md / results.md 文档改动）：

```sh
git -C ../catos-cc-boot show a4e4c69:kernel_v25/extapp/cc.c          > kernel_v25/extapp/cc.c
git -C ../catos-cc-boot show a4e4c69:kernel_v25/include/paging.h     > kernel_v25/include/paging.h
git diff --stat        # 期望：正好 2 个文件
```

已核实：install-line HEAD 的 `cc.c` / `paging.h` 与 `3224d1c` **逐字节相同**，所以上面是干净覆盖，不会丢别人的改动。

## 2. 改哪几行（核对的清单，不是再改一遍）

| 文件:行 | 旧 | 新 |
|---|---|---|
| `kernel_v25/include/paging.h:104` | `USER_HEAP_MAX 0x150000u` | `0x200000u`（2 MiB） |
| `kernel_v25/extapp/cc.c:43` | `SRC_MAX = 139264` | `172032`（168 KiB） |
| `kernel_v25/extapp/cc.c:44` | `TOK_MAX = 28500` | `32500` |
| `kernel_v25/extapp/cc.c:69` | `TOK_HEAP = 28500` | `32500` |
| `kernel_v25/extapp/cc.c`（freestanding 变体） | `#define SRC_MAX (136*1024)` | `(168*1024)` |

**没有动的**：`USER_STACK_TOP` 仍是 `0x2350000`（栈上移是更早已落地的事）；`USER_STACK_SZ` 128 KiB；`USER_ARENA_END 0x2400000`。所以本轮的几何变化只有堆尾 `0x2200000 → 0x2300000`，guard gap `896 KiB → 192 KiB`。

注释债（不影响判据，顺手再做）：`kernel_v25/src/allocprobe.c:29-30` 上界仍写 512 KiB；`cc_self.c` 是冻结副本，本轮不动。

## 3. 构建与静态校验（一次构建，后面全部 --no-build 复用）

```sh
cd /home/user/work/b1-heap1m
( cd kernel_v25 && sh build.sh iso ) > /tmp/b1-build.log 2>&1; echo "build rc=$?"
python3 kernel_v25/tools/check_link_layout.py kernel_v25/build/kernel.pe --strict | tee /tmp/b1-strict.log
python3 tools/verify_iso_payload.py kernel_v25/catos.iso kernel_v25/build/kernel.pe   # 期望 MATCH
sha256sum kernel_v25/build/kernel.pe kernel_v25/catos.iso
```

**期望值（预测，跑完用实测替换）**

- `_bss_end`：**应与基线一致 `0x01a41898`**（±0）。理由：`SRC_MAX`/`TOK_HEAP` 的九项工作集全走 `cc_alloc()` 的堆，`grep -n '\[TOK_MAX\]\|\[SRC_MAX\]' kernel_v25/extapp/cc.c` 零命中，无静态数组随之变大；`USER_HEAP_MAX` 只进 `task.c` 的 VMA 宏，不新增静态符号。
- payload sha：**必然变**。`USER_HEAP_MAX` 与 `SRC_MAX`/`TOK_HEAP` 都是编进 `.text` 立即数与嵌入的 `cc.ce` 常量的，内核镜像字节一定不同；且 install-line 的基线 `199701bf…` 不能作为本轮期望值，本轮新载荷要重新记录。
- `kernel.bin`：预计 +0～几百字节（只有立即数变化，无新段）；ISO 尺寸变化同量级。**别把"载荷变了"当回归**，只有门禁红才是回归。

**最可能撞的坑（按概率排序）**

1. **strict 假通过**：漏写 pe 路径 → `nm --strict` 报错但脚本 `exit 0`。判据必须看到 `layout OK` 字样 + RC=0 两个都有。
2. **暖树陷阱**：手动 `build.sh` 前若残留 0 字节 `extapp/build/*.o` 或旧 exe，`ce_main` 不在镜像偏移 0，ce 门会红。`gate_all.sh` 自带清理，手跑要先 `rm -f extapp/build/*.o extapp/build/*.exe extapp/build/*.bin extapp/build/*.nobss.exe extapp/bin/demo.ce`（仓库根下 `extapp/`，与 `kernel_v25/extapp/` 不是同一处，两个都清）。
3. **VM 约 10 分钟自重启**：整轮门禁会被连坐（gate_all 注释里已写）。必须分片，每片 ≤10 min。
4. **堆几何**：2 MiB 已是天花板（`0x220000` 时 guard gap 只剩 64 KiB）。若 vprobe/ce 出现 `STACK OVERFLOW` 或 `brk` 越界新红，先看是不是某个用例子程序把堆吃到 2 MiB 顶到 `0x2300000`，不是就往 `1.5 MiB` 回退。
5. **G5 仍红**：`cc2==cc3` 还挂着 enum/typedef 第三层（#55 后续），B1 只负责"装得下"，**不负责"编得对"**。G5 红就如实记红，不许把 B1 判失败，也不许把 G5 判通过。

## 4. 门禁分片（顺序与预算，单实例）

```sh
OUT=artifacts/gate/B1-$(date +%Y%m%d-%H%M%S)
for s in "ce" "e3" "vprobe" "pixel" "drag dedup kinds" \
         "stack-stack stack-region stack-flip" \
         "stack-ztwo stack-window stack-menu" "link"; do
  echo "### SHARD $s $(date +%H:%M:%S)"
  sh tools/gate_all.sh --no-build --out "$OUT" --subset "$s" || break
done
sh tools/gate_all.sh --finalize --out "$OUT"
```

| 片 | 组成 | 预算（基线实测） | 关注点 |
|---|---|---|---|
| 1 | ce | 4.5 min（A11 50 s + A16 125 s + N5 fsck 两趟） | A11 判据已修，**必须 OK**；N5 第二趟 uptime 要大于第一趟 |
| 2 | e3 | 1.3 min | — |
| 3 | vprobe | 2.5 min | `fr` 跨页拷贝用例最吃堆，B1 后重点看这里 |
| 4 | pixel | 7 min | 用户堆变大不影响像素，若红优先怀疑暖树/布局 |
| 5 | drag + dedup + kinds | 2.3 min | — |
| 6 | stack 前三 | 2.6 min | — |
| 7 | stack 后三 | 2.8 min | — |
| 8 | link | 秒级 | 必须看到 `_bss_end` 与 `layout OK` |

收绿判据：`SUMMARY.txt` 同时有 `logs verified = 14/14`、`log content = OK`、`RESULT = GREEN`，且 `source HEAD` = 本轮提交、`work tree = CLEAN`（本轮要**先提交常量再跑门禁**，避免再出现 NIGHT-20261211b 那种 DIRTY 记录）。

## 5. QEMU 内真链路（同一窗口，门禁之后再跑）

```sh
cd /home/user/work/b1-heap1m
sh artifacts/cc-bootstrap/fixedpoint/run-fixedpoint.sh --mode all \
   --out artifacts/cc-bootstrap/20261211-heap1m/fp
python3 artifacts/cc-bootstrap/fixedpoint/fp_judge.py artifacts/cc-bootstrap/20261211-heap1m/fp
```

**三行判据（照抄，不许自由发挥）**

1. 两侧 `size > 20` 且头合法：`CE01`、`entry == 0`、`image_size + 20 == size`。
2. `cc2.ce` 与 `cc3.ce` 的 **md5 与 sha256 都相等** → `fp_judge.py` 打 `PASS`、rc=0。
3. `NOT RUN`（rc=2，缺产物）**只能记 NOT RUN**，不许记 PASS/FAIL；另跑 `--mode det` 看两次 cc2 是否同码（G3）。

工具链基线必须同版，否则参考值失效：gcc 11.4.0、Python 3.12.11、QEMU 6.2.0。

预期：B1 把 `SRC_MAX` 抬到 172,032 后，此前"`SRC_MAX [token: id 'typedef']`"一类截断型失败应消失；但 **#55 的 enum/typedef 解析层缺陷与 B1 无关**，G5 若仍红，红因要单独记（见问题清单 §35/§37）。

## 6. 回滚（任何一步红都走这条，不许硬扛）

```sh
# 方案 A：只回滚代码提交（推荐，工作树/分支保留）
git revert --no-edit <B1 commit>

# 方案 B：整条分支作废（B1 未并入 install-line 时最干净）
cd /home/user/work && git worktree remove b1-heap1m --force
git -C catos-merge branch -D feat/b1-heap1m

# 方案 C：回到 cc-boot 的分支起点
git -C /home/user/work/catos-cc-boot reset --hard 3224d1c
```

回滚后必须重跑一次 `build.sh iso` + strict + 全量 14 门，确认回到 `199701bf…` 或记录新的等价载荷——**不许只回滚代码不重验**。

## 7. 收尾要留的证据（缺一条就不算收口）

- `artifacts/gate/B1-<ts>/`：SUMMARY.txt、sha.txt、14 份门禁日志、build.log、link-strict.log
- `artifacts/cc-bootstrap/20261211-heap1m/`：RUNBOOK（本文件）、fp/（cc2/cc3 与 judge 输出）、RESULT.md
- 待办总表 §18 B1 行 + 问题清单 §37 的状态回填；ISO（若出件）按三段式 `catos-v2.83.11.iso`，禁日期后缀
- 22:00–06:00 只 commit；06:00 解禁后才 push，凭证不落盘
