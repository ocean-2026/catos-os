"""
core.py -- CatOS 块树规格：加载、归一化、几何与美学判定共享层。

本模块只依赖 Python 3 标准库。规格（JSON / 极简 YAML）是内核 blk_spec 的
离线投影：同一份规格既被 blkpreview.py 渲染，又被 check_spec.py 机器校验，
字段与 CE 声明式通道（槽 72-76）的对应关系见 schema.json。
"""

import json
import os
import re

# ---- 令牌（与 kernel_v25/src/gui/tokens.c DARK/LIGHT 一致，G2 规格 §7.2） ----
TOKENS = {
    "dark": {
        "fg":      "E8E8EC",
        "bg":      "1E1E26",
        "panel":   "2A2A34",
        "bar":     "3A3A48",
        "border":  "555A66",
        "line":    "555A66",
        "accent":  "4C8DFF",
    },
    "light": {
        "fg":      "181820",
        "bg":      "ECECF1",
        "panel":   "DDDDE6",
        "bar":     "C8C8D6",
        "border":  "8A8F9E",
        "line":    "8A8F9E",
        "accent":  "2563D8",
    },
}

KINDS = {
    "root", "column", "row", "stack", "free",
    "text", "rect", "image", "surface", "spacer", "divider", "canvas",
    "button", "input", "term", "taskbar", "radio",
}

LAYERS = {
    "bg": 0, "content": 100, "work": 200, "chrome": 3000,
    "overlay": 4000, "toast": 5000,
}

ANCHORS = {"L": 1, "R": 2, "T": 4, "B": 8, "HCENTER": 16, "VCENTER": 32}
SIDES = ("L", "R", "T", "B")

GRID = 8                      # 主网格 8pt（G2 §4.1）
ALLOWED_PAD = {0, 2, 4, 8, 12, 16, 24}   # 紧凑档 2/4，禁止 3/5/6/7


# ---------------------------------------------------------------------------
# 极简 YAML 子集解析（仅支持本规格用到的：映射 / 列表 / 标量 / 注释）
# ---------------------------------------------------------------------------

def _scalar(v):
    s = v.strip()
    if not s:
        return ""
    if s[0] in "'\"" and s[-1] == s[0]:
        return s[1:-1]
    low = s.lower()
    if low == "null" or low == "~":
        return None
    if low == "true":
        return True
    if low == "false":
        return False
    try:
        return int(s)
    except ValueError:
        pass
    try:
        return float(s)
    except ValueError:
        pass
    return s


def _parse_yaml(text):
    raw = []
    for ln in text.splitlines():
        if not ln.strip() or ln.strip().startswith("#"):
            continue
        raw.append(ln)

    def parse_block(idx, indent):
        if idx >= len(raw):
            return None, idx
        line = raw[idx]
        cur_ind = len(line) - len(line.lstrip(" "))
        if cur_ind < indent:
            return None, idx
        # 列表块
        if line.lstrip().startswith("- "):
            out = []
            while idx < len(raw):
                line = raw[idx]
                ci = len(line) - len(line.lstrip(" "))
                if ci < indent or not line.lstrip().startswith("- "):
                    break
                if ci > indent:
                    raise ValueError("bad YAML indent at: %s" % line)
                rest = line.lstrip()[2:]
                if ":" in rest and not rest.startswith(("'", '"')):
                    k, v = rest.split(":", 1)
                    item = {k.strip(): _scalar(v)} if v.strip() else {}
                    idx += 1
                    sub, idx = parse_block(idx, indent + 2)
                    if isinstance(sub, dict):
                        item.update(sub)
                    out.append(item)
                else:
                    out.append(_scalar(rest))
                    idx += 1
            return out, idx
        # 映射块
        out = {}
        while idx < len(raw):
            line = raw[idx]
            ci = len(line) - len(line.lstrip(" "))
            if ci < indent:
                break
            if ci > indent:
                raise ValueError("bad YAML indent at: %s" % line)
            if line.lstrip().startswith("- "):
                break
            k, v = line.split(":", 1)
            k = k.strip()
            if v.strip():
                out[k] = _scalar(v)
                idx += 1
            else:
                sub, idx = parse_block(idx + 1, indent + 2)
                out[k] = sub if sub is not None else {}
        return out, idx

    tree, _ = parse_block(0, 0)
    return tree


def load_spec(path):
    with open(path, "r", encoding="utf-8") as f:
        text = f.read()
    if path.lower().endswith((".yaml", ".yml")):
        data = _parse_yaml(text)
    else:
        data = json.loads(text)
    return normalize(data, os.path.basename(path))


