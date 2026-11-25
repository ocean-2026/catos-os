#!/usr/bin/env python3
"""
blkpreview.py -- CatOS 块树规格 -> 单文件离线 HTML 预览。

用法:
    python3 blkpreview.py specs/settings.json [-o out/settings.html]

约束:
  * 无外链、无浏览器运行时依赖；产物双击可开。
  * 同一份规格既是预览输入，也是内核 blk_spec / CE 槽 72-76 声明描述的投影
    （对应关系见 schema.json），不维护第二套 UI 定义。
  * 连续曲率用超椭圆 path（n≈5）实现，不用普通 border-radius。
"""

import argparse
import html
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import core  # noqa: E402

N = 5.0  # 超椭圆指数（G2 §3.1: n≈5）


def hexc(v):
    return "#" + v if v else None


def effective_radius(node, flush):
    """贴边角强制 0（§14.1）；渲染侧兜底，违规由 check_spec.py 报出。"""
    rad = list(node["radius"])
    for i, corner in enumerate(("tl", "tr", "br", "bl")):
        sides = core.corner_sides(corner)
        if any(s in flush for s in sides):
            rad[i] = 0
    return tuple(rad)


def free_sides(flush):
    return [s for s in core.SIDES if s not in flush]


def render_node(node, parent, depth, svg_parts, dividers, token):
    if not node["visible"]:
        return
    x, y, w, h = node["rect"]

    # ---- radio：16px 外圈描边圆 + 选中态 8px 实心圆（不用 ASCII 占位） ----
    if node["kind"] == "radio":
        cx, cy = x + w / 2, y + h / 2
        svg_parts.append(
            f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="8" fill="none" '
            f'stroke="#{node["stroke_color"]}" stroke-width="1"/>'
        )
        if node["radio_selected"]:
            svg_parts.append(
                f'<circle cx="{cx:.1f}" cy="{cy:.1f}" r="4" fill="#{token["accent"]}"/>'
            )
        return

    flush = core.flush_sides(parent, node) if parent else set()
    if node["bleed"]:
        # full-bleed 例外：贴父外框，不吃父 padding（§14.2）。
        flush = {"L", "R", "T", "B"}
    rad = effective_radius(node, flush)
    sides_free = free_sides(flush)

    # ---- 阴影（贴边侧取消；§14.3） ----
    if node["shadow_mode"] != "none":
        sh_sides = node["shadow_sides"] & set(sides_free)
        if sh_sides:
            color = "19191F" if token is core.TOKENS["dark"] else "B8B8C4"
            svg_parts.append(
                f'<rect x="{x}" y="{y + 1}" width="{w}" height="{h}" rx="0" '
                f'fill="#{color}" filter="url(#shadow-contact)" opacity="0.9"/>'
            )
            if node["shadow_mode"] == "dual":
                svg_parts.append(
                    f'<rect x="{x}" y="{y + 3}" width="{w}" height="{h}" rx="0" '
                    f'fill="#{color}" filter="url(#shadow-drop)" opacity="0.7"/>'
                )

    # ---- 本体：超椭圆 path ----
    d = core.rounded_rect_path(x, y, w, h, rad, n=N)
    fill = hexc(node["fill"]) if node["fill"] else "none"
    svg_parts.append(f'<path d="{d}" fill="{fill}" stroke="none"/>')

    # ---- 描边：只画自由边；共享边合并为 1px 分隔线（§14.3） ----
    if node["stroke_w"] > 0:
        st_color = "#" + node["stroke_color"]
        sw = node["stroke_w"]
        for s in node["stroke_sides"] & set(sides_free):
            if s == "L":
                svg_parts.append(f'<line x1="{x}" y1="{y}" x2="{x}" y2="{y + h}" stroke="{st_color}" stroke-width="{sw}"/>')
            elif s == "R":
                svg_parts.append(f'<line x1="{x + w}" y1="{y}" x2="{x + w}" y2="{y + h}" stroke="{st_color}" stroke-width="{sw}"/>')
            elif s == "T":
                svg_parts.append(f'<line x1="{x}" y1="{y}" x2="{x + w}" y2="{y}" stroke="{st_color}" stroke-width="{sw}"/>')
            elif s == "B":
                svg_parts.append(f'<line x1="{x}" y1="{y + h}" x2="{x + w}" y2="{y + h}" stroke="{st_color}" stroke-width="{sw}"/>')

    # ---- 文本 ----
    if node["text"]:
        tw, th = core.text_metrics(node["text"], node["scale"])
        pt, pr, pb, pl = node["pad"]
        cx0, cy0, cx1, cy1 = (x + pl, y + pt, x + w - pr, y + h - pb)
        if node["align_main"] == "center":
            tx = (cx0 + cx1) / 2
            anchor = "middle"
        elif node["align_main"] == "end":
            tx = cx1
            anchor = "end"
        else:
            tx = cx0
            anchor = "start"
        ty = (cy0 + cy1) / 2 + th * 0.35
        size = 16 * node["scale"]
        svg_parts.append(
            f'<text x="{tx:.1f}" y="{ty:.1f}" font-family="monospace" '
            f'font-size="{size}" fill="#{node["text_color"]}" text-anchor="{anchor}">'
            f'{html.escape(node["text"])}</text>'
        )

    for ch in node["children"]:
        render_node(ch, node, depth + 1, svg_parts, dividers, token)


