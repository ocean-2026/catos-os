# CatOS 组件级 PNG 原生解码（v1，feat/png-decode）

> 独立复核日期：2026-11-30。本文所有数字、退出码、比对结论均由独立验证方在
> 工作副本 `CatOs-png`（分支 `feat/png-decode`，基线 `3e1be9b`）上从零重跑得出，
> 未复用前两轮的自报结论。

## 1. 支持面（v1 冻结）

| 维度 | v1 支持 | v1 明确砍掉 |
|---|---|---|
| 位深 | 8 位 | 1/2/4 位深、16 位深 |
| 色彩类型 | 0 灰度、2 RGB、3 调色板、6 RGBA | 4 灰度+alpha、其他保留值 |
| 压缩 | zlib(RFC1950) + deflate(RFC1951)：stored / fixed / dynamic Huffman | 预设字典（FDICT）、压缩级别外特性 |
| 过滤 | 0 None / 1 Sub / 2 Up / 3 Average / 4 Paeth | — |
| 隔行 | 非隔行（interlace=0） | Adam7 隔行 |
| Chunk | IHDR / PLTE / IDAT / IEND；辅助 chunk（tRNS/gAMA/iCCP/sRGB…）跳过但 CRC 照算 | tRNS 透明色生效、色彩管理（gAMA/iCCP/sRGB 转换） |
| 尺寸 | W≤800、H≤600、W·H>0 | 超界 |
| 输出 | 逐行回调，紧凑 RGB（无 padding），行序自顶向下；不整图驻留 | 缩放、旋转、调色板直通输出 |

### 1.1 alpha 直通丢弃策略（契约）

RGBA（ct6）直通（straight，非预乘）像素：**直接丢弃 alpha 通道，RGB 原样输出**，
不做与底色的 alpha 混合。等价于 PIL `Image.open(p).convert("RGB")`。

依据：与既有 BMP 32bpp「丢 alpha 按不透明」口径一致；逐像素可与 PIL 做字节级比对
（独立复验 6 张含半透明 alpha 的 RGBA 全部 PASS，见 §6）。若后续需要真透明合成，
须另立契约（底色色/预乘口径），v1 不改。

## 2. 模块与接口契约

```
kernel_v25/include/png.h      -- PNG 层接口（png_probe / png_decode / png_src / png_info / 错误码）
kernel_v25/include/deflate.h  -- inflate 层接口（dfl_inflate / dfl_src / dfl_sink / 错误码）
kernel_v25/src/pz_port.h      -- 唯一宿主依赖面：内核 kvmalloc/kvmfree，宿主 -DPZ_HOST malloc/free
kernel_v25/src/inflate.c      -- RFC1950/1951 解压
kernel_v25/src/png.c          -- chunk 状态机 / CRC32 / IDAT 段表 / 反滤波 / 色彩转换
```

- `png_probe`：只读签名 + IHDR，完成支持性、尺寸、CRC 校验，**不做像素解码**；
  调用方据此分配位图后再调 `png_decode`。
- `png_decode`：逐行回调 `png_row_sink(ctx, y, rgb, w)`；行缓冲全部在堆上，不整图驻留。
- `dfl_inflate`：输入只经 `dfl_src::read` 顺序读取（off 只增不减），不假设可 mmap；
  `out_cap` 为防御性产出上限，超出 `DFL_E_CAP`。
- 两个解码器文件禁止递归；单函数栈 ≤1KB（实测见 §5）。

### 2.1 错误码表

PNG 层（`png.h`）：

