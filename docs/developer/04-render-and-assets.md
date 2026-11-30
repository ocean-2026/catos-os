# 渲染与素材

这一层回答三个问题：**像素怎么出去、字怎么画、图标和图片从哪来**。

## 帧缓冲

GUI 走 24bpp：`include/gfx24.h` 定义 `GFX24_W 800`、`GFX24_H 600`、`GFX24_PITCH = W * 3 = 2400`、`GFX24_FB_BYTES = 1,440,000`。

一帧 1.44 MB 是硬成本，也是为什么不追高帧率、为什么只画脏区。

实现落在 `be_vbe24.c`（dispi 800×600×24 LFB），对上层暴露 `gfx24` 直绘接口。**只有 24bpp 后端导出内核侧直绘调用**，其它后端没有；帧缓冲在所有模式下都保持 supervisor-only。

## 后端是哑画笔

`render_be.h` 的约定：

- 后端只接收**一个逻辑单元**（`con_cell_t`：码位 + 前景/背景 RGB + CLUT 索引 + 属性 + 槽号）并推到硬件。
- 光标位置、滚动、当前样式、UTF-8 状态、字体槽分配全在 `render.c`。
- 统一单元是 **8×16 像素**：ASCII 8×8 拉成 8×16；汉字 16×16 占 2 列 1 行（`WIDE_L + WIDE_R`）。

四个后端：A 文本模式 03（`be_text.c`，唯一碰 0xB8000）、B Mode 13h（`be_gfx.c`，仅文本单元）、C VBE 32bpp（`be_vbe.c`）、D dispi 24bpp（`be_vbe24.c`）。VMware 下另有 `svga.c`。

一条容易踩的规则：**文本模式下汉字要靠动态字体槽**（`0x80+2*gslot` / `0x81+2*gslot`），槽是稀缺资源，用完要还。这条只在文本模式相关，图形模式不受影响。

## 字体

- ASCII 0x20–0x7E，8×16 位图，`font_ascii.inc`（生成自 `tools/gen_ascii_font.py` 一类工具）。
- 汉字 16×16，`font_hz.inc`。
- cap2 追加 8px 档点阵（`font8.c`，首次取用时由内核自带数据展开，不依赖外部字体文件）。
- 四档字高、伪粗、等宽数字、折行、省略、简版禁则，全在 `textlayout.c`；绘制入口 `paint.c` 的 `draw_text`。

## 图标：内置字形

`icons.c` 维护 `ICON_GLYPH[8][16]`（`uint16_t`，bit15 = 最左列），档位：

```
0 menu  1 search  2 settings  3 file  4 folder  5 warn  6 info  7 close
```

绘制规则：`icon_draw()` 里 `if (ic >= 8) ic = 0`（越界回落），非 fit 分支 `scale = (w>=24 && h>=24) ? 2 : 1`，像素判定 `bits & (1u << (15 - col))`。`BLK_ICON` 走这条；`BLK_BUTTON` 在有 `icon` 时也走这条，并把左内边距让出来（`l_inset = 图标宽 + 间距`）。

要加新图标：扩表 + 把 `>= 8` 改成新上界 + 同步 `b_icon` 的档位说明。**表在 `.bss`? 不，是 `static const`，进 `.text`/`.rodata`，不占 bss。**

## SVG：极简子集，失败必须安全

`svg.c` 只做整数运算、扫描线填充（按行预取交点，不做每像素除法）；像素与几何缓冲全走 `kvmalloc`。

支持：`rect / circle / line / polyline / path`（直线段）等基础形状，缩放到 16 或 24 两档（`SVG_MAX_OUT 64`、`SVG_MAX_SRC 65536`）。
不支持：gradient、clipPath、transform、filter、文本、pattern、`rect` 圆角、真正的描边（stroke 按 1px 等效折线）。

**解析失败、源超大、输出超大一律回落内置图形**（`SVG_BTN_OK / CANCEL / FOLDER / FILE`），绝不崩、不留脏像素。新增 SVG 特性时要保持这条契约：宁可画错，不可崩溃。

## 图片：目前只有 BMP / PPM

`images.c` 的解码器：BMP `BI_RGB` 未压缩 24/32bpp（bottom-up/top-down，32 位丢 alpha 按不透明）、PPM `P6`；RLE 与调色板压缩明确报不支持。回落链 `bmp → ppm`。

PNG 需要 inflate（stored/fixed/dynamic Huffman）+ 五种行滤波 + chunk/CRC + 逐行输出，**这是“一个组件”的活**，正在独立分支 `feat/png-decode` 上做（契约头 `include/deflate.h`、`include/png.h` 已冻结，alpha 策略 = 直通丢 alpha，与 PIL `convert("RGB")` 等价）。合并前不要假设它能用。

JPEG/GIF 更远：JPEG 要霍夫曼 + IDCT，GIF 要 LZW。见 [11 路线图](11-roadmap.md)。

## 主题与令牌

`tokens.c` 提供三套令牌（色/间距/字级），v1 无 radius/elevation/动画时字段为 0，绘制路径不产生任何装饰。`palette.c` 把语义色角色落进配置 hive，`cdeconf.c` 镜像 `/etc/cde.conf`。

改外观优先改令牌，不要在组件里写死 RGB——写死会导致浅色/深色两套主题必坏一路（第 2 轮审美审就是这么抓的）。

## 性能事实（别凭感觉优化）

| 指标 | 值 |
|---|---|
| 首帧 damage | `area=480000, rects=1` |
| 拖拽单帧 | `area=768, rects=1` |
| 安静桌面 | `area=0, rects=0` |
| 关窗 | `rects=1, area=480000` |

这些是门禁断言口径。你如果“优化”完发现安静桌面出现非零 damage，那不是优化，是漏了脏标记收敛。

全屏 30 fps 需要约 43 MB/s 的带宽，ATA PIO + 当前合成路径做不到；所以 CatOS 的策略是**小窗口、低帧率、只画脏区**。做视频只能小窗 MJPEG（320×200@15fps 约 2.9 MB/s），且不要指望音画同步。