def sibling_dividers(parent, svg_parts):
    """成组紧贴的兄弟块：共享边只画 1px 分隔线（取较暗描边色）。"""
    kids = [c for c in parent["children"] if c["visible"]]
    border = "#" + parent["meta_token"] if hasattr(parent, "meta_token") else None
    for i, a in enumerate(kids):
        for b in kids[i + 1:]:
            ax, ay, aw, ah = a["rect"]
            bx, by, bw, bh = b["rect"]
            # 左右紧贴
            if ay == by and ah == bh and (ax + aw == bx or bx + bw == ax):
                sx = ax + aw if ax + aw == bx else bx + bw
                svg_parts.append(
                    f'<line x1="{sx}" y1="{ay}" x2="{sx}" y2="{ay + ah}" '
                    f'stroke="#555A66" stroke-width="1"/>'
                )
            # 上下紧贴
            if ax == bx and aw == bw and (ay + ah == by or by + bh == ay):
                sy = ay + ah if ay + ah == by else by + bh
                svg_parts.append(
                    f'<line x1="{ax}" y1="{sy}" x2="{ax + aw}" y2="{sy}" '
                    f'stroke="#555A66" stroke-width="1"/>'
                )


def render_taskbar_collapse(root, svg_parts, token):
    """任务栏溢出预览：collapse -> 折叠成「更多 +N」块；scroll -> 横向滚动提示块。"""
    for tb in core.iter_nodes(root):
        if tb["kind"] != "taskbar":
            continue
        tx, ty, tw, th = tb["rect"]
        kids = [c for c in tb["children"] if c["visible"]]
        cur = tx + 8
        fit, overflow = [], []
        for c in kids:
            cw = c["rect"][2]
            if cur + cw <= tx + tw - 8:
                fit.append(c)
                cur += cw + tb["gap"]
            else:
                overflow.append(c)
        if not overflow:
            continue
        if tb["overflow_mode"] == "collapse":
            bx = tx + tw - 8 - 64
            svg_parts.append(
                f'<rect x="{bx}" y="{ty + 4}" width="64" height="{th - 8}" rx="8" '
                f'fill="#{token["bar"]}" stroke="#{token["border"]}" stroke-width="1"/>'
            )
            svg_parts.append(
                f'<text x="{bx + 32}" y="{ty + th / 2 + 4:.1f}" font-family="monospace" '
                f'font-size="16" fill="#{token["fg"]}" text-anchor="middle">'
                f'更多 +{len(overflow)}</text>'
            )
        elif tb["overflow_mode"] == "scroll":
            svg_parts.append(
                f'<text x="{tx + tw - 16}" y="{ty + th / 2 + 4:.1f}" font-family="monospace" '
                f'font-size="16" fill="#{token["fg"]}" text-anchor="end">→ 滚动</text>'
            )