| 码 | 宏 | 含义 |
|---|---|---|
| 0 | `PNG_OK` | 成功 |
| -1 | `PNG_E_IO` | 底层 read 失败 |
| -2 | `PNG_E_FMT` | 非 PNG / chunk 结构非法 / 块类型非法 / 零长度 IDAT |
| -3 | `PNG_E_UNSUPPORTED` | 位深/色彩类型/隔行/压缩或过滤方法不在 v1 支持面 |
| -4 | `PNG_E_CRC` | chunk CRC 不符 |
| -5 | `PNG_E_DIM` | 尺寸超限（W≤800, H≤600, W·H>0） |
| -6 | `PNG_E_NOMEM` | PZ_ALLOC 失败 |
| -7 | `PNG_E_TRUNC` | 文件被截断 / 缺 IEND / 行数据不足或残留半行 |
| -8 | `PNG_E_DATA` | deflate 流坏 / 过滤器数据坏 / 调色板索引越界 / 缺 IDAT |

deflate 层（`deflate.h`）：

| 码 | 宏 | 含义 |
|---|---|---|
| 0 | `DFL_OK` | 成功（adler32 校验通过） |
| -1 | `DFL_E_IO` | 底层 read 返回非法值 |
| -2 | `DFL_E_FMT` | 非法 zlib 头 / 非法块类型 / 非法码表 |
| -3 | `DFL_E_TRUNC` | 输入提前结束 |
| -4 | `DFL_E_NOMEM` | PZ_ALLOC 失败 |
| -5 | `DFL_E_CHECK` | adler32 与流尾不符 |
| -6 | `DFL_E_CAP` | 解压产出超过 out_cap |

PNG 层通过 `map_dfl()` 把 deflate 错误映射到上表（`DFL_E_FMT/CHECK/CAP → PNG_E_DATA`，
`DFL_E_TRUNC → PNG_E_TRUNC`，`DFL_E_NOMEM → PNG_E_NOMEM`，`DFL_E_IO → PNG_E_IO`）。

## 3. 内部路径

### 3.1 chunk 状态机（png.c `walk_chunks`）

- 签名 8 字节校验 → 逐 chunk 读长度(4B)+类型(4B)，边读数据边算 CRC32
  （PNG 变体：init/fin `0xFFFFFFFF`，poly `0xEDB88320`）。
- IHDR 重复出现报 `PNG_E_FMT`；PLTE 长度非 3 倍数报 `PNG_E_FMT`，ct3 下 >768B 报 `PNG_E_FMT`；
  单 chunk 数据 >1MiB（`PNG_MAX_CHUNK`）报 `PNG_E_FMT`。
- IDAT 收进段表（`idat_seg{voff, foff, len}`），上限 256 段（`PNG_MAX_SEGS`）；
  零长度 IDAT 报 `PNG_E_FMT`。
- IEND 缺失报 `PNG_E_TRUNC`；全程无 IDAT 报 `PNG_E_DATA`；ct3 无 PLTE 报 `PNG_E_DATA`。

### 3.2 IDAT 虚拟段表拼接（`idat_read`）

多个 IDAT 在压缩流层面是连续字节；段表记录每段在虚拟流中的 `voff` 与文件内 `foff/len`。
解压输入回调按虚拟偏移 `off` 二分定位段、随机读底层字节；底层短读即上交 EOF。
压缩数据不落地整文件，分块（512B `PNG_SCRATCH`）读。

### 3.3 反滤波与色彩转换

- 解压汇 `feed_sink` 按行攒够 `rowcap = stride+1`（过滤字节 + 像素）后 `process_row`。
- `unfilter_row` 对 0–4 五种过滤器逐行还原（Paeth 预测器本地实现）。
- `convert_row`：ct0 灰度复制成 RGB 三通道；ct2 直通；ct3 按索引查调色板
  （索引 ≥ `palette_n` 报 `PNG_E_DATA`）；ct6 取 RGB、alpha 丢弃。
- 行处理完交换 `cur/prev`；解码结束校验 `y == h` 且无残留半行，否则 `PNG_E_TRUNC`。

### 3.4 inflate（inflate.c）

