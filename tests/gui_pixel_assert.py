#!/usr/bin/env python3
"""gui_pixel_assert.py -- 块化 GUI 桌面帧的像素级断言（验收 §9，M0 视觉 QC）。

与串口探针互补：串口只能证明块树/布局/损伤打点正确，无法证明像素真的
落到了 LFB。本脚本直接解析 QEMU `screendump` 产出的 P6 PPM，逐点采样并
做可自动化的颜色断言，替代"靠眼睛看图"。

断言类型（checks 列表，每项 dict）：
  {"kind": "ne_bg",  "pt": (x, y)}                      该点 != 桌面底色
  {"kind": "ne_color","pt": (x, y), "color": (r,g,b)}   该点 != 指定色
  {"kind": "color",  "pt": (x, y), "color": (r,g,b)}    该点 == 指定色(容差内)
  {"kind": "pair_diff", "pts": [(x,y), (x,y)]}          两点彼此不同(容差外)

用法：
    python3 tests/gui_pixel_assert.py <frame.ppm> [--bg R,G,B] [--tol N]
    # 不带 --checks 时使用内置 M0 桌面 800x600 三条断言：
    #   1. 块边缘 (65,65) 非桌面底色（描边存在）
    #   2. 标题条内 (150,70) 与块底 (200,120) 均非底色，且二者互异
    #   3. 任务栏 (400,585) 与 Start 文字 (20,585) 非底色

退出码：0 全部通过；1 有失败；2 输入/解析错误。
"""
import argparse
import re
import sys

HERE = __file__
REPO = __file__ and __file__.rsplit("/", 1)[0].rsplit("/", 1)[0]

# 令牌 DARK（include/gui/tokens.h / tokens.c）。
DARK_BG    = (30, 30, 38)    # 0x1E1E26 桌面底色
DARK_PANEL = (42, 42, 52)   # 0x2A2A34 应用块底色
DARK_BAR   = (58, 58, 72)   # 0x3A3A48 标题栏 / 任务栏
DARK_FG    = (232, 232, 236)  # 0xE8E8EC 文字

# 令牌 LIGHT（tokens.c tok_light）。
LIGHT_BG    = (236, 236, 241)  # 0xECECF1
LIGHT_PANEL = (221, 221, 230)  # 0xDDDDE6
LIGHT_BAR   = (200, 200, 214)  # 0xC8C8D6
LIGHT_FG    = (24, 24, 32)     # 0x181820

# 令牌 HIGH CONTRAST（tokens.c tok_hc）。
HC_BG    = (0, 0, 0)
HC_PANEL = (16, 16, 16)
HC_BAR   = (32, 32, 32)
HC_FG    = (255, 255, 255)
HC_BORDER = (255, 255, 0)

# M0 桌面默认三条验收断言（几何见 `gui geom` 转储：块 64,64 320x200；
# 标题条 y=64 h=24；正文 y=88 起；任务栏 y=568 h=32）。
DEFAULT_CHECKS = [
    # 1. 块边缘一像素必须 != 桌面底色（描边/块体存在）。
    {"kind": "ne_bg", "pt": (65, 65)},
    # 2. 标题条内部与块底均非底色，且标题条与内容区可分辨。
    {"kind": "ne_bg", "pt": (150, 70)},
    {"kind": "ne_bg", "pt": (200, 120)},
    {"kind": "pair_diff", "pts": [(150, 70), (200, 120)]},
    # 3. 任务栏底色与 Start 文字均与底色不同。
    {"kind": "ne_bg", "pt": (400, 585)},
    {"kind": "ne_bg", "pt": (20, 585)},
]

# 主题 live 重着色断言：桌面底 / 块体 / 任务栏三点必须落在目标令牌值，
# 且必须仍与暗色令牌不同（防止切主题后画面仍固化暗色）。
def _theme_checks(bg, panel, bar, dark_bg, dark_panel, dark_bar):
    return [
        {"kind": "color", "pt": (300, 300), "color": bg},
        {"kind": "ne_color", "pt": (300, 300), "color": dark_bg},
        {"kind": "color", "pt": (200, 120), "color": panel},
        {"kind": "ne_color", "pt": (200, 120), "color": dark_panel},
        {"kind": "color", "pt": (400, 585), "color": bar},
        {"kind": "ne_color", "pt": (400, 585), "color": dark_bar},
    ]


THEME_LIGHT_CHECKS = _theme_checks(
    LIGHT_BG, LIGHT_PANEL, LIGHT_BAR, DARK_BG, DARK_PANEL, DARK_BAR)
THEME_HC_CHECKS = _theme_checks(
    HC_BG, HC_PANEL, HC_BAR, DARK_BG, DARK_PANEL, DARK_BAR)

# 开始菜单浮层断言：菜单容器 (8,400,180,~96) 内必须同时存在 ≥100 个
# 任务栏/菜单底色像素与 ≥100 个前景文字像素，且都不是桌面底色。
MENU_CHECKS = [
    {"kind": "region_count", "rect": (8, 400, 180, 96),
     "color": DARK_BAR, "min": 100, "label": "menu bar"},
    {"kind": "region_count", "rect": (8, 400, 180, 96),
     "color": DARK_FG, "min": 100, "label": "menu fg"},
]

# 11b 拖拽残影断言：A 从旧矩形 (64,300,120,80) 拖走后，该区域必须回到
# 桌面底色；允许极少数边缘像素差异（max_bad 容差像素数）。
DRAG_CHECKS = [
    {"kind": "region_bg", "rect": (64, 300, 120, 80),
     "max_bad": 50, "label": "drag old rect"},
]

# D7 超框位图断言：200 宽位图塞进 80 宽父块，父框外右条 (520,80,119,40)
# 必须保持桌面底色，不允许溢出像素。
CROP_CHECKS = [
    {"kind": "region_bg", "rect": (520, 80, 119, 40),
     "max_bad": 20, "label": "crop outside parent"},
]

# 记事本：文本区块 (144,96,512,272) 必须是面板底色，且区别于桌面底色。
NOTEPAD_CHECKS = [
    {"kind": "ne_bg", "pt": (300, 200)},
    {"kind": "region_count", "rect": (144, 96, 512, 272),
     "color": DARK_PANEL, "min": 100, "label": "notepad body panel"},
]

# 画布演示：棋盘格左上 (158,104) 与渐变段 (230,120) 互异，棋盘前景存在。
CANVAS_CHECKS = [
    {"kind": "ne_bg", "pt": (158, 104)},
    {"kind": "pair_diff", "pts": [(158, 104), (230, 120)]},
    {"kind": "region_count", "rect": (158, 104, 200, 160),
     "color": DARK_FG, "min": 20, "label": "canvas checker fg"},
]

# 资源管理器：列表区 (144,124,512,280) 必须是面板底色，区别于桌面底色。
FILES_CHECKS = [
    {"kind": "ne_bg", "pt": (300, 200)},
    {"kind": "region_count", "rect": (144, 124, 512, 280),
     "color": DARK_PANEL, "min": 50, "label": "files list panel"},
]