def tree_outline(root, lines, depth=0):
    x, y, w, h = root["rect"]
    lines.append(
        f'{"&nbsp;&nbsp;" * depth}<b>#{root["id"]}</b> {root["kind"]} '
        f'<span class="dim">({x},{y} {w}×{h})</span>'
        + (f' — {html.escape(root["text"])}' if root["text"] else "")
    )
    for ch in root["children"]:
        tree_outline(ch, lines, depth + 1)


def build_html(spec):
    meta = spec["meta"]
    sw, sh = meta["screen"]["w"], meta["screen"]["h"]
    token = meta["token"]
    svg_parts = []

    # defs: 双层柔和阴影（G2 §5.2），纯内联 SVG 滤镜，无外链。
    defs = """
    <defs>
      <filter id="shadow-contact" x="-20%" y="-20%" width="140%" height="140%">
        <feGaussianBlur stdDeviation="1"/>
      </filter>
      <filter id="shadow-drop" x="-20%" y="-20%" width="140%" height="140%">
        <feGaussianBlur stdDeviation="3"/>
      </filter>
    </defs>"""

    render_node(spec["root"], None, 0, svg_parts, [], token)
    render_taskbar_collapse(spec["root"], svg_parts, token)
    sibling_dividers(spec["root"], svg_parts)

    lines = []
    tree_outline(spec["root"], lines)
    nblocks = core.count_blocks(spec["root"])

    tok_rows = "".join(
        f'<span class="tok"><i style="background:#{v}"></i>{k}</span>'
        for k, v in token.items()
    )

    page = f"""<!doctype html>
<html lang="zh-CN">
<head>
<meta charset="utf-8">
<title>{html.escape(meta['title'])}</title>
<style>
  body {{ margin:0; background:#141419; color:#E8E8EC;
         font-family:-apple-system,"Segoe UI",monospace; }}
  .wrap {{ max-width:1080px; margin:0 auto; padding:24px; }}
  h1 {{ font-size:18px; margin:0 0 4px; }}
  .sub {{ color:#9A9AA6; font-size:12px; margin-bottom:16px; }}
  .frame {{ background:#{token['bg']}; border:1px solid #555A66;
           border-radius:16px; padding:16px; display:inline-block; }}
  svg {{ display:block; background:#{token['bg']}; }}
  .panel {{ display:flex; gap:24px; flex-wrap:wrap; }}
  .tree {{ font-size:12px; line-height:1.7; max-width:380px; }}
  .dim {{ color:#9A9AA6; }}
  .tok {{ display:inline-flex; align-items:center; gap:6px; margin:2px 8px 2px 0;
         font-size:12px; }}
  .tok i {{ width:14px; height:14px; border-radius:4px; display:inline-block; }}
  .meta {{ margin-top:16px; font-size:12px; color:#9A9AA6; }}
</style>
</head>
<body>
<div class="wrap">
  <h1>{html.escape(meta['title'])}</h1>
  <div class="sub">CatOS 块树离线预览 · 规格单一真源 · 块数 {nblocks} · 主题 {meta['theme']}
  {(' · 来源 ' + html.escape(meta['source'])) if meta['source'] else ''}</div>
  <div class="panel">
    <div class="frame">
      <svg viewBox="0 0 {sw} {sh}" width="{sw}" height="{sh}" xmlns="http://www.w3.org/2000/svg">
        {defs}
        {''.join(svg_parts)}
      </svg>
    </div>
    <div class="tree">
      <div class="sub">块树结构（id / kind / rect）</div>
      {''.join(f'<div>{l}</div>' for l in lines)}
      <div class="meta">令牌：{tok_rows}</div>
    </div>
  </div>
</div>
</body>
</html>"""
    return page


def main(argv=None):
    ap = argparse.ArgumentParser(description="CatOS 块树离线 HTML 预览")
    ap.add_argument("spec", help="块树规格 JSON / YAML")
    ap.add_argument("-o", "--out", help="输出 HTML 路径")
    args = ap.parse_args(argv)

    spec = core.load_spec(args.spec)
    page = build_html(spec)

    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w", encoding="utf-8") as f:
            f.write(page)
        print("wrote %s (%d blocks)" % (args.out, core.count_blocks(spec["root"])))
    else:
        sys.stdout.write(page)
    return 0


if __name__ == "__main__":
    sys.exit(main())
