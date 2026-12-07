#!/usr/bin/env python3
"""阶段 1 —— 可交互宿主原型（零 QEMU）。

在 Linux 宿主上把「浏览器窗口」做成可跑的模型：块树由仓库冻结工具链
`tools/blkhtml/html2blk.py` 生成（布局口径与内核 CE 通道同源），绘制由
`tools/blkhtml/preview.py` 完成（圆角掩码复刻 paint.c），本脚本只补三样：

  1. 事件循环 + 命中测试（按块树 rect，口径同内核 input.c 的矩形命中）；
  2. 多标签数据模型（BR_TAB_MAX=3，每标签独立 URL / 历史 / 文档 / 滚动位）；
  3. 视口平移（OVF_SCROLL 语义：内容子树整体平移 + 只在自己的裁剪框内落笔）。

视口平移的做法与内核 `paint_trans_push` 同构：把视口节点当成一棵独立子树的根
重新绘制到 720×416 的缓冲里（帧外的像素天然被丢弃 = 裁剪），再贴回主帧。
因此「滚动只动内容、不动 chrome」不是靠断言凑出来的，而是绘制通道本身的性质。

用法：
    python3 browser_proto.py --selftest          # 断言 + 全场景出帧
    python3 browser_proto.py --scenario tabs     # 只跑某组
    python3 browser_proto.py --frame --scroll 208  # 单帧
产物全部写在本脚本同级目录。
"""
import argparse
import copy
import hashlib
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, "..", "..", ".."))
BLKHTML = os.path.join(REPO, "tools", "blkhtml")
sys.path.insert(0, BLKHTML)

import html2blk                      # noqa: E402
import preview                       # noqa: E402
import blkcommon as bc               # noqa: E402

# ---------------------------------------------------------------------------
# 实现参数（8pt 网格；与 docs/.../browser-v2.md §2.1 实现参数表一致）
# ---------------------------------------------------------------------------
WIN_X, WIN_Y = 24, 40                # 落位（两档分辨率都放得下，见 G4）
WIN_W, WIN_H = 736, 528              # 整窗
PAD = 8                              # 窗内边距
BAND_TITLE = 24                      # 标题条
BAND_TABS = 24                       # 标签条
BAND_TOOL = 24                       # 工具条
VP_W, VP_H = 720, 416                # 内容视口（26 行 × 16px）
BAND_STATUS = 24                     # 状态行
assert PAD * 2 + BAND_TITLE + BAND_TABS + BAND_TOOL + VP_H + BAND_STATUS == WIN_H
assert PAD * 2 + VP_W == WIN_W

TAB_W = 112                          # 单个标签
TAB_MAX = 3                          # BR_TAB_MAX
TBAR_BTN_W = 56                      # Back/Fwd/Rel 各 56×24（6 字符 + 描边）
TBAR_BTN_GAP = 4
TITLE_BTN_W = 24                     # - / [] / x
SB_THICK = 6                         # 滚动条 6px（sb.c 口径）
SB_RESERVE = 8                       # 内容右侧预留：sb.c 的条画在块内右缘（浮层），
                                     # 不占布局宽；6px 向上取 8 的倍数只留 2px 呼吸
LINE_W = VP_W - PAD * 2 - SB_RESERVE  # 696（首版 688 已按 sb.c 实值修正）
LINE_H = 16

# 帧内坐标（帧 = 整窗 736×528；桌面落位 (24,40) 只在 G4 合成时使用）
def ax(px): return PAD + px
def ay(py): return PAD + py

VP_ABS = (ax(0), ay(BAND_TITLE + BAND_TABS + BAND_TOOL))
TOOL_ABS_Y = ay(BAND_TITLE + BAND_TABS)
TAB_ABS_Y = ay(BAND_TITLE)
TITLE_ABS_Y = ay(0)
STATUS_ABS_Y = ay(BAND_TITLE + BAND_TABS + BAND_TOOL + VP_H)

THEME = "dark"
MODE = "app"          # app = 直角 + 1px 描边（内核对齐档）；圆角靠 data-radius
COL = bc.palette(THEME)


# ---------------------------------------------------------------------------
# 文档（宿主本地的"页面"）
# ---------------------------------------------------------------------------
def make_doc(tag, n_lines):
    out = []
    for i in range(n_lines):
        out.append("Line %02d [%s] the quick brown fox jumps over the lazy dog 0123456789."
                   % (i, tag))
    return out


DOCS = {
    "home":   make_doc("home", 18),
    "docs":   make_doc("docs", 34),
    "long":   make_doc("long", 78),      # ≈ 3 屏（416×3 = 1248 < 78×16 = 1248）
    "about":  ["CatOS Browser v2 host prototype.",
               "Tabs: 3 max. Scroll: OVF_SCROLL inside the viewport only.",
               "Chrome is painted from a separate pass, so scrolling cannot move it."],
}


def new_tab(title, url, doc_key):
    return {
        "title": title,
        "url": url,
        "doc": doc_key,
        "hist": [url],
        "cur": 0,
        "scroll": 0,
    }


def new_state():
    return {
        "tabs": [new_tab("Home", "http://catos.local/home", "home")],
        "active": 0,
        "addr": "http://catos.local/home",
        "addr_focus": False,
        "status_l": "Ready",
        "status_r": "0 KB · 0 ms",
        "last_event": "",
    }