# 图片查看器：视口 (152,72,560,400) 内存在非桌面底色的真实图像内容。
# v2.83：右上三键统一三色圆点后，本组追加几何断言 —— 旧判据只查"非桌面底"，
# 面板底色同样满足，所以图片窗曾经"整个视口一像素不画"也照样 GREEN。
# 窗口 (112,64,576,...)：根 pad 8 → 标题条内容 120..680，窗口右缘 688；
# 圆点 16、圆心距 20、最右圆右缘距窗口右缘 8。
# 标题条三色圆点（v2.83，macOS 语汇）：16x16 实心圆、圆心间距 20、
# 最右圆右缘距窗口右缘 8..10。记事本窗在 shot 态固定落位 (140,64)、根 pad 4，
# 故标题条矩形 = (144,68,512,24)、窗口右缘 x=660。
# 颜色是用户指定的 mac 标准：左红 #E5484D 关 / 中黄 #F5B400 最小化 / 右绿 #30B34C 全屏。
DOT_RED = (0xE5, 0x48, 0x4D)
DOT_YEL = (0xF5, 0xB4, 0x00)
DOT_GRN = (0x30, 0xB3, 0x4C)

# 旧判据（ne_bg @ (300,200)/(500,350)）错在哪：这两点只要求"不是桌面底"，
# 面板底色(42,42,52)照样满足 —— 于是"整个视口一像素不画"也能 GREEN；
# 且 (500,350) 落在真实图片内容里恰好是深色桌面(30,30,38)，修好后反而假红。
# 换成"视口内必须出现解码图自己的颜色"（样本 desktop.bmp 中间裁切区的 accent 蓝），
# 这是对"画没画"的直接判据，比原判据严格（空白视口 0 命中）。
IMAGES_CHECKS = [
    # 视口里必须出现"图像内容"自己的颜色：样本 desktop.bmp 中间裁切区含它内部
    # 示例窗的 accent 蓝标题条（76,141,255）。canvas 若一像素不画，视口只剩
    # 面板底(42,42,52)，这里会 0 命中 —— 这正是旧判据漏掉的整窗空白缺陷。
    {"kind": "region_count", "rect": (124, 76, 552, 392), "color": (76, 141, 255),
     "min": 500, "label": "images viewport shows decoded pixels"},
]

# 终端窗口右上三键（`gui shot-term`，cascade 槽 0 → 窗口 (8,8,384,448)，
# 根 pad 4 → 标题条内容 12..388，窗口右缘 392）。同一套圆点几何/配色，
# 用来防止 term 再退回手搓方块关闭钮。
DOTS_TERM_CHECKS = [
    {"kind": "dots", "bar": (12, 12, 376, 24), "win_right": 392,
     "gap": 20, "dia": 16, "right_margin": (8, 10),
     "colors": [DOT_YEL, DOT_GRN, DOT_RED], "tol": 24},
]

# 浏览器 v0：内容区 (120,96,560,300) 为面板底色，且存在真实文本前景像素。
BROWSER_CHECKS = [
    {"kind": "ne_bg", "pt": (300, 200)},
    {"kind": "region_count", "rect": (120, 96, 560, 300),
     "color": DARK_FG, "min": 20, "label": "browser text fg"},
]

# v2 自由布局 / 溢出断言（shot-free-overflow）：
#   1. 叠放重叠区只显示 z 高者（BAR 在上）；
#   2. OVF_VISIBLE 子块移出后，旧位置恢复父面板底色；
#   3. 新位置显示子块（BAR）。
FREE_CHECKS = [
    {"kind": "color", "pt": (80, 330), "color": DARK_BAR,
     "label": "overlap shows z-high"},
    {"kind": "region_count", "rect": (120, 120, 80, 60),
     "color": DARK_PANEL, "min": 100, "label": "overflow old rect restored"},
    {"kind": "region_count", "rect": (300, 220, 80, 60),
     "color": DARK_BAR, "min": 100, "label": "overflow new rect child"},
]

# v2 左手柄缩放断言（shot-free-interact）：BAR 块由 (230,90,160,100) 拖
# 左手柄到 x=180，新左边界落在 180、右边界保持 390 不动。
INTERACT_CHECKS = [
    {"kind": "region_count", "rect": (180, 90, 50, 100),
     "color": DARK_BAR, "min": 100, "label": "left edge stretched to 180"},
    {"kind": "color", "pt": (388, 140), "color": DARK_BAR,
     "label": "right edge still block interior"},
    {"kind": "ne_color", "pt": (396, 140), "color": DARK_BAR,
     "label": "right boundary unchanged at 390"},
]

# App custom 档位：面板内角为面板色，任务栏为 bar 色，外角不裁成底色。
STYLE_APP_CHECKS = [
    {"kind": "ne_bg", "pt": (65, 65)},
    {"kind": "color", "pt": (224, 164), "color": DARK_PANEL},
    {"kind": "color", "pt": (400, 585), "color": DARK_BAR},
]

# Calm & soft 档位：面板外角裁成桌面底色，内角仍为面板色，任务栏满铺 bar。
# 实测 calm 示例块矩形约 (26,26)–(342,222)；取右上角外侧 (344,26) 作为
# 圆角切口外的桌面底色像素（原 (64,64) 落在 app 档几何上，calm 帧内已在块内）。
STYLE_CALM_CHECKS = [
    {"kind": "color", "pt": (344, 26), "color": DARK_BG},
    {"kind": "color", "pt": (224, 164), "color": DARK_PANEL},
    {"kind": "color", "pt": (400, 585), "color": DARK_BAR},
]


DOTS_CHECKS = [
    {"kind": "dots", "bar": (144, 68, 512, 24), "win_right": 660,
     "gap": 20, "dia": 16, "right_margin": (8, 10),
     "colors": [DOT_YEL, DOT_GRN, DOT_RED], "tol": 24},
]

# 图片查看器标题条的圆点（常量定义后追加；旧判据只查"非桌面底"，
# 面板底同样满足，导致整窗空白也 GREEN）。
IMAGES_CHECKS.append(
    {"kind": "dots", "bar": (120, 72, 560, 20), "win_right": 688,
     "gap": 20, "dia": 16, "right_margin": (8, 10),
     "colors": [DOT_YEL, DOT_GRN, DOT_RED], "tol": 24})

# HC：颜色不可作为唯一编码 —— 实心圆必须变成空心描边，且三个形状各不相同
# （圆=关 / 方=最小化 / 菱形=全屏）。判据不看颜色，只看"中心空、边缘有墨、角部形状"。
DOTS_HC_CHECKS = [
    {"kind": "dots_hc", "bar": (144, 68, 512, 24), "gap": 20, "dia": 16,
     "centers": [(604, 80), (624, 80), (644, 80)],
     "shapes": ["square", "diamond", "circle"], "tol": 40},
]