# ---------------------------------------------------------------------------
# 归一化
# ---------------------------------------------------------------------------

def _as_color(v, token):
    """返回 6 位大写 hex；支持角色名 / #RRGGBB / 0xRRGGBB。"""
    if v is None:
        return None
    if isinstance(v, str):
        s = v.strip().lower()
        if s in token:
            return token[s]
        s = s.lstrip("#")
        if s.startswith("0x"):
            s = s[2:]
        if re.fullmatch(r"[0-9a-f]{6}", s):
            return s.upper()
    raise ValueError("bad color: %r" % v)


def _rect(node):
    r = node.get("rect") or {}
    return (int(r.get("x", 0)), int(r.get("y", 0)),
            int(r.get("w", 0)), int(r.get("h", 0)))


def _pad(node):
    p = node.get("padding") or node.get("pad") or {}
    if isinstance(p, int):
        return (p, p, p, p)
    return (int(p.get("t", 0)), int(p.get("r", 0)),
            int(p.get("b", 0)), int(p.get("l", 0)))


def _sides(v):
    if v is None:
        return set()
    if isinstance(v, str):
        v = [v]
    return {s.upper() for s in v} & set(SIDES)


def normalize(data, source="<memory>"):
    theme = data.get("meta", {}).get("theme", "dark")
    token = TOKENS.get(theme, TOKENS["dark"])
    meta = {
        "title": data.get("meta", {}).get("title", source),
        "theme": theme,
        "source": data.get("meta", {}).get("source", ""),
        "screen": data.get("meta", {}).get("screen", {"w": 800, "h": 600}),
        "token": token,
    }

    def walk(raw, parent_id, seq):
        seq[0] += 1
        nid = raw.get("id", seq[0])
        kind = raw.get("kind", "rect")
        if kind not in KINDS:
            raise ValueError("unknown kind %r at id=%s" % (kind, nid))
        x, y, w, h = _rect(raw)
        pad = _pad(raw)
        lay = raw.get("layout") or {}
        anchor = raw.get("anchor") or []
        if isinstance(anchor, str):
            anchor = [anchor]
        fill = raw.get("fill")
        if fill is None and "role_bg" in raw:
            fill = raw["role_bg"]
        stroke = raw.get("stroke") or {}
        shadow = raw.get("shadow") or {}
        rad = raw.get("radius") or {}
        radio = raw.get("radio") or {}
        node = {
            "id": int(nid),
            "parent": parent_id,
            "kind": kind,
            "rect": (x, y, w, h),
            "req": (int((raw.get("req") or {}).get("w", -1)),
                    int((raw.get("req") or {}).get("h", -1))),
            "pad": pad,
            "gap": int(lay.get("gap", raw.get("gap", 0))),
            "flow": lay.get("flow", raw.get("flow", "column")),
            "align_main": lay.get("align_main", "start"),
            "align_cross": lay.get("align_cross", "start"),
            "anchor": {a.upper() for a in anchor if a.upper() in ANCHORS},
            "overflow": raw.get("overflow", "clip"),
            "layer": raw.get("layer", "content"),
            "z": int(raw.get("z", 0)),
            "visible": bool(raw.get("visible", True)),
            "focusable": bool(raw.get("focusable", False)),
            "inert": bool(raw.get("inert", False)),
            "fill": _as_color(fill, token) if fill is not None else None,
            "stroke_w": int(stroke.get("w", 0)),
            "stroke_sides": _sides(stroke.get("sides")),
            "stroke_color": _as_color(stroke.get("color"), token) if stroke.get("color") else token["border"],
            "radius": (int(rad.get("tl", 0)), int(rad.get("tr", 0)),
                       int(rad.get("br", 0)), int(rad.get("bl", 0))),
            "shadow_mode": shadow.get("mode", "none"),
            "shadow_sides": _sides(shadow.get("sides")),
            "text": raw.get("text"),
            "scale": int(raw.get("font", {}).get("scale", raw.get("scale", 1))),
            "text_color": _as_color(raw.get("font", {}).get("color", raw.get("color")), token)
                          if (raw.get("font") or {}).get("color") or raw.get("color") else token["fg"],
            "bleed": bool(raw.get("bleed", False)),
            # ---- overlay / 任务栏 / 单选 扩展字段（append-only，见 schema.json） ----
            "anchor_to": raw.get("anchor_to", (raw.get("anchor") or {}).get("target") if isinstance(raw.get("anchor"), dict) else None),
            "place": raw.get("place", "auto"),
            "flip": bool(raw.get("flip", True)),
            "clamp": bool(raw.get("clamp", True)),
            "max_w": int(raw["max_w"]) if raw.get("max_w") is not None else None,
            "max_h": int(raw["max_h"]) if raw.get("max_h") is not None else None,
            "show_in_taskbar": bool(raw.get("show_in_taskbar", False)),
            "overflow_mode": raw.get("overflow_mode"),
            "role": raw.get("role"),
            "radio_selected": bool(radio.get("selected", False)),
            "children": [],
        }
        for ch in raw.get("children") or []:
            node["children"].append(walk(ch, node["id"], seq))
        return node

    seq = [0]
    root = walk(data["root"], 0, seq)
    return {"meta": meta, "root": root, "source": source}