# ---------------------------------------------------------------------------
# HTML 生成（受控子集：div / span / button / input / img / hr / br / c-icon）
# ---------------------------------------------------------------------------
CSS = """
.win   { background: panel; border: 1px; padding: 8; }
.tbar  { display: flex; flex-direction: row; align-items: center;
         justify-content: space-between; background: bar; width: 720px; }
.band  { display: flex; flex-direction: row; align-items: center; gap: 4;
         background: bar; width: 720px; }
.tabs  { display: flex; flex-direction: row; align-items: center; gap: 0;
         background: bar; width: 720px; }
.tb    { background: bar; border: 1px; width: 24px; height: 24px; }
.tab   { background: bar; border: 1px; width: 112px; height: 24px; }
.tabon { background: panel; border: 1px; width: 112px; height: 24px; }
.plus  { background: bar; border: 1px; width: 32px; height: 24px; }
.btn   { background: bar; border: 1px; width: 56px; height: 24px; }
.addr  { background: bg; border: 1px; width: 472px; height: 24px; }
.vp    { display: flex; flex-direction: column; align-items: center; gap: 0;
         background: bg; width: 720px; height: 416px; overflow: scroll; padding: 8; }
.line  { width: 688px; height: 16px; }
.card  { display: flex; flex-direction: column; gap: 0;
         background: panel; border: 1px; width: 640px; height: 56px; padding: 8; }
.cardline { width: 616px; height: 16px; }
.cardv2 { display: flex; flex-direction: column; gap: 0;
          background: panel; border: 1px; width: 640px; height: 72px; padding: 8; }
.cardin { display: flex; flex-direction: column; gap: 0;
          background: bg; width: 600px; height: 32px; padding: 8; }
.link   { width: 582px; height: 16px; }
.img600 { width: 600px; height: 338px; }
.stl   { width: 360px; height: 16px; }
.str   { width: 360px; height: 16px; }
"""