# v2.83 T-2026-12-06-10：可缩放窗一律三键 —— 标题条命中区必须恰好 3 个
# 16x16 圆点块（按颜色各 1 个：黄/绿/红），任何窗退回两键都会红。
TBAR_KEYS_CHECKS = [
    {"kind": "dots", "bar": (144, 68, 512, 24), "win_right": 660,
     "gap": 20, "dia": 16, "right_margin": (8, 10),
     "colors": [DOT_YEL, DOT_GRN, DOT_RED], "tol": 24},
]

# 2026-12-07 用户规范：圆角合并已取消 → 四条判据（不许靠肉眼）
DLG_CHECKS = [
    {"kind": "dlg", "what": "btn-corners-4", "tag": "btn-corners-4"},
    {"kind": "dlg", "what": "single-panel",  "tag": "dlg-single-panel"},
    {"kind": "dlg", "what": "no-corner-clip", "tag": "no-corner-clip"},
    {"kind": "dlg", "what": "pad-min",       "tag": "pad-min", "min_pad": 8},
]

# 2026-12-08 T-2026-12-07-04：圆角矩形**沿边 1px 步进扫描**，替换旧的 6 点采样。
# 判据（每个圆角矩形：dlg 面板 + 三个按钮）：
#   cut     —— 外切方形四角（角像素 + 内一格）必须是"非墨"（=底色/父容器色），即角被切掉；
#   edges   —— 四条边（内缩 inset，两端各让出 r+1）逐像素统计"角色色占比"，要求
#              ratio >= min_ratio **且** 墨色连续段数 == 1（段数 >1 即"缺墨 0px 破洞/断裂"）；
#   corners —— 四角内切圆外一点必须非墨（防子控件穿模画进圆角切除区）。
# 任一条不满足即红，不吃肉眼。
CORNER_CHECKS = [
    {"kind": "corner", "what": "all", "tag": "corner-edge-scan",
     "min_ratio": 0.98, "inset": 2},
]

# 2026-12-11 settings 侧栏导航重构：body = 侧栏 220 + 内容视口（gap 8）。
# 全部读串口 `GUI:stgeom body .. cat .. opts .. last ..`（拉高后状态），数值断言。
#   st-row-grow      —— row 主轴 grow 生效：opts.w == body.w - 220 - 8（侧栏 220 + gap 8）
#   st-cross-stretch —— 交叉轴 STRETCH 生效：cat.h == opts.h == body.h
#   st-sidebar-width —— 侧栏宽固定 220（原型尺寸）
ST_GROW_CHECKS = [
    {"kind": "stgeom", "what": "row-grow",      "tag": "st-row-grow",
     "cat_w": 220, "gap": 8, "tol_px": 2, "min_grow_h": 480},
    {"kind": "stgeom", "what": "cross-stretch", "tag": "st-cross-stretch", "tol_px": 2},
    {"kind": "stgeom", "what": "sidebar-width", "tag": "st-sidebar-width", "tol_px": 2},
]

# 2026-12-09 T-2026-12-06-03（images 视口）：窗口压到自然高以下时，视口必须按
# column 负余量语义收缩到 min_h，且状态行不能被视口内容盖住（读 GUI:imgeom + 像素哨兵）。
IM_GROW_CHECKS = [
    {"kind": "imgeom", "what": "vp-shrink", "tag": "im-vp-shrink",
     "min_h": 120, "gap": 4, "natural_h": 480, "tol_px": 2, "sentinel_max": 4},
]

# 2026-12-09 T-2026-12-06-04（browser content 低风险半）：拉高后视口吃掉纵向余量、状态行贴底。
# 页内"按 BR_VP_W/BR_VP_H 常量算尺寸"那半（分页/滚动耦合）本轮不做，断言也不冒充已覆盖。
BR_GROW_CHECKS = [
    {"kind": "brgeom", "what": "content-fill",  "tag": "br-content-fill",
     "pad_y": 16, "title": 20, "bar": 22, "status": 16, "gap": 4, "natural_h": 386, "tol_px": 2},
    {"kind": "brgeom", "what": "status-bottom", "tag": "br-status-bottom", "tol_px": 2},
]

CHECK_GROUPS = {
    "dark": DEFAULT_CHECKS,
    "dots": DOTS_CHECKS,
    "dots-hc": DOTS_HC_CHECKS,
    "tbar-keys": TBAR_KEYS_CHECKS,
    "dlg": DLG_CHECKS,
    "corner": CORNER_CHECKS,
    "st-grow": ST_GROW_CHECKS,
    "im-grow": IM_GROW_CHECKS,
    "br-grow": BR_GROW_CHECKS,
    "dots-term": DOTS_TERM_CHECKS,
    "free": FREE_CHECKS,
    "light": THEME_LIGHT_CHECKS,
    "hc": THEME_HC_CHECKS,
    "menu": MENU_CHECKS,
    "drag": DRAG_CHECKS,
    "crop": CROP_CHECKS,
    "notepad": NOTEPAD_CHECKS,
    "canvas": CANVAS_CHECKS,
    "files": FILES_CHECKS,
    "images": IMAGES_CHECKS,
    "browser": BROWSER_CHECKS,
    "interact": INTERACT_CHECKS,
    "style-app": STYLE_APP_CHECKS,
    "style-calm": STYLE_CALM_CHECKS,
}

GROUP_BG = {
    "dots": DARK_BG,
    "dots-hc": HC_BG,
    "dots-term": DARK_BG,
    "tbar-keys": DARK_BG,
    "dlg": DARK_BG,
    "corner": DARK_BG,
    "st-grow": DARK_BG,
    "im-grow": DARK_BG,
    "br-grow": DARK_BG,
    "dark": DARK_BG,
    "light": LIGHT_BG,
    "hc": HC_BG,
    "menu": DARK_BG,
    "drag": DARK_BG,
    "crop": DARK_BG,
    "notepad": DARK_BG,
    "canvas": DARK_BG,
    "files": DARK_BG,
    "images": DARK_BG,
    "browser": DARK_BG,
    "free": DARK_BG,
    "interact": DARK_BG,
    "style-app": DARK_BG,
    "style-calm": DARK_BG,
}


class Ppm(object):
    """P6 binary PPM 只读解析（与 gfx24_regress.py 同一格式）。"""

    def __init__(self, path):
        with open(path, "rb") as fh:
            data = fh.read()
        m = re.match(rb"P6\s+(\d+)\s+(\d+)\s+(\d+)\s", data)
        if not m:
            raise RuntimeError("not a P6 PPM: %r" % data[:32])
        self.w, self.h, self.mx = (int(v) for v in m.groups())
        self.raw = data[m.end():m.end() + self.w * self.h * 3]
        if len(self.raw) != self.w * self.h * 3:
            raise RuntimeError("truncated PPM: need %d bytes" %
                               (self.w * self.h * 3))

    def px(self, x, y):
        if not (0 <= x < self.w and 0 <= y < self.h):
            raise RuntimeError("point (%d,%d) outside %dx%d" %
                               (x, y, self.w, self.h))
        i = (y * self.w + x) * 3
        return tuple(self.raw[i:i + 3])