- zlib 头校验：CM=8、CINFO≤7、FCHECK `(CMF*256+FLG)%31==0`、FDICT=0（预设字典拒绝）。
- 块类型：0 stored（字节对齐后按 LEN/NLEN 拷贝）、1 fixed Huffman、2 dynamic Huffman
  （码表按 RFC1951 长度码/距离码基值+额外位重建，二叉树遍历读码）；3 reserved 报 `DFL_E_FMT`。
- 32KB 环形滑动窗口做回绕拷贝；输入 512B 缓冲、产出 1024B chunk 缓冲；尾部大端 adler32 校验。

## 4. 复跑命令

```bash
# 1) inflate 宿主对拍 + 内核 -m32 编译检查（17 例）
bash tests/png_decode/run_inflate.sh

# 2) PNG 容器层宿主自测（A stored 自组装 / B PIL dynamic / N 负例，34 例）
bash tests/png_decode/run_png.sh
FORCE_B=1 bash tests/png_decode/run_png.sh   # B 类不支持时记 FAIL，不允许 SKIP 蒙混

# 3) 独立随机复验（14 张，PIL convert("RGB") 逐字节比对）
python3 tests/png_decode/verify_independent.py

# 4) 单文件编译（内核 freestanding 口径）
cd kernel_v25
gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -mno-sse -mno-sse2 \
    -Wall -O2 -std=c99 -Iinclude -c src/inflate.c
gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -mno-sse -mno-sse2 \
    -Wall -O2 -std=c99 -Iinclude -c src/png.c
gcc -m32 -ffreestanding -fno-pic -fno-stack-protector -mno-sse -mno-sse2 \
    -Wall -O2 -std=c99 -Iinclude -c src/gui/images.c

# 5) 整内核链接（本机尝试，5 分钟超时）
sh build.sh kernel
```

语料生成物在 `tests/png_decode/corpus/`（已 gitignore，可由 `gen_corpus.py` 重生成）；
独立复验用临时目录在 `/tmp/verify_independent_*`，不落仓库。

## 5. 实测内存与栈（本轮自跑）

### 5.1 栈帧（`-fstack-usage`，按字节降序）

宿主 `-DPZ_HOST -O2`：

| 文件 | 函数 | 栈帧(B) | 类型 |
|---|---|---|---|
| inflate.c | `dyn_block` | 448 | static |
| inflate.c | `build_fixed` | 368 | static |
| inflate.c | `huff_build` | 128 | static |
| inflate.c | `decode_data` | 112 | static |
| inflate.c | `dfl_inflate` | 112 | static |
| png.c | `png_decode` | 176 | static |
| png.c | `png_probe` | 96 | static |
| png.c | `feed_sink` | 96 | static |
| png.c | `idat_read` | 64 | static |

内核 `-m32` freestanding `-O2`：

| 文件 | 函数 | 栈帧(B) | 类型 |
|---|---|---|---|
| inflate.c | `dyn_block` | 400 | static |
| inflate.c | `build_fixed` | 332 | static |
| inflate.c | `huff_build` | 128 | static |
| inflate.c | `read_lengths` | 80 | static |
| inflate.c | `dfl_inflate` | 80 | dynamic,bounded |
| png.c | `png_decode` | 112 | dynamic,bounded |
| png.c | `png_probe` | 112 | dynamic,bounded |
| png.c | `feed_sink` | 96 | dynamic,bounded |
| png.c | `idat_read` | 64 | dynamic,bounded |

最坏帧：inflate `dyn_block` 宿主 448B / 内核 400B；png `png_decode` 宿主 176B / 内核 112B。
均在 8KB 内核栈（`task.c` `task_kstacks[][8192]`）约束内，留足余量；解码器无递归。

### 5.2 堆峰值（宿主 `-DPZ_HOST`，`--wrap=malloc/free` + `malloc_usable_size` 计数）