# ---------------------------------------------------------------------------
# 几何 / 贴边判定（§14：量化后坐标精确相等，容差 0）
# ---------------------------------------------------------------------------

def content_rect(node):
    x, y, w, h = node["rect"]
    pt, pr, pb, pl = node["pad"]
    return (x + pl, y + pt, x + w - pr, y + h - pb)


def flush_sides(parent, child):
    """返回子块相对父内容区贴边的侧集合（容差 0）。"""
    px0, py0, px1, py1 = content_rect(parent)
    cx, cy, cw, ch = child["rect"]
    out = set()
    if cx == px0:
        out.add("L")
    if cx + cw == px1:
        out.add("R")
    if cy == py0:
        out.add("T")
    if cy + ch == py1:
        out.add("B")
    return out


def corner_sides(corner):
    """角 -> 相邻两侧。tl:(L,T) tr:(R,T) br:(R,B) bl:(L,B)"""
    return {"tl": ("L", "T"), "tr": ("R", "T"),
            "br": ("R", "B"), "bl": ("L", "B")}[corner]


def text_metrics(text, scale):
    """8×16 位图字形度量（规格 §3 / G2 §6）：ASCII 8px，CJK 16px，行高 16。"""
    if not text:
        return 0, 16 * scale
    w = 0
    for ch in text:
        w += 16 * scale if ord(ch) > 0x2E7F else 8 * scale
    return w, 16 * scale


def count_blocks(root):
    n = 1
    for ch in root["children"]:
        n += count_blocks(ch)
    return n


SAFE_MARGIN = 8  # overlay 钳制屏幕安全区外边距（8pt）


def find_node(root, nid):
    if root["id"] == nid:
        return root
    for ch in root["children"]:
        got = find_node(ch, nid)
        if got:
            return got
    return None


def rects_overlap(a, b):
    ax, ay, aw, ah = a["rect"]
    bx, by, bw, bh = b["rect"]
    return ax < bx + bw and bx < ax + aw and ay < by + bh and by < ay + ah


def iter_nodes(root):
    yield root
    for ch in root["children"]:
        yield from iter_nodes(ch)


# ---------------------------------------------------------------------------
# 超椭圆（squircle, n≈5）圆角矩形路径
# ---------------------------------------------------------------------------

def superellipse_point(cx, cy, r, u, n, sx, sy):
    c = abs(__import__("math").cos(u)) ** (2.0 / n)
    s = abs(__import__("math").sin(u)) ** (2.0 / n)
    return cx + sx * r * c, cy + sy * r * s


def rounded_rect_path(x, y, w, h, radii, n=5, samples=10):
    """per-corner 半径 (tl,tr,br,bl)；半径 0 的角退化为方角。

    绘制顺序：顶边左 -> 顶边右 -> TR -> 右边 -> BR -> 底边 -> BL -> 左边 -> TL。
    """
    import math
    tl, tr, br, bl = radii

    def corner(cx, cy, r, sx, sy, u0, u1):
        if r <= 0:
            return [(cx, cy)]
        seg = []
        for i in range(samples + 1):
            u = u0 + (u1 - u0) * i / samples
            seg.append(superellipse_point(cx, cy, r, u, n, sx, sy))
        return seg

    pts = [(x + tl, y)]
    # TR: 顶 -> 右
    pts += corner(x + w - tr, y + tr, tr, 1, -1, math.pi / 2, 0.0)
    # BR: 右 -> 底
    pts += corner(x + w - br, y + h - br, br, 1, 1, 0.0, math.pi / 2)
    # BL: 底 -> 左
    pts += corner(x + bl, y + h - bl, bl, -1, 1, math.pi / 2, 0.0)
    # TL: 左 -> 顶
    pts += corner(x + tl, y + tl, tl, -1, -1, 0.0, math.pi / 2)

    d = "M %.1f %.1f" % (pts[0][0], pts[0][1])
    for px, py in pts[1:]:
        d += " L %.1f %.1f" % (px, py)
    d += " Z"
    return d