def _close(a, b, tol):
    return all(abs(a[k] - b[k]) <= tol for k in range(3))



def _dlggeom():
    """读串口 `GUI:dlggeom panel=x,y,w,h r=8 pad=8 mo=8 b0=.. b1=.. b2=..`。"""
    import os
    path = os.environ.get("GUI_SERIAL_FILE", "")
    if not path or not os.path.exists(path):
        path = os.path.join(os.path.dirname(os.path.dirname(
            os.path.abspath(__file__))), "artifacts", "gui-blocks", "pixel-serial.log")
    if not os.path.exists(path):
        return None
    last = None
    for line in open(path, "rb").read().decode("utf-8", "replace").splitlines():
        if line.startswith("GUI:dlggeom "):
            last = line
    if not last:
        return None
    out = {}
    for tok in last.split()[1:]:
        k, _, v = tok.partition("=")
        out[k] = [int(x) for x in v.split(",")] if "," in v else int(v)
    return out


def _mode_color(ppm, rect, step=1):
    """矩形内出现次数最多的颜色（跳过 1px 边框）。"""
    from collections import Counter
    x, y, w, h = rect
    c = Counter()
    for yy in range(y + 1, y + h - 1, step):
        for xx in range(x + 1, x + w - 1, step):
            if 0 <= xx < ppm.w and 0 <= yy < ppm.h:
                c[ppm.px(xx, yy)] += 1
    return c.most_common(1)[0][0] if c else None


def _in_excl(xx, yy, excl):
    for ex, ey, ew, eh in excl:
        if ex <= xx < ex + ew and ey <= yy < ey + eh:
            return True
    return False


def _mode_color_excl(ppm, rect, excl=(), step=1):
    """众数取色，跳过指定子控件矩形（H21/A）。

    弹窗面板本体是 BAR 底色（探针 role_bg=4 → tok->bar 0x3A3A48），三颗按钮是
    PANEL 色（0x2A2A34）。surface 合成路径上屏后，面板 8px 透明 pad 透出下层
    notepad 本体（同为 0x2A2A34）。整面板取众数会被按钮连片的 PANEL 色挤掉面板
    BAR 底色，故取样面板底色时必须排除按钮矩形。颜色容差与角切判定未改。
    """
    from collections import Counter
    x, y, w, h = rect
    c = Counter()
    for yy in range(y + 1, y + h - 1, step):
        for xx in range(x + 1, x + w - 1, step):
            if 0 <= xx < ppm.w and 0 <= yy < ppm.h:
                if not _in_excl(xx, yy, excl):
                    c[ppm.px(xx, yy)] += 1
    return c.most_common(1)[0][0] if c else None


def _dlg_check(ppm, ch, bg, tol):
    """2026-12-07 用户规范的四条判据（不吃肉眼，全部数值/像素可复核）。"""
    what = ch["what"]
    g = _dlggeom()
    if g is None:
        return False, "串口里没有 GUI:dlggeom（探针没跑 / GUI_SERIAL_FILE 未指对）"
    pan = g.get("panel")
    btns = [g.get("b%d" % i) for i in range(3)]
    if not pan or any(b is None for b in btns):
        return False, "dlggeom 缺 panel/b0..b2: %s" % (g,)
    r = g.get("r", 8)

    if what == "btn-corners-4":
        msgs = []
        for i, b in enumerate(btns):
            fill = _mode_color(ppm, b)
            if fill is None:
                return False, "b%d 取不到底色" % i
            pts = [(b[0], b[1]), (b[0] + b[2] - 1, b[1]),
                   (b[0], b[1] + b[3] - 1), (b[0] + b[2] - 1, b[1] + b[3] - 1)]
            bad = [pt for pt in pts if _close(ppm.px(*pt), fill, tol)]
            msgs.append("b%d fill=%s 直角像素=%d" % (i, fill, len(bad)))
            if bad:
                return False, "; ".join(msgs)
        return True, "; ".join(msgs)

    if what == "single-panel":
        # H21/A：面板本体是 BAR 色，取样排除按钮；沿面板标题带（上 pad 到首颗按钮
        # 之上）左内侧一列扫，面板色只允许 1 段。透明 pad 环透出下层本体，不纳入。
        pad = g.get("pad", 8)
        b0 = btns[0]
        xs = pan[0] + pan[2] - pad - 1
        y0, y1 = pan[1] + pad, b0[1] - 2
        ref = _mode_color_excl(ppm, (pan[0] + 1, pan[1] + 1,
                                     pan[2] - 2, pan[3] - 2), btns)
        segs = 0
        inside = False
        for y in range(y0, y1):
            same = _close(ppm.px(xs, y), ref, tol)
            if same and not inside:
                segs += 1
                inside = True
            elif not same:
                inside = False
        return segs == 1, "x=%d 面板色段数=%d（期望 1：只有一层背景）" % (xs, segs)

    if what == "no-corner-clip":
        # 四角各取半径内切圆外的一点：必须是面板外色（下层合成层/桌面底），
        # 不能是面板本体/子控件墨。面板本体色取样排除按钮（H21/A）。
        probe_pts = [(pan[0] + 2, pan[1] + 2),
                     (pan[0] + pan[2] - 3, pan[1] + 2),
                     (pan[0] + 2, pan[1] + pan[3] - 3),
                     (pan[0] + pan[2] - 3, pan[1] + pan[3] - 3)]
        ref = _mode_color_excl(ppm, (pan[0] + 1, pan[1] + 1,
                                     pan[2] - 2, pan[3] - 2), btns)
        bad = [pt for pt in probe_pts if _close(ppm.px(*pt), ref, tol)]
        return not bad, "r=%d 四角外切点=%s 落在面板内=%d" % (r, probe_pts, len(bad))

    if what == "pad-min":
        need = ch.get("min_pad", 8)
        bad = []
        for i, b in enumerate(btns):
            gaps = [b[0] - pan[0],
                    (pan[0] + pan[2]) - (b[0] + b[2]),
                    b[1] - pan[1],
                    (pan[1] + pan[3]) - (b[1] + b[3])]
            if min(gaps) < need:
                bad.append("b%d gaps=%s" % (i, gaps))
        return not bad, "panel=%s btns=%s need>=%d %s" % (pan, btns, need, "; ".join(bad))

    return False, "unknown what=%r" % what