| 场景 | 峰值(B) | 构成说明 |
|---|---|---|
| inflate 解压 100KB 近随机 | 44,816 | 状态结构 + 32KB 滑窗(`SLIDE_SZ`) + 512B 输入缓冲(`IN_BUF`) + 1024B chunk 缓冲(`CHUNK`) + Huffman 码表（状态内堆分配） |
| inflate 解压 200KB 高重复 | 44,816 | 同上；峰值与内容/长度无关（窗口固定 32KB） |
| png 层驻留（800×600 RGBA，端到端峰值 − inflate 并发峰值） | ≈16,408 | `png_st`（内嵌 1KB CRC 表）+ 调色板 768B + cur/prev/pend 行缓冲 + out 行缓冲 + 512B scratch + 256 段段表 |
| 端到端 解 800×600 RGB | 58,824 | png 驻留 + inflate 并发峰值 |
| 端到端 解 800×600 RGBA | 61,224 | 同上；行缓冲随 bpp=4 增大 |

说明：计数含 glibc `malloc_usable_size` 对齐取整，比裸请求字节略大；内核侧走 kvheap
（slab class ≤4096B，更大的 32KB 滑窗走 extent 多帧），**尚未在 metal 上做 kvheap 压测**。
输出位图由调用方（`im_alloc_buf`）按帧分配，不在解码器 PZ 堆内。

## 6. 复验结果（本轮自跑）

### 6.1 既有单测从零复跑

- `bash tests/png_decode/run_inflate.sh`：退出码 **0**；
  `RESULT: PASS=17 FAIL=0`（10 条 zlib 对拍 + 7 条负例：adler 坏 / 流截断 / LEN-NLEN 不符 /
  块类型 3 保留 / FDICT 置位 / FCHECK 坏 / out_cap 超上限）。
- `bash tests/png_decode/run_png.sh`：退出码 **0**；`total=34 pass=34 fail=0 skip=0`
  （A=13 stored 自组装，B=6 PIL dynamic，N=15 负例）。
- `FORCE_B=1 bash tests/png_decode/run_png.sh`：退出码 **0**；`total=34 pass=34 fail=0 skip=0`。

### 6.2 独立随机复验（`verify_independent.py`，种子 987654321，与 gen_corpus 无关）

14 张：3 张 800×600（RGB 噪声 / RGBA 半透明 / RGB 渐变）、3 张调色板（256/16/2 色）、
6 张 RGBA 半透明、2 张灰度、其余 RGB 小图。全部与 PIL `convert("RGB")` 逐字节一致：

| 用例 | 结论 | raw 字节 |
|---|---|---|
| rgb_800x600_noise | PASS | 1,440,000 |
| rgba_800x600_semi | PASS | 1,440,000 |
| rgb_800x600_grad | PASS | 1,440,000 |
| pal_256_64x48 | PASS | 9,216 |
| pal_16_40x30 | PASS | 3,600 |
| rgba_32x32_semi | PASS | 3,072 |
| rgba_48x40_semi | PASS | 5,760 |
| rgba_64x64_semi | PASS | 12,288 |
| gray_5x7_noise | PASS | 105 |
| rgb_7x5_noise | PASS | 105 |
| pal_2_3x3 | PASS | 27 |
| rgb_200x150_grad | PASS | 90,000 |
| rgba_100x80_checker | PASS | 24,000 |
| gray_100x100_noise | PASS | 30,000 |

汇总：`total=14 pass=14 fail=0`，退出码 0。

### 6.3 边界硬证据（实际返回码，无崩溃/无段错误）

| 负例 | 判定层 | 实际码 | 对应宏 |
|---|---|---|---|
| 坏 CRC（IHDR 数据翻位） | probe | -4 | `PNG_E_CRC` |
| 截断（缺 IEND，裁末尾 12B） | decode | -7 | `PNG_E_TRUNC` |
| 16 位深 | probe | -3 | `PNG_E_UNSUPPORTED` |
| Adam7 隔行 interlace=1 | probe | -3 | `PNG_E_UNSUPPORTED` |
| color type 4（灰度+alpha） | probe | -3 | `PNG_E_UNSUPPORTED` |
| 调色板索引越界（2 色板取索引 3） | decode | -8 | `PNG_E_DATA` |
| 零长度 IDAT | decode | -2 | `PNG_E_FMT` |
| 超宽 801×1 | probe | -5 | `PNG_E_DIM` |
| 超高 1×601 | probe | -5 | `PNG_E_DIM` |