def esc(s):
    return (s.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;"))


def build_html(state):
    tab = state["tabs"][state["active"]]

    # 标题条：标题 + [-][[]][x]
    tb_btns = ""
    for i, label in enumerate(["-", "[]", "x"]):
        tb_btns += '<button class="tb">%s</button>' % esc(label)

    # 标签条：固定 3 个槽位 + "+"；空槽不出块（避免画出假标签）
    tabs_html = ""
    for i in range(TAB_MAX):
        if i < len(state["tabs"]):
            cls = "tabon" if i == state["active"] else "tab"
            tabs_html += '<button class="%s">%s</button>' % (
                cls, esc(state["tabs"][i]["title"]))
    tabs_html += '<button class="plus">+</button>'

    # 工具条：Back / Fwd / Reload + 地址栏
    tool = ('<button class="btn">Back</button><button class="btn">Fwd</button>'
            '<button class="btn">Reload</button>')

    # 内容：文档行（行块），第二行起做一张卡片示例，验证 div 容器 + 逐角圆角
    if state.get("v2body"):
        body = build_body_v2(state, tab)
    else:
        lines = state["tabs"][state["active"]].get("doclines")
        if lines is None:
            lines = DOCS[tab["doc"]]
        body = ""
        for i, ln in enumerate(lines):
            if i == 2:
                body += ('<div class="card" data-radius="8 8 8 8">'
                         '<span class="cardline">Card: div -> COLUMN container, '
                         'radius 8 (quantized to paint.c %s)</span>'
                         '<span class="cardline">Second line inside the same card.</span>'
                         '</div>')
            body += '<span class="line">%s</span>' % esc(ln)

    status = ('<span class="stl">%s</span>'
              '<span class="str" data-tabular>%s</span>'
              % (esc(state["status_l"]), esc(state["status_r"])))

    return ('<html><head><style>%s</style></head><body>'
            '<div class="win" style="width:736px;height:528px;">'
            '<div class="tbar" style="height:24px;">'
            '<span style="width:520px;height:16px;">CatOS Browser  -  %s</span>%s</div>'
            '<div class="tabs" style="height:24px;width:720px;">%s</div>'
            '<div class="band" style="height:24px;width:720px;">%s'
            '<input class="addr" type="text" placeholder="%s"></input></div>'
            '<div class="vp">%s</div>'
            '<div class="band" style="height:24px;width:720px;">%s</div>'
            '</div></body></html>'
            % (CSS, esc(tab["title"]), tb_btns, tabs_html, tool,
               esc(state["addr"]), body, status))


def convert(html, frame_w=WIN_W, frame_h=WIN_H):
    tree, diag = html2blk.convert(html, "browser-proto", THEME, frame_w, frame_h)
    if diag.hard_fail:
        raise SystemExit("html2blk hard fail:\n  " + "\n  ".join(diag.lines()[:10]))
    return tree


def find(node, pred):
    out = []
    def walk(n):
        if pred(n):
            out.append(n)
        for c in n.get("children") or []:
            walk(c)
    walk(node)
    return out


def viewport_node(tree):
    vs = find(tree["root"], lambda n: n.get("rect", {}).get("w") == VP_W
               and n.get("rect", {}).get("h") == VP_H)
    if len(vs) != 1:
        raise SystemExit("viewport not unique: %d" % len(vs))
    return vs[0]


# ---------------------------------------------------------------------------
# 绘制：主帧 = chrome 通道 + 视口通道（平移 + 裁剪）+ 合成层装饰
# ---------------------------------------------------------------------------
def paste(dst, src, x0, y0):
    for y in range(src.h):
        dy = y0 + y
        if not (0 <= dy < dst.h):
            continue
        s = src.rows[y]
        d = dst.rows[dy]
        for x in range(src.w):
            dx = x0 + x
            if 0 <= dx < dst.w:
                o, so = dx * 3, x * 3
                d[o:o + 3] = s[so:so + 3]


def prune_outside(node, top, bottom):
    """只留下与视口相交的子树：完全滚出去的块直接不画（负坐标会被绘制层夹到 0）。"""
    keep = []
    for c in node.get("children") or []:
        r = c["rect"]
        if r["y"] + r["h"] <= top or r["y"] >= bottom:
            continue
        if c.get("children"):
            c["children"] = prune_outside(c, top, bottom)
        keep.append(c)
    return keep


def translated_tree(tree, scroll):
    """OVF_SCROLL 语义：只平移子树几何（不改子树尺寸），由拷贝窗口完成裁剪。"""
    t = copy.deepcopy(tree)
    vp = viewport_node(t)
    for c in vp.get("children") or []:
        c["rect"]["y"] -= scroll
    vp["children"] = prune_outside(vp, vp["rect"]["y"], vp["rect"]["y"] + vp["rect"]["h"])
    return t


def chrome_only(tree):
    """chrome 通道：内容子块全部摘掉，只留窗口骨架（视口只留底色）。"""
    t = copy.deepcopy(tree)
    viewport_node(t)["children"] = []
    return t


def copy_region(dst, src, x0, y0, w, h):
    """把 src 的一块矩形拷到 dst —— 这就是 clip 的等价实现。"""
    for y in range(h):
        srow = src.rows[y0 + y]
        drow = dst.rows[y0 + y]
        drow[x0 * 3:(x0 + w) * 3] = srow[x0 * 3:(x0 + w) * 3]


def draw_scrollbar(buf, scroll, extent):
    """sb.c 口径：track 6px + thumb（比例=视口/内容，偏移=scroll/内容）。"""
    if extent <= VP_H:
        return
    x = VP_ABS[0] + VP_W - SB_THICK
    y = VP_ABS[1]
    buf.fill_rect(x, y, SB_THICK, VP_H, COL["line"])
    thumb = max(SB_THICK, int(round(VP_H * (VP_H / float(extent)))))
    travel = VP_H - thumb
    max_scroll = max(1, extent - VP_H)
    off = int(round(travel * (scroll / float(max_scroll))))
    buf.fill_rect(x, y + off, SB_THICK, thumb, COL["bar"])


def draw_caret(buf, state):
    if not state["addr_focus"]:
        return
    x = ax(0) + TBAR_BTN_W * 3 + TBAR_BTN_GAP * 3 + 2 + 8 * len(state["addr"])
    y = TOOL_ABS_Y + (BAND_TOOL - 16) // 2
    buf.fill_rect(x, y, 2, 16, COL["accent"])


def render(state):
    tree = convert(build_html(state))
    tab = state["tabs"][state["active"]]
    vp = viewport_node(tree)
    extent = max((c["rect"]["y"] + c["rect"]["h"] for c in vp["children"]),
                 default=VP_H) - vp["rect"]["y"]
    # 两条绘制通道：chrome 一条、内容一条；只在视口矩形内合成（= paint 的 clip）
    buf = preview.render_png(chrome_only(tree), MODE, THEME)
    t2 = translated_tree(tree, tab["scroll"])
    buf2 = preview.render_png(t2, MODE, THEME)
    copy_region(buf, buf2, VP_ABS[0], VP_ABS[1], VP_W, VP_H)
    draw_scrollbar(buf, tab["scroll"], extent)
    draw_caret(buf, state)
    return buf, {"extent": extent, "tree": tree}


def save(buf, name):
    path = os.path.join(HERE, name)
    preview.write_png(path, buf)
    return path


def sha(buf):
    return hashlib.sha256(b"".join(bytes(r) for r in buf.rows)).hexdigest()


# ---------------------------------------------------------------------------
# 命中测试（口径同内核：块树 rect 逐层命中，后建的在上）
# ---------------------------------------------------------------------------
def title_btn_rects():
    """标题条三钮的帧内矩形（右对齐，自右向左：close / full / min）。"""
    out = {}
    rx = ax(VP_W)
    for i, label in enumerate(["close", "full", "min"]):
        bx = rx - TITLE_BTN_W * (i + 1) - 2 * i
        out[label] = (bx, TITLE_ABS_Y, TITLE_BTN_W, BAND_TITLE)
    return out


def hit(state, x, y):
    """返回 (target, extra)。坐标为整帧绝对像素。"""
    # 标题条三钮（右对齐）
    for label, (bx, by, bw, bh) in title_btn_rects().items():
        if bx <= x < bx + bw and by <= y < by + bh:
            return ("title", label)
    # 标签 + "+"
    for i in range(len(state["tabs"])):
        tx = ax(i * TAB_W)
        if tx <= x < tx + TAB_W and TAB_ABS_Y <= y < TAB_ABS_Y + BAND_TABS:
            if x >= tx + TAB_W - 20:          # 标签右侧 20px = 关闭钮
                return ("tabclose", i)
            return ("tab", i)
    px = ax(len(state["tabs"]) * TAB_W)
    if px <= x < px + 32 and TAB_ABS_Y <= y < TAB_ABS_Y + BAND_TABS:
        return ("newtab", None)
    # 工具条按钮
    for i, name in enumerate(["back", "fwd", "reload"]):
        bx = ax(i * (TBAR_BTN_W + TBAR_BTN_GAP))
        if bx <= x < bx + TBAR_BTN_W and TOOL_ABS_Y <= y < TOOL_ABS_Y + BAND_TOOL:
            return ("btn", name)
    ax0 = ax(3 * (TBAR_BTN_W + TBAR_BTN_GAP))
    if ax0 <= x < ax(0) + TBAR_BTN_W * 3 + TBAR_BTN_GAP * 3 + 500 and \
            TOOL_ABS_Y <= y < TOOL_ABS_Y + BAND_TOOL:
        return ("addr", None)
    # 内容视口
    if VP_ABS[0] <= x < VP_ABS[0] + VP_W and VP_ABS[1] <= y < VP_ABS[1] + VP_H:
        return ("content", None)
    if STATUS_ABS_Y <= y < STATUS_ABS_Y + BAND_STATUS:
        return ("status", None)
    return ("window", None)


def hit_node(tree, x, y):
    """块树逐层命中，返回最深的包含点节点（口径同内核 input.c 矩形命中）。"""
    best = [None]

    def walk(n):
        r = n.get("rect")
        if r and r["x"] <= x < r["x"] + r["w"] and r["y"] <= y < r["y"] + r["h"]:
            best[0] = n
            for c in n.get("children") or []:
                walk(c)
    walk(tree["root"])
    return best[0]


def _vp_extent(n):
    ch = n.get("children") or []
    return max((c["rect"]["y"] + c["rect"]["h"] for c in ch),
               default=n["rect"]["y"] + n["rect"]["h"]) - n["rect"]["y"]


def scrollable_ancestor(tree, node):
    """input.c:274-277 口径：沿父链找最近的「OVF_SCROLL 且滚动条可见」的块。"""
    if node is None:
        return None
    pmap = bc.parent_map(tree["root"])
    by_id = {n["id"]: n for n in bc.iter_nodes(tree["root"])}
    cur = node
    while cur is not None:
        if cur.get("overflow") == "scroll" and cur.get("scrollbar", 0) != 2:
            ext = _vp_extent(cur)
            if ext > cur["rect"]["h"]:
                return cur, ext
        pid = pmap.get(cur["id"], 0)
        if not pid or pid == cur["id"]:        # 0 = 无父（root 哨兵），防自环
            return None
        cur = by_id.get(pid)
    return None


def wheel_at(state, tree, x, y, dz):
    """滚轮：先树级命中，再沿父链找可滚动祖先（不是"点哪滚哪"）。"""
    node = hit_node(tree, x, y)
    got = scrollable_ancestor(tree, node)
    if not got:
        state["last_event"] = "wheel ignored (no scrollable ancestor)"
        return None
    vp, ext = got
    tab = state["tabs"][state["active"]]
    step = dz * 3 * LINE_H                    # sb.c：一格 = 3 行行高
    tab["scroll"] = max(0, min(ext - vp["rect"]["h"], tab["scroll"] + step))
    state["last_event"] = "wheel dz=%+d scroll=%d" % (dz, tab["scroll"])
    return tab["scroll"]


def N(px, py):
    """像素 → 归一化 0..1000（事件注入用，口径写在报告里）。"""
    return (int(round(px * 1000.0 / WIN_W)), int(round(py * 1000.0 / WIN_H)))


def unN(nx, ny):
    return (int(round(nx * WIN_W / 1000.0)), int(round(ny * WIN_H / 1000.0)))


# ---------------------------------------------------------------------------
# 事件派发
# ---------------------------------------------------------------------------
def navigate(state, url, push=True):
    tab = state["tabs"][state["active"]]
    tab["url"] = url
    tab["scroll"] = 0
    if push:
        if tab["cur"] < len(tab["hist"]) - 1:
            tab["hist"] = tab["hist"][:tab["cur"] + 1]
        tab["hist"].append(url)
        tab["cur"] = len(tab["hist"]) - 1
    else:
        tab["hist"][tab["cur"]] = url
    key = "long" if "long" in url else ("docs" if "docs" in url else "home")
    tab["doc"] = key
    tab["title"] = key.capitalize()
    state["addr"] = url
    state["addr_focus"] = False
    state["status_l"] = "Ready"
    state["status_r"] = "%d KB · %d ms" % (len(DOCS[key]) * 74 // 1024 + 1, 140 + len(key) * 30)
    state["last_event"] = "navigate %s" % url


def click(state, x, y):
    target, extra = hit(state, x, y)
    tabs = state["tabs"]
    if target == "tab":
        state["active"] = extra
        state["addr"] = tabs[extra]["url"]
        state["addr_focus"] = False
        state["status_l"] = "Ready"
        state["last_event"] = "activate tab %d" % extra
    elif target == "tabclose":
        if len(tabs) > 1:
            del tabs[extra]
            state["active"] = min(state["active"], len(tabs) - 1)
            state["addr"] = tabs[state["active"]]["url"]
            state["last_event"] = "close tab %d" % extra
    elif target == "newtab":
        if len(tabs) < TAB_MAX:
            tabs.append(new_tab("About", "http://catos.local/about", "about"))
            state["active"] = len(tabs) - 1
            state["addr"] = tabs[-1]["url"]
            state["last_event"] = "new tab %d" % (len(tabs) - 1)
    elif target == "btn":
        tab = tabs[state["active"]]
        if extra == "back" and tab["cur"] > 0:
            tab["cur"] -= 1
            navigate(state, tab["hist"][tab["cur"]], push=False)
            state["last_event"] = "back -> %s" % tab["url"]
        elif extra == "fwd" and tab["cur"] < len(tab["hist"]) - 1:
            tab["cur"] += 1
            navigate(state, tab["hist"][tab["cur"]], push=False)
            state["last_event"] = "fwd -> %s" % tab["url"]
        elif extra == "reload":
            navigate(state, tab["url"], push=False)
            state["last_event"] = "reload"
    elif target == "addr":
        state["addr_focus"] = True
        state["addr"] = ""
        state["last_event"] = "addr focus"
    elif target == "content":
        state["addr_focus"] = False
    return target, extra


def type_text(state, s):
    if state["addr_focus"]:
        state["addr"] += s


def wheel(state, dz):
    tab = state["tabs"][state["active"]]
    ext = DOCS[tab["doc"]]
    extent = 16 * len(ext) + 56 + 8   # 行 + 卡片大致高（渲染时以真实 extent 为准）
    max_scroll = max(0, extent - VP_H)
    tab["scroll"] = max(0, min(max_scroll, tab["scroll"] + dz * 3 * LINE_H))
    state["last_event"] = "wheel dz=%+d scroll=%d" % (dz, tab["scroll"])
    return tab["scroll"]


# ---------------------------------------------------------------------------
# 场景
# ---------------------------------------------------------------------------
LOG = []


def log(s):
    LOG.append(s)
    print(s)



# ---------------------------------------------------------------------------
# v2 页内容（div 栈 / 圆角 / PNG / 链接 / 错误页）——阶段 2 逐步对应
# ---------------------------------------------------------------------------
V2_HREF = "sample://local/docs"


def build_body_v2(state, tab):
    """网页正文的 v2 形态：与 browser.c 的 br2_card_stack / br2_img_page /
    br2_err_page 一一对应（div 深度、半径、图片尺寸、错误页三段）。"""
    doc = tab["doc"]
    if doc == "err":
        return ('<div class="cardv2" data-radius="8 8 8 8">'
                '<span class="cardline">HTTPS not supported</span>'
                '<span class="cardline">TLS certs are not verified; https is blocked '
                'on purpose (netstack.c -7).</span>'
                '<button class="btn">Retry</button></div>'
                '<span class="line">err page: kind 1=https 2=fetch 3=img</span>')
    if doc == "png":
        return ('<span class="line">PNG decoded -> 320x180 RGB</span>'
                '<div class="img600" data-img="320x180"></div>'
                '<span class="line">img above: dw = 600, dh = h*600/w (aspect kept)</span>'
                '<span class="line">block = BLK_IMAGE, pix 320x180, req 600x338</span>')
    # 默认 page：div 深度 2 + 链接行，其余正文行照排
    body = ('<span class="line">Line 00 [page] the quick brown fox 0123456789</span>'
            '<span class="line">Line 01 [page] the quick brown fox 0123456789</span>'
            '<div class="cardv2" data-radius="8 8 8 8">'
            '<span class="cardline">div depth 1: COLUMN pad8 radius8 border1</span>'
            '<div class="cardin" data-radius="0 0 0 0">'
            '<span class="cardline">div depth 2: inner COLUMN pad8 radius0</span>'
            '<span class="link" data-link="%s">link: %s</span>'
            '</div></div>' % (esc(V2_HREF), esc(V2_HREF)))
    lines = state["tabs"][state["active"]].get("doclines")
    if lines is None:
        lines = DOCS.get(doc, DOCS["home"])
    for ln in lines[3:]:
        body += '<span class="line">%s</span>' % esc(ln)
    return body


def nodes_by_size(tree, w=None, h=None):
    return find(tree["root"], lambda n: (w is None or n.get("rect", {}).get("w") == w)
                and (h is None or n.get("rect", {}).get("h") == h))


def depth_of(tree, target):
    """节点在树中的深度（root=0）；找不到返回 -1。"""
    best = [-1]

    def walk(n, d):
        if n is target:
            best[0] = d
        for c in n.get("children") or []:
            walk(c, d + 1)
    walk(tree["root"], 0)
    return best[0]


def px(buf, x, y):
    r = buf.rows[y]
    return (r[x * 3], r[x * 3 + 1], r[x * 3 + 2])


def scenario_events():
    """G1 事件循环 + 命中测试：地址栏聚焦 → 输入 → 回车 → Back。"""
    st = new_state()
    frames = []

    buf, _ = render(st)
    frames.append(save(buf, "01a_events_idle.png"))

    click(st, *unN(*N(300, TOOL_ABS_Y + 12)))          # 点地址栏
    type_text(st, "catos.local/docs")
    buf, _ = render(st)
    frames.append(save(buf, "01b_events_addr_focus.png"))

    navigate(st, "http://catos.local/docs")            # 回车提交
    buf, _ = render(st)
    frames.append(save(buf, "01c_events_navigated.png"))

    click(st, *unN(*N(56, TOOL_ABS_Y + 12)))           # 点 Back
    buf, _ = render(st)
    frames.append(save(buf, "01d_events_back.png"))

    # 命中图：5×5 网格探针，落在已知控件的点必须解析成对应目标
    probes = []
    tb = title_btn_rects()
    checks = [
        ((tb["min"][0] + 12, tb["min"][1] + 12), ("title", "min")),
        ((tb["close"][0] + 12, tb["close"][1] + 12), ("title", "close")),
        ((ax(20), TAB_ABS_Y + 12), ("tab", 0)),
        ((ax(len(st["tabs"]) * TAB_W + 12), TAB_ABS_Y + 12), ("newtab", None)),
        ((ax(20), TOOL_ABS_Y + 12), ("btn", "back")),
        ((ax(TBAR_BTN_W + TBAR_BTN_GAP + 20), TOOL_ABS_Y + 12), ("btn", "fwd")),
        ((ax(300), TOOL_ABS_Y + 12), ("addr", None)),
        ((ax(300), VP_ABS[1] + 100), ("content", None)),
        ((ax(300), STATUS_ABS_Y + 12), ("status", None)),
    ]
    for (x, y), want in checks:
        got = hit(st, x, y)
        probes.append({"x": x, "y": y, "want": want, "got": got, "ok": got == want})
    log("G1 hit-probe: %d/%d ok" % (sum(p["ok"] for p in probes), len(probes)))
    return frames, probes


def scenario_tabs():
    """G2 多标签：新建 / 到上限 / 激活（带各自滚动位）/ 关闭。"""
    st = new_state()
    frames, checks = [], []

    def snap(name):
        buf, _ = render(st)
        frames.append(save(buf, name))
        return buf

    def plus():
        click(st, *unN(*N(ax(len(st["tabs"]) * TAB_W + 12), TAB_ABS_Y + 12)))

    def wheel_content(dz):
        _buf, meta = render(st)
        return wheel_at(st, meta["tree"], ax(VP_W // 2), VP_ABS[1] + VP_H // 2, dz)

    snap("02a_tabs_1.png")
    navigate(st, "http://catos.local/docs")
    snap("02b_tabs_1_docs.png")

    # 标签 1 自己滚起来，稍后证明切走再切回滚动位还在
    for _ in range(4):
        wheel_content(+1)
    snap("02c_tabs_1_scrolled.png")
    scroll_tab0 = st["tabs"][0]["scroll"]

    plus()                                        # 标签 2（about，自有历史）
    snap("02d_tabs_2.png")
    plus()                                        # 标签 3
    snap("02e_tabs_3_max.png")

    before = len(st["tabs"])
    plus()                                        # 已到 BR_TAB_MAX，必须无效
    checks.append(("max3", before == 3 and len(st["tabs"]) == 3))

    click(st, *unN(*N(ax(20), TAB_ABS_Y + 12)))    # 激活标签 1
    snap("02f_tabs_activate_1.png")
    tab0 = st["tabs"][0]
    checks.append(("hist-independent", len(tab0["hist"]) == 2 and tab0["doc"] == "docs"))
    checks.append(("scroll-per-tab", tab0["scroll"] == scroll_tab0 and scroll_tab0 > 0))
    checks.append(("other-tabs-untouched",
                   [len(t["hist"]) for t in st["tabs"]] == [2, 1, 1]))

    click(st, *unN(*N(ax(TAB_W) + TAB_W - 8, TAB_ABS_Y + 12)))   # 关标签 2
    snap("02g_tabs_after_close.png")
    checks.append(("close", len(st["tabs"]) == 2))

    for name, ok in checks:
        log("G2 %-22s %s" % (name, "OK" if ok else "FAIL"))
    return frames, {"checks": dict(checks),
                    "hist_lens": [len(t["hist"]) for t in st["tabs"]],
                    "tabs": len(st["tabs"]), "active": st["active"]}


def scenario_scroll():
    """G3 视口平移：滚轮一格 = 3 行（sb.c），滚 1 屏 / 滚到底；chrome 必须不变。"""
    st = new_state()
    st["tabs"][0] = new_tab("Long", "http://catos.local/long", "long")
    st["addr"] = "http://catos.local/long"
    frames, bufs = [], {}

    buf, meta = render(st)
    extent = meta["extent"]
    bufs["top"] = buf
    frames.append(save(buf, "03a_scroll_top.png"))

    cx, cy = ax(VP_W // 2), VP_ABS[1] + VP_H // 2
    n = 0
    while st["tabs"][0]["scroll"] < VP_H and n < 40:
        wheel_at(st, meta["tree"], cx, cy, +1)
        n += 1
    buf, meta = render(st)
    bufs["mid"] = buf
    frames.append(save(buf, "03b_scroll_1screen.png"))
    s1 = st["tabs"][0]["scroll"]

    n = 0
    while st["tabs"][0]["scroll"] < extent - VP_H and n < 120:
        wheel_at(st, meta["tree"], cx, cy, +1)
        n += 1
    buf, meta = render(st)
    bufs["bot"] = buf
    frames.append(save(buf, "03c_scroll_bottom.png"))
    s2 = st["tabs"][0]["scroll"]

    # 滚轮落在工具条上必须无效（父链上没有可滚动祖先）
    wheel_at(st, meta["tree"], ax(20), TOOL_ABS_Y + 12, +1)
    ignored = st["tabs"][0]["scroll"] == s2

    def region_diff(a, b, y0, y1):
        return sum(1 for y in range(y0, y1) if a.rows[y] != b.rows[y])

    d_top = region_diff(bufs["top"], bufs["bot"], 0, VP_ABS[1])
    d_bot = region_diff(bufs["top"], bufs["bot"], VP_ABS[1] + VP_H, WIN_H)
    d_vp = region_diff(bufs["top"], bufs["bot"], VP_ABS[1], VP_ABS[1] + VP_H)
    # 滚动条拇指必须移动（视口最右 6px 列内至少一行不同）
    sbx = (VP_ABS[0] + VP_W - SB_THICK) * 3
    d_sb = sum(1 for y in range(VP_ABS[1], VP_ABS[1] + VP_H)
               if bufs["top"].rows[y][sbx:sbx + 3] != bufs["bot"].rows[y][sbx:sbx + 3])

    log("G3 extent=%d scroll: 0 -> %d -> %d" % (extent, s1, s2))
    log("G3 chrome_diff top=%d bottom=%d | viewport_diff=%d | sb_diff=%d | wheel_on_toolbar_ignored=%s"
        % (d_top, d_bot, d_vp, d_sb, ignored))
    return frames, {"extent": extent, "scroll": [0, s1, s2],
                    "chrome_diff": [d_top, d_bot], "viewport_diff": d_vp,
                    "sb_diff": d_sb, "wheel_on_toolbar_ignored": ignored,
                    "chrome_unchanged": d_top == 0 and d_bot == 0}


def scenario_placement():
    """G4 口径回灌：整窗按 (24,40) 落到 1024×768 与 800×600 桌面底图。"""
    st = new_state()
    buf, _ = render(st)
    out = []
    for (w, h, name) in [(1024, 768, "04a_desktop_1024x768.png"),
                         (800, 600, "04b_desktop_800x600.png")]:
        desk = preview.PixBuf(w, h, "101014")
        paste(desk, buf, WIN_X, WIN_Y)
        out.append(save(desk, name))
        ok = (WIN_X + WIN_W <= w) and (WIN_Y + WIN_H <= h)
        log("G4 placement %dx%d: right=%d bottom=%d fits=%s"
            % (w, h, WIN_X + WIN_W, WIN_Y + WIN_H, ok))
    return out, {"fits_1024": WIN_X + WIN_W <= 1024 and WIN_Y + WIN_H <= 768,
                 "fits_800": WIN_X + WIN_W <= 800 and WIN_Y + WIN_H <= 600}



def scenario_v2():
    """G5/G6 阶段 2 对齐：三标签上限、按标签独立滚动、关闭中间页、
    以及"内容动 chrome 不动"的逐行像素核对 + 与 browser.c 常量比对。"""
    st = new_state()
    frames, checks = [], []

    def snap(name):
        buf, meta = render(st)
        frames.append(save(buf, name))
        return buf, meta

    def plus():
        click(st, *unN(*N(ax(len(st["tabs"]) * TAB_W + 12), TAB_ABS_Y + 12)))

    def wheel_content(dz):
        _b, meta = render(st)
        return wheel_at(st, meta["tree"], ax(VP_W // 2), VP_ABS[1] + VP_H // 2, dz)

    # ---- 1. 三个标签：home / long(78 行) / docs(34 行) ----
    st["tabs"][0] = new_tab("Long", "http://catos.local/long", "long")
    st["tabs"][0]["scroll"] = 0
    navigate(st, "http://catos.local/long")
    snap("05a_tabs3_t0_long.png")

    plus()                                        # -> Tab2
    st["tabs"][1]["doc"] = "docs"
    st["tabs"][1]["url"] = "http://catos.local/docs"
    st["tabs"][1]["hist"] = [st["tabs"][1]["url"]]
    st["tabs"][1]["scroll"] = 0
    plus()                                        # -> Tab3
    st["tabs"][2]["doc"] = "about"
    st["tabs"][2]["url"] = "http://catos.local/about"
    st["tabs"][2]["hist"] = [st["tabs"][2]["url"]]
    st["tabs"][2]["scroll"] = 0
    st["active"] = 2
    snap("05b_tabs3_three_open.png")

    n_before = len(st["tabs"])
    plus()                                        # 第 4 个：必须被上限挡住
    checks.append({"id": "G5.max3", "ok": len(st["tabs"]) == n_before == 3,
                   "detail": "tabs=%d (BR_TAB_MAX=3)" % len(st["tabs"])})
    snap("05c_tabs3_plus_blocked.png")

    # ---- 2. 标签滚动互不干扰 ----
    click(st, *unN(*N(ax(0 * TAB_W + 20), TAB_ABS_Y + 12)))   # 激活 Tab1(long)
    _b, m0 = render(st)
    e0 = m0["extent"]                             # 该标签自己的内容高度
    wheel_content(+1)                             # 一格 = 3 行（sb.c 实值）
    for _ in range(11):
        wheel_content(+1)                         # 累计 12 格 ≈ 576px ≈ 1.4 屏
    s_tab0 = st["tabs"][0]["scroll"]
    snap("05d_tabs3_t0_scrolled.png")

    click(st, *unN(*N(ax(1 * TAB_W + 20), TAB_ABS_Y + 12)))   # 切 Tab2(docs)
    s_tab1 = st["tabs"][1]["scroll"]
    snap("05e_tabs3_t1_fresh.png")

    click(st, *unN(*N(ax(0 * TAB_W + 20), TAB_ABS_Y + 12)))   # 切回 Tab1
    s_back = st["tabs"][0]["scroll"]
    snap("05f_tabs3_t0_scroll_kept.png")
    checks.append({"id": "G5.scroll_isolation",
                   "ok": s_tab0 > 0 and s_tab1 == 0 and s_back == s_tab0,
                   "detail": "tab0=%d tab1=%d back=%d extent_tab0=%d"
                             % (s_tab0, s_tab1, s_back, e0)})

    # ---- 3. 关闭中间标签：Tab2 消失、Tab3 左移、激活落点合法 ----
    n_before = len(st["tabs"])
    act_before = st["active"]
    click(st, *unN(*N(ax(1 * TAB_W + TAB_W - 12), TAB_ABS_Y + 12)))  # 点 Tab2 的 'x'
    checks.append({"id": "G5.close_middle",
                   "ok": (len(st["tabs"]) == n_before - 1
                          and 0 <= st["active"] < len(st["tabs"])
                          and st["tabs"][1]["doc"] == "about"),
                   "detail": "tabs=%d->%d active=%d->%d tab[1]=%s"
                             % (n_before, len(st["tabs"]), act_before, st["active"],
                                st["tabs"][1]["doc"])})
    snap("05g_tabs3_after_close.png")

    # ---- 4. chrome 不动：同一状态滚与不滚，视口外的每一行像素必须逐字节相等 ----
    st2 = new_state()
    st2["tabs"][0] = new_tab("Long", "http://catos.local/long", "long")
    navigate(st2, "http://catos.local/long")
    b_top, meta_top = render(st2)
    st2["tabs"][0]["scroll"] = 600
    b_scr, _ = render(st2)
    vp_y0 = VP_ABS[1]
    vp_y1 = VP_ABS[1] + VP_H
    diff_rows = [y for y in range(WIN_H)
                 if not (vp_y0 <= y < vp_y1)
                 and b_top.rows[y] != b_scr.rows[y]]
    moved_rows = [y for y in range(vp_y0, vp_y1)
                  if b_top.rows[y] != b_scr.rows[y]]
    checks.append({"id": "G5.chrome_stable_3tabs",
                   "ok": not diff_rows and len(moved_rows) > 100,
                   "detail": "chrome_diff_rows=%d content_moved_rows=%d extent=%d"
                             % (len(diff_rows), len(moved_rows), meta_top["extent"])})

    # ---- 5. 几何与 browser.c 常量逐项比对（8 的倍数） ----
    geo = {"win": [WIN_W, WIN_H], "vp": [VP_W, VP_H], "tab": [TAB_W, BAND_TABS],
           "tbar_btn": [TBAR_BTN_W, BAND_TOOL], "bands": [BAND_TITLE, BAND_TABS, BAND_TOOL, BAND_STATUS],
           "content_w": VP_W - 2 * PAD,
           "line_w": LINE_W, "card_w": LINE_W - 56}
    want = {"win": [736, 528], "vp": [720, 416], "tab": [112, 24],
            "tbar_btn": [56, 24], "bands": [24, 24, 24, 24], "content_w": 704,
            "line_w": 696, "card_w": 640}
    norm = lambda v: v if isinstance(v, list) else [v]
    bad = [k for k in want if norm(geo.get(k)) != norm(want[k])]
    checks.append({"id": "G6.geometry",
                   "ok": not bad,
                   "detail": "geo=%s mismatch=%s" % (geo, bad or "none")})

    log("G5/G6 v2-align: %d/%d ok" % (sum(c["ok"] for c in checks), len(checks)))
    return frames, {"checks": checks, "geometry": geo}



def _v2state(doc="page", title="Page", url="sample://local/page"):
    st = new_state()
    st["v2body"] = True
    st["tabs"][0] = new_tab(title, url, doc)
    st["tabs"][0]["doclines"] = []
    st["addr"] = url
    st["status_l"] = "Ready"
    st["status_r"] = "2 KB - 12 ms"
    return st


def scenario_v2b():
    """G7 div 栈 / 半径 / PNG / 链接 / 错误页 / 状态行 —— 与 browser.c 逐项对应。"""
    frames, checks = [], []

    def snap(st, name):
        buf, meta = render(st)
        frames.append(save(buf, name))
        return buf, meta

    # ---- 1. div 栈（深度 2）----
    st = _v2state("page")
    buf, meta = snap(st, "06a_div_stack.png")
    cards = nodes_by_size(meta["tree"], w=640, h=72)
    inners = nodes_by_size(meta["tree"], w=600, h=32)
    d_card = depth_of(meta["tree"], cards[0]) if cards else -1
    d_in = depth_of(meta["tree"], inners[0]) if inners else -1
    inset = (inners[0]["rect"]["x"] - cards[0]["rect"]["x"]) if (cards and inners) else -99
    checks.append({"id": "G7.div_stack",
                   "ok": bool(cards and inners and d_in == d_card + 1 and 8 <= inset <= 12),
                   "detail": "card 640x72 d=%d, inner 600x32 d=%d, x-inset=%d"
                             % (d_card, d_in, inset)})

    # ---- 2. 半径 8：以节点元数据为准（paint.c 吃 corner_tl/tr/br/bl 量化档）----
    rad_c = cards[0].get("radius") if cards else None
    rad_i = inners[0].get("radius") if inners else None
    flush = cards[0].get("flush_sides") if cards else None
    c = cards[0]["rect"] if cards else {"x": 0, "y": 0}
    corner = px(buf, c["x"], c["y"])
    center = px(buf, c["x"] + 20, c["y"] + 28)
    checks.append({"id": "G7.radius8",
                   "ok": rad_c == {"tl": 8, "tr": 8, "br": 8, "bl": 8}
                         and rad_i == {"tl": 0, "tr": 0, "br": 0, "bl": 0}
                         and (flush or []) == [],
                   "detail": "card radius=%s flush=%s inner radius=%s | "
                             "paint: corner=%s center=%s（preview app 档描边为直角，"
                             "圆角需真机验）" % (rad_c, flush, rad_i, corner, center)})

    # ---- 3. PNG：BLK_IMAGE 600x338，比例 16:9 ----
    stp = _v2state("png", "PNG", "sample://local/png")
    bufp, metap = snap(stp, "06c_png_block.png")
    imgs = nodes_by_size(metap["tree"], w=600, h=344)   # 338 被 8pt 量化成 344
    ar = 600.0 / 344.0
    checks.append({"id": "G7.png_aspect",
                   "ok": bool(imgs) and abs(ar - 16.0 / 9.0) < 0.10
                         and metap["extent"] >= 380,
                   "detail": "img nodes=%d rect=%s ar=%.3f (16:9=1.778, 8pt 量化 338->344) extent=%d"
                             % (len(imgs), imgs[0]["rect"] if imgs else None, ar,
                                metap["extent"])})

    # ---- 4. 链接：命中 + on_click 语义（proto 用显式 navigate 建模块级 on_click）----
    kids = (inners[0].get("children") or []) if inners else []
    link_nodes = [n for n in kids if n.get("rect", {}).get("h") == 16]
    lk = link_nodes[-1]["rect"] if link_nodes else {"x": 0, "y": 0, "w": 1, "h": 1}
    got = hit(st, lk["x"] + lk["w"] // 2, lk["y"] + lk["h"] // 2)
    hist_before = len(st["tabs"][0]["hist"])
    navigate(st, V2_HREF)                      # = 内核里 link 块的 on_click -> br2_nav
    bufl, _ = snap(st, "06d_link_target.png")
    checks.append({"id": "G7.link_nav",
                   "ok": (got[0] in ("content", "window")
                          and VP_ABS[1] <= lk["y"] < VP_ABS[1] + VP_H)
                         and st["tabs"][0]["url"] == V2_HREF
                         and len(st["tabs"][0]["hist"]) == hist_before + 1
                         and st["tabs"][0]["scroll"] == 0,
                   "detail": "hit@link=%s url=%s hist=%d->%d scroll=%d"
                             % (got, st["tabs"][0]["url"], hist_before,
                                len(st["tabs"][0]["hist"]), st["tabs"][0]["scroll"])})

    # ---- 5. 错误页：https 阻断页与正常页在视口内必须明显不同 ----
    ste = _v2state("err", "Error", "https://catos.local/secret")
    ste["status_l"] = "https not supported"
    ste["status_r"] = "0 KB - 3 ms | err 1"
    bufe, _ = snap(ste, "06e_error_page.png")
    vp_rows = sum(1 for y in range(VP_ABS[1], VP_ABS[1] + VP_H)
                  if buf.rows[y] != bufe.rows[y])
    checks.append({"id": "G7.err_page",
                   "ok": vp_rows > 40 and ste["status_l"].startswith("https"),
                   "detail": "vp_diff_rows=%d status_l=%s" % (vp_rows, ste["status_l"])})

    # ---- 6. 状态行三态：左短语必须随状态变，右段同宽（tabular 口径）----
    variants = [("Ready", "2 KB - 12 ms"),
                ("https not supported", "0 KB - 3 ms | err 1"),
                ("Page load failed", "0 KB - 9 ms | err 2")]
    b0 = None
    diffs = []
    for i, (l, r) in enumerate(variants):
        stv = _v2state("page")
        stv["status_l"], stv["status_r"] = l, r
        bufs, metas = snap(stv, "06f_status_%d.png" % i)
        stnode = nodes_by_size(metas["tree"], w=360, h=16)
        if b0 is None:
            b0 = bufs
        diffs.append(sum(1 for y in range(STATUS_ABS_Y, STATUS_ABS_Y + 24)
                         if bufs.rows[y] != b0.rows[y]))
    checks.append({"id": "G7.status_3states",
                   "ok": all(d > 0 for d in diffs[1:]) and len(diffs) == 3,
                   "detail": "status-band diff rows vs ready: %s" % diffs})

    log("G7 v2-pages: %d/%d ok" % (sum(c["ok"] for c in checks), len(checks)))
    return frames, {"checks": checks}


SCENARIOS = {"events": scenario_events, "tabs": scenario_tabs,
             "scroll": scenario_scroll, "placement": scenario_placement,
             "v2": scenario_v2, "v2b": scenario_v2b}


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--scenario", choices=list(SCENARIOS))
    ap.add_argument("--selftest", action="store_true")
    ap.add_argument("--frame", action="store_true")
    ap.add_argument("--scroll", type=int, default=0)
    args = ap.parse_args(argv)

    if args.frame:
        st = new_state()
        st["tabs"][0] = new_tab("Long", "http://catos.local/long", "long")
        st["tabs"][0]["scroll"] = args.scroll
        buf, meta = render(st)
        print(save(buf, "frame_scroll_%d.png" % args.scroll))
        print("extent=%d sha=%s" % (meta["extent"], sha(buf)[:16]))
        return 0

    names = ([args.scenario] if args.scenario else list(SCENARIOS))
    result = {}
    for n in names:
        frames, extra = SCENARIOS[n]()
        result[n] = {"frames": frames, "extra": extra}

    # 确定性：同一状态渲两次，sha 必须相等
    st = new_state()
    b1, _ = render(st)
    b2, _ = render(st)
    det = sha(b1) == sha(b2)
    log("determinism: %s sha=%s" % (det, sha(b1)[:16]))

    report = {"scenarios": {k: {"frames": [os.path.basename(f) for f in v["frames"]],
                                "extra": v["extra"]} for k, v in result.items()},
              "determinism": det,
              "log": LOG}
    with open(os.path.join(HERE, "proto-report.json"), "w", encoding="utf-8") as f:
        json.dump(report, f, ensure_ascii=False, indent=2)
    print("report -> proto-report.json")
    return 0 if det else 1


if __name__ == "__main__":
    sys.exit(main())
