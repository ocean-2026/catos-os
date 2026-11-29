# P4-a: 通用实例 registry（四接口 + 16 槽堆描述符 + active 单点）

构建：`kernel_v25/catos.iso` / `build/kernel.pe`（绿构建 mtime 04:27:45）。
范围：04-C2.3 冻结签名四接口 + `inst_set_active` active 单点 + 自检探针。
未改 `CATOS_VERSION`(2.82)；CE ABI 未动；大数组不进 `.bss`；未做 git。

## 一、改动点

新增 `kernel_v25/src/gui/registry.c`，声明落 `src/gui/gui_int.h`；`build.sh`
编译循环 + 两处链接对象表 join `registry.o`；`chrome.c` `gui_shell_cmd` 加
`registry` 探针分派分支。

### 接口（签名按 04-C2.3 冻结，未现编）

```c
uint32_t  inst_register(inst_kind kind, block_id root, const char *title,
                        void *focus_ud, uint8_t owner);
void      inst_unregister(uint32_t inst_id);
int       inst_iterate(inst_rec_t *out, int cap);
const inst_rec_t *inst_active(void);
int       inst_set_active(uint32_t inst_id);   /* active 唯一写入口 */
```

记录 `inst_rec_t`（04-C2.1）：`inst_id / kind / root / title / active / owner / focus_ud`，
实占 **24B/条**（≤32B 上限）；16 槽描述符表 **走堆**（`kvmalloc` 懒初始化一次），
不进 `.bss` 大数组；`.bss` 仅留 `g_recs` 指针 + `g_next_id` 标量。

### active 单点（洞 1 收口）

`inst_set_active()` 是唯一写 `active` 的入口：先清全表，再置一条；目标不存在返回 0。
判据 `grep -c "active *= *1" registry.c` = **1**（仅 setter 一处）。
`inst_active()` 只读；`inst_iterate` 回填副本，不在遍历回调里变更表。

## 二、自检探针实测（`tests/gui_registry_probe.py` → `gui registry`）

绿构建串口 `serial-registry.log`：

```
GUI:reg-test empty=0 n3=3 act1=1 act2=1 active_cnt=1 act3=1 n16=16
             overflow=0 n13=13 n16b=16 nend=0
             inuse0=0 inuse3=512 inuse16=512 inuseR=512 GUI:reg-test=OK
```

- ① 注册 3 → `set_active(id[1])` → `inst_active()->inst_id == id[1]`（act1=1）；
- ② 再 `set_active(id[2])` → 旧记录自动清，遍历回填后自数 `active==1` **恰 1 条**
  （active_cnt=1），`inst_active()` 命中 id[2]（act2=1）；
- ③ 注销当前 active → `inst_active()==0`（act3=1 表示已无活跃）；
- 满 16 槽第 17 个注册被拒（overflow=0）；注销 3 剩 13，再补 3 回 16；收尾全注销回空。

### 三种注册状态堆 inuse 差值（kvheap 无 free-bytes 接口，用 `kvheap_inuse_bytes` 差值）

| 状态 | inuse(bytes) | 说明 |
|---|---|---|
| 空注册（首次前） | 0 | 描述符表懒分配，尚未占用堆 |
| 满 16 槽 | 512 | 一次 `kvmalloc(16×24B)`，按尺寸类取整到 512B |
| 注销后再注册 | 512 | 表复用槽位，无二次分配，增量不变 |

### 红证（洞 1）：删掉 setter「先清全表」→ ②变红

`registry-red-clearall.log`（临时注释 `g_recs[i].active = 0;`，重出 ISO）：

```
REGISTRY empty=0 n3=3 act1=1 act2=0 active_cnt=2 act3=0 ... result=0
FAIL: act2=0 want 1
FAIL: active_cnt=2 want 1
FAIL: act3=0 want 1
```

两条 active 残留（id[1] 未被清），active_cnt=2 变红；恢复清全表后绿。

## 三、硬编码 8 槽扫描处置（chrome.c 审计）

本批为 registry 骨架，**产品实例尚未登记进表**；任务栏订阅迭代属 P4-c，未在本批改。
逐项交代 `chrome.c` 内 `<8` / `[8]`：

| 位置 | 内容 | 处置 |
|---|---|---|
| `tb_collect` 1238 / 1243 / 1248 | 三条 `<8` 私有池槽位扫描（term / fm / br） | **遗留 P4-c**：改由 `inst_iterate` 迭代生成；当前池上限实际 TERM_MAX=4 / FM_MAX=3 / BR_MAX=2，`<8` 越界部分由访问器 guard |
| 1936 / 1937 / 1939 `denied[8]`、`sx/sy/sw/sh[8]` | 拖拽/拒绝探针的本地兄弟节点预览数组 | 合法，与实例槽位无关，不动 |
| `TB_MAX=12`（130） | 任务栏按钮渲染侧容量 | 渲染侧上限；P4-c 条目数改由 registry 迭代供给后再评估 |

判据：本批未新增任何实例/槽位相关硬编码；registry 遍历口径已就绪，待 P4-b/c 接入。

## 四、六门禁（绿构建 04:27:45，与 P4-4 同棵树同一次构建）

| 门禁 | 结果 |
|---|---|
| link --strict | RC=0，warn=456 |
| pixel | 6/6 PASS，期望值零改动 |
| drag | `damage_rects=1 damage_area=768 b_same=1` result=1 |
| e3 | steps=2 ok=2 fail=0 |
| vprobe | steps=10 ok=10 fail=0 |
| stack all | 6 组全 GREEN |

WINDOW_INK `win=10015 title=6537 body=1579 status=391`（见 gui-p4d 证据）。

### link warn 变化解释到条

基线（p4c2）warn=454；本批 456，**+2**：
- `g_next_id`（4B 标量）、`g_recs`（4B 堆指针标量）——registry 两个 `.bss` 标量，
  非大数组；描述符表本体在堆。其余 warn 地址因 `.bss` 收缩整体平移，对象未变。

## 文件清单

- `kernel_v25/src/gui/registry.c` — 四接口 + active 单点 + 自检探针
- `kernel_v25/src/gui/gui_int.h` — `inst_kind / inst_rec_t` 与五接口声明
- `kernel_v25/build.sh` — 编译循环 + 两处链接表 join `registry.o`
- `kernel_v25/src/gui/chrome.c` — `registry` 探针分派
- `tests/gui_registry_probe.py` — 注册表自检驱动
- `artifacts/gui-p4a/serial-registry.log` — 绿跑串口
- `artifacts/gui-p4a/registry-red-clearall.log` — 洞 1 红证
- `artifacts/gui-p4a/{link,pixel,drag,e3,vprobe,stack}.log` — 门禁片段