负例退出码均为解码器负码取正（2/3/4/5/7/8），无一落到 ≥128 的信号终止。

### 6.4 零回归证据（`git diff kernel_v25/src/gui/images.c`）

`git diff --stat`：

```
kernel_v25/build.sh         |  2 +-
kernel_v25/src/gui/images.c | 46 +++++++++++++++++++++++++++++++++++++++++----
2 files changed, 43 insertions(+), 5 deletions(-)
```

images.c 被删除的行**仅有文件头注释 4 行**（改为描述 BMP/PPM/PNG 三回落链）；
`im_decode_bmp` / `im_decode_ppm` 函数体零改动。改动集合严格为：

1. 文件头注释更新；
2. 新增 `#include "png.h"`；
3. `im_ext_ok` 扩展名白名单加一条 `.png`；
4. 新增三个 PNG 函数：`im_png_read`（fs_read_at 适配）、`im_png_row`（逐行落帧）、
   `im_decode_png`（probe → 分配帧 → decode，失败立即 `im_free_buf` 归还）；
5. 回落链 `gui_images_open` 加一行：BMP 失败 → PPM 失败 → PNG。

build.sh：源列表尾部追加 `src/inflate.c src/png.c`。

### 6.5 编译结果

- 三条单文件内核编译命令（`-m32 -ffreestanding … -Wall -O2 -std=c99`）：**零警告零错误**，退出码 0。
- `sh build.sh kernel`：
  - **首轮失败**：链接期 `undefined reference to png_probe / png_decode`。
    根因：编译循环已收 `inflate.c/png.c`，但 `build.sh` 两条显式 `$LD` 对象列表
    （临时链接取符号表 + 最终链接）漏加 `build/inflate.o build/png.o`；
    images.o 在对象序中先于 png.o，静态链接无法回溯解析。**属本刀集成缺口，与 extapp/.ce/
    Windows 工具链无关**。
  - 修复：两条 LD 列表尾部补 `build/inflate.o build/png.o` 后重跑，`sh build.sh kernel`
    退出码 **0**，产物 `build/kernel.bin` 1,614,052 B。链接期剩余的
    `static ... sits in the arena window` 告警为既有内核现象，与本刀无关。
- 附注：`-Wall` 下两文件零警告；`-Wextra` 下 `inflate.c:300/307/315` 有 3 条
  `-Wsign-compare`（`uint32_t` 与 `int` 比较），宿主/内核均有，非致命，列入 v2 待办。

## 7. 规范自查（grep 实测）

- `png.c` / `inflate.c` 无 libc 调用：`memset/memcpy/memcmp/malloc/free/printf/puts/
  strlen/strcpy/strcmp/snprintf/fopen/fread/abort/exit` 命中 0。
- 无 `window` / `win_id` / `wm_` 命名残留。
- 无第三方版权头 / `zlib.h` / `libpng` / `stb` / `tinf` / `miniz` 引用；按 RFC 自写。
- include 白名单：
  - `png.c`：`png.h`、`deflate.h`、`pz_port.h`、`<stdint.h>`、`<stddef.h>`；
  - `inflate.c`：`deflate.h`、`pz_port.h`（stdint/stddef 经 pz_port.h 拉入）。

## 8. 已知限制（v1 现状）

- 16 位深、1/2/4 位深不支持；Adam7 隔行不支持；ct4 不支持；tRNS 透明不生效；
  gAMA/iCCP/sRGB 色彩管理不做；预设字典（FDICT）拒绝。