def _rect_ink(ppm, rect, tol, excl=()):
    """角色色（填充）与 1px 边框色 —— 两者都算"该控件画出来的墨"。"""
    fill = _mode_color_excl(ppm, rect, excl)
    x, y, w, h = rect
    border = ppm.px(x, y + h // 2)
    return fill, border


def _is_ink(px, fill, border, tol):
    if fill is not None and _close(px, fill, tol):
        return True
    if border is not None and _close(px, border, tol):
        return True
    return False


def _is_glyph(px, fill, tol, fg=DARK_FG):
    """标题字形/按钮标签墨：fg 白本身，或 fill→fg 之间的字形 AA 过渡像素。

    边线扫描只判断"面板本体墨是否连续"，标题白字及其抗锯齿边缘是子控件文字，
    不是面板边线缺口；统计占比与段数时把这类点整体剔除（既不计墨也不计缺口，
    不进分母）。纯面板/父窗边界的深色 AA 不在此列，仍按缺口如实上报。
    注意：反色（默认动作）按钮自身填充即 fg 白，此时 fill≈fg，不能把按钮本体
    误判成文字字形剔除。
    """
    if fill is not None and _close(fill, fg, tol):
        return False
    if _close(px, fg, tol):
        return True
    # 中间亮度：逐通道落在 fill 与 fg 之间、且明显亮于 fill（AA 过渡），
    # 又不到 fg 实心（实心已被上一条命中）。
    between = all(fill[k] - tol <= px[k] <= fg[k] + tol for k in range(3))
    bright = all(px[k] > fill[k] + 8 for k in range(3))
    return between and bright


def _is_layer_aa(px, fill, body, tol):
    """跨层边界 AA：像素逐通道落在 fill 与下层父窗本体色之间。

    面板透明 pad 环/缝区透出下层本体，两层合成的过渡色（介于面板本体墨与父窗本体
    之间）不是"边线断墨"，统计占比/段数时判为中性，不计缺口。判定不看颜色亮度方向，
    只做 fill↔body 区间归属二分；与字形 AA（fill→fg 提亮）互补。
    """
    if fill is None or body is None:
        return False
    if _close(px, fill, tol) or _close(px, body, tol):
        return False
    return all(min(fill[k], body[k]) - tol <= px[k] <= max(fill[k], body[k]) + tol
               for k in range(3))


def _edge_profile(px_of, pts, neutral_of=None):
    """沿一条边逐像素取墨：返回 (ratio, runs, holes) —— holes=最长连续非墨段。

    neutral_of 命中的点（字形/字形 AA）整体剔除，不进分母、不参与段数/缺口统计。
    """
    kept = [p for p in pts if not (neutral_of and neutral_of(p))]
    ink = [1 if px_of(p) else 0 for p in kept]
    n = len(ink)
    ratio = (float(sum(ink)) / n) if n else 0.0
    runs = 0
    hole = worst = 0
    prev = 0
    for ok in ink:
        if ok:
            if not prev:
                runs += 1
            if hole > worst:
                worst = hole
            hole = 0
        else:
            hole += 1
        prev = ok
    if hole > worst:
        worst = hole
    return ratio, runs, worst


def _corner_check(ppm, ch, bg, tol):
    """T-2026-12-07-04：圆角矩形沿四边 1px 扫描（cut / edges / corners 三条）。"""
    g = _dlggeom()
    if g is None:
        return False, "串口里没有 GUI:dlggeom（探针没跑 / GUI_SERIAL_FILE 未指对）"
    pan = g.get("panel")
    btns = [g.get("b%d" % i) for i in range(3)]
    if not pan or any(b is None for b in btns):
        return False, "dlggeom 缺 panel/b0..b2: %s" % (g,)
    r = g.get("r", 8)
    pad = g.get("pad", 8)
    inset = int(ch.get("inset", 2))
    min_ratio = float(ch.get("min_ratio", 0.98))
    # 角外点要"明显不是墨"：用 tol/2，避免与边框色贴边擦过
    ctol = max(2, tol // 2)

    wanted = ch.get("what", "all")
    if wanted == "panel":
        rects = [("panel", pan)]
    elif wanted == "btns":
        rects = [("b%d" % i, b) for i, b in enumerate(btns)]
    else:
        rects = [("panel", pan)] + [("b%d" % i, b) for i, b in enumerate(btns)]

    msgs = []
    for name, rect in rects:
        x0, y0, w, h = rect
        x1, y1 = x0 + w - 1, y0 + h - 1
        # H21/A：面板底色取样排除三颗按钮（按钮是 PANEL 色，面板本体是 BAR 色）
        excl = btns if name == "panel" else []
        fill, border = _rect_ink(ppm, rect, tol, excl)
        # 面板左缘描边取样落在 8px 透明 pad 环（透出下层本体），不能把下层色当成
        # 面板描边墨；面板角区只按本体 BAR 色判墨，按钮仍带描边判据。
        if name == "panel":
            border = None
        if fill is None:
            return False, "%s 取不到填充色" % name

        # 下层父窗本体色：取面板底 pad 环外一点（透明 pad 透出的 notepad 本体），
        # 出帧回退 DARK_PANEL。仅面板需要（按钮父层即面板本身，不做跨层 AA 归类）。
        body = None
        if name == "panel":
            bx, by = x0 + w // 2, y1 + pad + 1
            body = ppm.px(bx, by) if 0 <= bx < ppm.w and 0 <= by < ppm.h \
                else DARK_PANEL

        # --- cut：外切方形四角（角像素 + 内一格）必须非墨 ---
        cut_pts = [(x0, y0), (x0 + 1, y0 + 1),
                   (x1, y0), (x1 - 1, y0 + 1),
                   (x0, y1), (x0 + 1, y1 - 1),
                   (x1, y1), (x1 - 1, y1 - 1)]
        cut_bad = [p for p in cut_pts
                   if _is_ink(ppm.px(*p), fill, border, ctol)]
        # --- corners：内切圆外一点必须非墨（防穿模）---
        arc_pts = [(x0 + 2, y0 + 2), (x1 - 2, y0 + 2),
                   (x0 + 2, y1 - 2), (x1 - 2, y1 - 2)]
        arc_bad = [p for p in arc_pts
                   if _is_ink(ppm.px(*p), fill, border, ctol)]

        # --- edges：四边逐像素，两端各让出 r+1（圆角弧段不参与直线段判据）---
        # H21/A：面板本体内缩 8px 透明 pad 环，边线扫描要落在本体上（pad 内缩）；
        # 按钮占据的像素是子控件自身墨，不计入面板本体连续性，扫描时跳过按钮矩形。
        p_in = pad if name == "panel" else inset
        excl_pts = btns if name == "panel" else []
        xa, xb = x0 + p_in + r + 1, x1 - p_in - r
        ya, yb = y0 + p_in + r + 1, y1 - p_in - r
        raw_edges = {
            "top": [(x, y0 + p_in) for x in range(xa, xb)],
            "bot": [(x, y1 - p_in) for x in range(xa, xb)],
            "lft": [(x0 + p_in, y) for y in range(ya, yb)],
            "rgt": [(x1 - p_in, y) for y in range(ya, yb)],
        }
        edges = {k: [p for p in pts if not _in_excl(p[0], p[1], excl_pts)]
                 for k, pts in raw_edges.items()}
        def neutral_of(p):
            c = ppm.px(*p)
            return _is_glyph(c, fill, tol) or _is_layer_aa(c, fill, body, tol)
        prof = {}
        for k, pts in edges.items():
            prof[k] = _edge_profile(
                lambda p: _is_ink(ppm.px(*p), fill, border, tol), pts,
                neutral_of)

        bad = []
        if cut_bad:
            bad.append("cut 角未切(=%d)" % len(cut_bad))
        if arc_bad:
            bad.append("穿模(=%d)" % len(arc_bad))
        for k in ("top", "bot", "lft", "rgt"):
            ratio, runs, holes = prof[k]
            if runs != 1:
                bad.append("%s 段数=%d" % (k, runs))
            if holes != 0:
                bad.append("%s 缺墨 %dpx" % (k, holes))
            if ratio < min_ratio:
                bad.append("%s 占比=%.3f" % (k, ratio))
        msgs.append("%s[%d,%d,%d,%d]r%d fill=%s %s %s" % (
            name, x0, y0, w, h, r, fill,
            "/".join("%s:%.3f,%d,%d" % (k, prof[k][0], prof[k][1], prof[k][2])
                     for k in ("top", "bot", "lft", "rgt")),
            ("BAD " + "; ".join(bad)) if bad else "OK"))
        if bad:
            return False, " | ".join(msgs)

    return True, " | ".join(msgs)


def _serial_last(prefix):
    """串口日志里最后一行的某前缀记录（gui_pixel_regress 会导出 GUI_SERIAL_FILE）。"""
    import os
    path = os.environ.get("GUI_SERIAL_FILE", "")
    if not path or not os.path.exists(path):
        path = os.path.join(os.path.dirname(os.path.dirname(
            os.path.abspath(__file__))), "artifacts", "gui-blocks", "pixel-serial.log")
    if not os.path.exists(path):
        return None
    last = None
    for line in open(path, "rb").read().decode("utf-8", "replace").splitlines():
        if line.startswith(prefix):
            last = line
    return last


def _named_rects(prefix, keys):
    """解析"名字 空格 x,y,w,h"格式的串口行（GUI:stgeom / GUI:imgeom 共用）。"""
    line = _serial_last(prefix)
    if not line:
        return None
    toks = line.split()[1:]
    out = {}
    i = 0
    while i < len(toks) - 1:
        if toks[i] in keys:
            vals = [int(x) for x in toks[i + 1].split(",") if x.strip()]
            if len(vals) == 4:
                out[toks[i]] = vals
            i += 2
        else:
            i += 1
    return out


def _stgeom():
    """`GUI:stgeom body .. cat .. opts .. last ..`（拉高后的几何）。

    注意 skip 行 `GUI:stgeom skip reason=...` 同前缀，必须当"没拿到几何"处理，
    否则会被解析成空 dict、下游误报"缺字段"而不是"没进 grow 档"。
    """
    g = _named_rects("GUI:stgeom ", ("body", "cat", "opts", "last"))
    if not g or "body" not in g:
        return None
    return g


def _imgeom():
    """`GUI:imgeom root .. vp .. st ..`（images 收矮后的几何）。"""
    return _named_rects("GUI:imgeom ", ("root", "vp", "st"))


def _st_check(ppm, ch, bg, tol):
    """T-2026-12-06-05：settings 三几何判据（row 主轴 grow / 交叉轴 stretch / 末行贴底）。"""
    what = ch.get("what")
    g = _stgeom()
    if g is None:
        # 分清两层：串口里连 skip 行都没有 = 探针根本没跑/串口没接；有 skip 行 = 没进 grow 档
        skip = _serial_last("GUI:stgeom skip ")
        if skip:
            return False, "没进 grow 档：%s（串口已接，属驱动/命令词问题）" % skip.strip()
        return False, "串口没有 GUI:stgeom（探针没跑 grow 档 / GUI_SERIAL_FILE 未指对）"
    need = ("body", "cat", "opts", "last")
    if any(k not in g for k in need):
        return False, "stgeom 缺字段：%s" % (g,)
    bx, by, bw, bh = g["body"]
    cx, cy, cw, chh = g["cat"]
    ox, oy, ow, oh = g["opts"]
    lx, ly, lw, lh = g["last"]
    tl = int(ch.get("tol_px", 2))

    if what == "row-grow":
        # 只有窗口确实被拉高才谈得上"吃剩余宽"，否则本判据没有意义（不许空判绿）
        min_h = int(ch.get("min_grow_h", 480))
        if bh < min_h:
            return False, ("body.h=%d < %d：窗口没被拉高，grow 判据不成立（探针没生效）"
                           % (bh, min_h))
        cat_w = int(ch.get("cat_w", 96))
        gap = int(ch.get("gap", 8))
        want = bw - cat_w - gap
        ok = abs(ow - want) <= tl
        # 右缘不能越过 body 内容框
        ok = ok and (ox + ow <= bx + bw + tl)
        return ok, ("body.w=%d 期望 opts.w=%d(=%d-%d-%d) 实测=%d x=%d 右缘=%d/body右缘=%d"
                    % (bw, want, bw, cat_w, gap, ow, ox, ox + ow, bx + bw))

    if what == "cross-stretch":
        ok = abs(chh - bh) <= tl and abs(oh - bh) <= tl
        return ok, "body.h=%d cat.h=%d opts.h=%d（期望三者相等 ±%d）" % (bh, chh, oh, tl)

    if what == "sidebar-width":
        want = int(ch.get("cat_w", 220))
        ok = abs(cw - want) <= tl
        return ok, "侧栏宽=%d 期望=%d（±%d）" % (cw, want, tl)

    return False, "unknown stgeom what=%r" % what


def _im_check(ppm, ch, bg, tol):
    """T-2026-12-06-03：收矮后 vp 让位 + min_h 下限 + 状态行不被视口内容覆盖。"""
    g = _imgeom()
    if g is None:
        return False, "串口没有 GUI:imgeom（探针 im-shrink 没跑 / GUI_SERIAL_FILE 未指对）"
    if any(k not in g for k in ("root", "vp", "st")):
        return False, "imgeom 缺字段：%s" % (g,)
    rx, ry, rw, rh = g["root"]
    vx, vy, vw, vh = g["vp"]
    sx, sy, sw, sh = g["st"]
    tl = int(ch.get("tol_px", 2))
    min_h = int(ch.get("min_h", 120))
    gap = int(ch.get("gap", 4))
    natural = int(ch.get("natural_h", 480))

    msgs = []
    bad = []
    if rh >= natural:
        bad.append("root.h=%d 未低于自然高 %d（探针没真收矮）" % (rh, natural))
    if vh < min_h:
        bad.append("vp.h=%d < min_h=%d（被压穿下限）" % (vh, min_h))
    if vy + vh > sy - gap + tl:
        bad.append("vp 底=%d 越过 status 顶=%d（应留 >=%d）" % (vy + vh, sy, gap))
    msgs.append("root.h=%d vp.h=%d vp底=%d status顶=%d" % (rh, vh, vy + vh, sy))
    if bad:
        return False, "; ".join(msgs + bad)

    # 像素哨兵：状态行带内不得出现"视口主色"（= 图像被压进状态行）
    vp_mode = _mode_color(ppm, (vx, vy, vw, vh)) if vw > 2 and vh > 2 else None
    st_mode = _mode_color(ppm, (sx, sy, sw, sh)) if sw > 2 and sh > 2 else None
    if vp_mode is None or st_mode is None:
        msgs.append("像素哨兵跳过（区域太小）")
    elif _close(vp_mode, st_mode, tol):
        msgs.append("像素哨兵跳过（vp 与 status 同色 %s）" % (vp_mode,))
    else:
        n = 0
        for y in range(max(sy, 0), min(sy + sh, ppm.h)):
            for x in range(max(sx, 0), min(sx + sw, ppm.w)):
                if _close(ppm.px(x, y), vp_mode, tol):
                    n += 1
        limit = int(ch.get("sentinel_max", 4))
        msgs.append("状态行内 vp 主色像素=%d(上限 %d)" % (n, limit))
        if n > limit:
            return False, "; ".join(msgs) + " —— 视口内容压进状态行"
    return True, "; ".join(msgs)


def _br_check(ppm, ch, bg, tol):
    """T-2026-12-06-04：content 吃掉纵向余量 + 状态行贴底（读 GUI:brgeom）。"""
    g = _named_rects("GUI:brgeom ", ("root", "vp", "st"))
    if g is None:
        return False, "串口没有 GUI:brgeom（探针 br-grow 没跑 / GUI_SERIAL_FILE 未指对）"
    if any(k not in g for k in ("root", "vp", "st")):
        return False, "brgeom 缺字段：%s" % (g,)
    rx, ry, rw, rh = g["root"]
    vx, vy, vw, vh = g["vp"]
    sx, sy, sw, sh = g["st"]
    tl = int(ch.get("tol_px", 2))

    if ch.get("what") == "status-bottom":
        bottom_st = sy + sh
        bottom_root_content = ry + rh - int(ch.get("pad_y", 8))
        ok = abs(bottom_st - bottom_root_content) <= tl
        return ok, "status 底=%d 根内容底=%d（差 %d，期望 <=%d）" % (
            bottom_st, bottom_root_content, bottom_st - bottom_root_content, tl)

    # content-fill：视口高 = 根内容高 - 标题 - 工具条 - 状态 - 3 个 gap
    natural = int(ch.get("natural_h", 386))
    if rh <= natural:
        return False, "root.h=%d 未高于自然高 %d（探针没真拉高）" % (rh, natural)
    pad_y = int(ch.get("pad_y", 16))
    want = (rh - pad_y - int(ch.get("title", 20)) - int(ch.get("bar", 22))
            - int(ch.get("status", 16)) - 3 * int(ch.get("gap", 4)))
    ok = abs(vh - want) <= tl and abs(vw - (rw - 16)) <= tl
    return ok, "root.h=%d 期望 vp.h=%d 实测=%d；期望 vp.w=%d 实测=%d" % (
        rh, want, vh, rw - 16, vw)


def _run_checks(ppm, checks, bg, tol):
    failures = []
    passed = 0
    # v2.83 R16 P1：断言坐标写在 800x600 设计空间。窗口/内容按绝对像素摆放，
    # 只有"任务栏贴底"这一族随帧高移动（设计 y>=560 视为任务栏带），
    # 中心哨兵 x=400 映射到帧中线。800x600 下映射为恒等，行为不变。
    def scale_pt(pt):
        x, y = int(pt[0]), int(pt[1])
        if y >= 560:
            x = ppm.w // 2 if x == 400 else x
            y = ppm.h - (600 - y)
        return (min(ppm.w - 1, max(0, x)), min(ppm.h - 1, max(0, y)))

    def scale_rect(r):
        x, y = scale_pt((r[0], r[1]))
        return (x, y, max(1, int(r[2])), max(1, int(r[3])))

    for idx, ch in enumerate(checks):
        kind = ch["kind"]
        if kind == "ne_bg":
            pt = scale_pt(tuple(ch["pt"]))
            got = ppm.px(*pt)
            ok = not _close(got, bg, tol)
            msg = "pt=%s got=%s want != bg%s" % (pt, got, bg)
        elif kind == "ne_color":
            pt = scale_pt(tuple(ch["pt"]))
            got = ppm.px(*pt)
            ok = not _close(got, tuple(ch["color"]), tol)
            msg = "pt=%s got=%s want != %s" % (pt, got, tuple(ch["color"]))
        elif kind == "color":
            pt = scale_pt(tuple(ch["pt"]))
            got = ppm.px(*pt)
            ok = _close(got, tuple(ch["color"]), tol)
            msg = "pt=%s got=%s want ~= %s" % (pt, got, tuple(ch["color"]))
        elif kind == "pair_diff":
            pts = [scale_pt(tuple(p)) for p in ch["pts"]]
            g0, g1 = ppm.px(*pts[0]), ppm.px(*pts[1])
            ok = not _close(g0, g1, tol)
            msg = "pts=%s got=(%s,%s) want differ" % (pts, g0, g1)
        elif kind == "region_count":
            rx, ry, rw, rh = scale_rect(ch["rect"])
            want = tuple(ch["color"])
            n = 0
            for y in range(ry, min(ry + rh, ppm.h)):
                for x in range(rx, min(rx + rw, ppm.w)):
                    if _close(ppm.px(x, y), want, tol):
                        n += 1
            ok = n >= int(ch["min"])
            msg = "%s rect=%s count=%d want >=%d ~= %s" % (
                ch.get("label", "region"), ch["rect"], n, ch["min"], want)
        elif kind == "region_bg":
            rx, ry, rw, rh = scale_rect(ch["rect"])
            bad = 0
            for y in range(ry, min(ry + rh, ppm.h)):
                for x in range(rx, min(rx + rw, ppm.w)):
                    if not _close(ppm.px(x, y), bg, tol):
                        bad += 1
            ok = bad <= int(ch["max_bad"])
            msg = "%s rect=%s non-bg=%d want <=%d bg=%s" % (
                ch.get("label", "region"), ch["rect"], bad,
                int(ch["max_bad"]), bg)
        elif kind == "dlg":
            ok, msg = _dlg_check(ppm, ch, bg, tol)
        elif kind == "corner":
            ok, msg = _corner_check(ppm, ch, bg, tol)
        elif kind == "stgeom":
            ok, msg = _st_check(ppm, ch, bg, tol)
        elif kind == "imgeom":
            ok, msg = _im_check(ppm, ch, bg, tol)
        elif kind == "brgeom":
            ok, msg = _br_check(ppm, ch, bg, tol)
        elif kind == "dots":
            # 三色圆点：按颜色找 blob，量圆心距/直径/右缘留白/是否越出标题条。
            bx, by, bw, bh = scale_rect(ch["bar"])
            tol = int(ch.get("tol", 24))
            dia = int(ch["dia"])
            gap = int(ch["gap"])
            boxes = []
            for col in [tuple(c) for c in ch["colors"]]:
                x0 = y0 = 1 << 30
                x1 = y1 = -1
                n = 0
                for y in range(by, min(by + bh, ppm.h)):
                    for x in range(bx, min(bx + bw, ppm.w)):
                        if _close(ppm.px(x, y), col, tol):
                            n += 1
                            if x < x0: x0 = x
                            if y < y0: y0 = y
                            if x > x1: x1 = x
                            if y > y1: y1 = y
                boxes.append((x0, y0, x1, y1, n))
            bad = []
            for i, (x0, y0, x1, y1, n) in enumerate(boxes):
                if n < 60:
                    bad.append("dot%d 命中像素仅 %d（实心圆应 >=60）" % (i, n))
                    continue
                w, h = x1 - x0 + 1, y1 - y0 + 1
                if abs(w - dia) > 1 or abs(h - dia) > 1:
                    bad.append("dot%d 直径 %dx%d 期望 %d±1" % (i, w, h, dia))
                if y0 < by or y1 >= by + bh:
                    bad.append("dot%d 越出标题条 y=%d..%d bar=%d..%d"
                               % (i, y0, y1, by, by + bh - 1))
            if not bad:
                cx = [(b[0] + b[2]) / 2.0 for b in boxes]
                cy = [(b[1] + b[3]) / 2.0 for b in boxes]
                if max(cy) - min(cy) > 1:
                    bad.append("三圆心不在同一水平线: y=%s" % cy)
                for i in range(2):
                    d = cx[i + 1] - cx[i]
                    if abs(d - gap) > 1:
                        bad.append("圆心距 %d->%d = %.1f 期望 %d±1" % (i, i + 1, d, gap))
                if not (cx[0] < cx[1] < cx[2]):
                    bad.append("左右顺序不是 黄/绿/红（左起最小化/全屏/关闭）: x=%s" % cx)
                # 窗口/标题条按绝对像素摆放，只有任务栏那一族随帧高移动
                # （scale_react 只重映射 y>=560），所以窗口右缘不随帧宽缩放。
                win_r = ch["win_right"]
                lo, hi = ch["right_margin"]
                m = win_r - (boxes[2][2] + 1)
                if not (lo <= m <= hi):
                    bad.append("最右圆右缘距窗口右缘 %d，期望 %d..%d" % (m, lo, hi))
            ok = not bad
            msg = "dots dia/dx=%s bar=%s %s" % (
                [(b[2] - b[0] + 1, b[3] - b[1] + 1, b[4]) for b in boxes],
                ch["bar"], "; ".join(bad))
        elif kind == "dots_hc":
            # HC：实心圆必须变空心描边 + 形状区分（判据只看形状与空心，不看颜色）。
            bx, by, bw, bh = scale_rect(ch["bar"])
            # 标题条底色取样点：标题条中部空白（远离三圆、避开窗口圆角带与
            # 右端 TBAR_DOT_PAD 留白——那条留白是根窗面板底色，不在 bar 上）。
            base = ppm.px(min(bx + bw // 2, ppm.w - 1),
                          min(by + bh // 2, ppm.h - 1))
            bad = []
            for i, (ex, ey) in enumerate(ch["centers"]):
                cx, cy = scale_pt((ex, ey))
                shape = ch["shapes"][i]
                half = ch["dia"] // 2
                if not _close(ppm.px(cx, cy), base, 6):
                    bad.append("dot%d 中心不空（仍是实心填充）px=%s" % (i, ppm.px(cx, cy)))
                ink = 0
                for y in range(max(0, cy - half + 1), min(ppm.h, cy + half)):
                    for x in range(max(0, cx - half + 1), min(ppm.w, cx + half)):
                        if not _close(ppm.px(x, y), base, 6):
                            ink += 1
                if ink < 16:
                    bad.append("dot%d 描边像素仅 %d（应为空心描边，不是空白）" % (i, ink))
                corner_empty = _close(ppm.px(cx - half + 1, cy - half + 1), base, 6)
                if shape == "square" and corner_empty:
                    bad.append("dot%d 方形：外角应为墨" % i)
                if shape in ("circle", "diamond") and not corner_empty:
                    bad.append("dot%d %s：外角应为底（现为墨）" % (i, shape))
                # 对角 (c-5,c-5)：圆环半径 7.07 落在 [6,8] 环上→有墨；
                # 菱形 |dx|+|dy|=10 超出外径 8→空；方形那里在内孔里→空。
                diag_ink = not _close(ppm.px(cx - 5, cy - 5), base, 6)
                if shape == "circle" and not diag_ink:
                    bad.append("dot%d 圆形：(c-5,c-5) 应落在环上" % i)
                if shape in ("diamond", "square") and diag_ink:
                    bad.append("dot%d %s：(c-5,c-5) 应在形外/孔内" % (i, shape))
            ok = not bad
            msg = "dots_hc bar=%s %s" % (ch["bar"], "; ".join(bad))
        else:
            failures.append("check %d: unknown kind %r" % (idx, kind))
            continue

        if ok:
            passed += 1
            print("  ok  [%d] %s" % (idx, msg))
        else:
            failures.append("check %d: %s" % (idx, msg))
            print("  FAIL[%d] %s" % (idx, msg))
    return passed, failures


def main():
    ap = argparse.ArgumentParser(description="GUI desktop PPM pixel asserts")
    ap.add_argument("ppm", help="QEMU screendump P6 PPM")
    ap.add_argument("--group", choices=sorted(CHECK_GROUPS.keys()),
                    default="dark", help="check group (default dark)")
    ap.add_argument("--bg", default=None,
                    help="desktop bg R,G,B (default: group token bg)")
    ap.add_argument("--tol", type=int, default=6,
                    help="per-channel tolerance (default 6)")
    args = ap.parse_args()

    checks = CHECK_GROUPS[args.group]
    bg_raw = args.bg or ",".join(str(v) for v in GROUP_BG[args.group])
    try:
        bg = tuple(int(v) for v in bg_raw.split(","))
        if len(bg) != 3:
            raise ValueError
    except ValueError:
        print("FAIL: --bg must be R,G,B ints")
        return 2

    try:
        ppm = Ppm(args.ppm)
    except (OSError, RuntimeError) as e:
        print("FAIL: %s" % e)
        return 2

    print("frame=%dx%d group=%s bg=%s tol=%d" %
          (ppm.w, ppm.h, args.group, bg, args.tol))
    passed, failures = _run_checks(ppm, checks, bg, args.tol)
    print("== %d/%d checks passed ==" % (passed, len(checks)))
    if failures:
        print("RESULT=FAIL")
        for f in failures:
            print("  - " + f)
        return 1
    print("RESULT=PASS")
    return 0


if __name__ == "__main__":
    sys.exit(main())