- 调色板图 PLTE 最多 256 项；PLTE 在非调色板图中跳过（CRC 照算）。
- IDAT 段表上限 256 段、单 chunk 1MiB；**未做 IDAT 解压后总字节数的全局上界校验**
  （仅有 `out_cap = h·rowcap` 防御截断）。
- chunk 顺序校验较松：重复 IHDR 已拒；PLTE 出现位置、IDAT 后再出 PLTE 等未做严格顺序判定。
- inflate 码表遍历为二叉树逐位走读，未做两级查表；大压缩流解压性能未压测。
- 内核 kvheap 路径（32KB 滑窗 = 8 帧 extent）未在 metal 压测；宿主堆峰值不代表内核 kvheap 碎片状况。
- 读取回调只回字节数，fs 侧无文件大小查询接口；EOF 靠短读 / chunk 长度判定（见问题清单 #231）。

## 9. v2 待办清单

1. **16 位深**：ct0/2/3/6 16bps，按大端取高字节或做位深缩放；先扩 probe 支持面再改反滤波/转换。
2. **Adam7 隔行**：7 趟子图行序重建，反滤波按子图上一行；工作量最大的一项。
3. **tRNS**：调色板透明索引、灰度/RGB 透明色；与现有 alpha 丢弃口径统一（需先定合成契约）。
4. **IDAT 总长上界 / chunk 顺序严格校验**：解压前按 W/H/bpp 估算原始扫描字节上界并拒绝超长；
   强制 IHDR 第一、PLTE 在 IDAT 前、IDAT 连续、IEND 收尾。
5. **inflate 两级查表加速**：lit/len/dist 码表改查表+残余位回退，降低逐位二叉遍历成本。
6. **内核 kvheap 压测**：metal 上连续解多张大图，观察 extent 分配/释放与碎片；
   必要时评估缩小滑窗或改复用缓冲。
7. **`-Wsign-compare` 清理**：`read_lengths` 三处比较统一 `uint32_t` 类型，消除 `-Wextra` 告警。
8. **位深 1/2/4 调色板/灰度**：子像素打包解包（低优先级，看样例需求）。
9. **色彩管理**：gAMA/sRGB/iCCP 暂不处理；若上屏色差被反馈再评估。
10. **FDICT 预设字典**：RFC 可选项，当前拒绝；有 zlib 字典流样例需求时再支持。

## 10. 给主线的合并建议 + 需要主线做什么

**合并建议**

- 本刀四个提交（解码器 / 集成 / 单测 / 文档）可合入；合入前确认 `build.sh` 两条 LD
  对象列表都含 `inflate.o/png.o`（首轮漏列已在本刀补回，见 §6.5）。
- 接口契约（`png.h` / `deflate.h` / `pz_port.h`）已冻结；后续改动须同步改本文档。

**需要主线做的事**

1. **样例入盘**：把若干 800×600 以内的 PNG（灰度/RGB/调色板/RGBA 各一）放进 `/samples`，
   供图片查看器回落链 `bmp → ppm → png` 在 VM 里演示；当前宿主对拍不能覆盖 `fs_read_at`
   随机读回调的内核路径。
2. **五门禁接入**：宿主两脚本（`run_inflate.sh` / `run_png.sh` / `verify_independent.py`）
   可直接进宿主编译门禁；内核侧补一条「盘内打开 PNG → 帧缓冲非空 → 截图」的 VM 门禁，
   走 `im_decode_png` 产品路径。
3. **kvheap 容量复核**：解码器端到端宿主峰值 ≈61KB（含 32KB 滑窗 extent）；在 GUI 已占帧
   的前提下确认 kvheap extent 余量；若紧张，优先评估滑窗复用或降窗长，不要先砍功能。
4. **未跑项声明**：本轮按要求未合并 main、未跑五门禁、未跑 QEMU；metal 实测（开机进图片
   查看器打开盘内 PNG）留待主线门禁轮完成。
