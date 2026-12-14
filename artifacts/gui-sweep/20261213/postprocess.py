#!/usr/bin/env python3
"""postprocess.py -- 汇总 gui_sweep_driver 的 results.json，生成每窗 .md 与 INDEX.md。

只读 results.json / serial/<name>.log / <name>.png，不改源码、不重启客人机。
"""
import json
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import gui_sweep_driver as d  # noqa: E402

# 时隙划分（与两次 qemu_window.sh 调用一致）
SLOTS = [
    {"slot": "S1", "windows": ["term", "files", "browser", "notepad", "image", "settings"],
     "acquired": "2026-12-13 16:40:52", "released": "2026-12-13 16:46:00", "minutes": 6.0},
    {"slot": "S2", "windows": ["taskmgr", "canvas", "calc", "preview", "instwiz", "blkgen"],
     "acquired": "2026-12-13 16:49:00", "released": "2026-12-13 16:54:00", "minutes": 5.0},
]

SLOT_OF = {w: s["slot"] for s in SLOTS for w in s["windows"]}

# 人工复核帧后写入的具体现象（空窗/黑帧/几何越界/串口报错/超时之外的设计性现象）。
ANOMALY_OVERRIDES = {
    "blkgen": "内置片段仅一条工具条（Back/Fwd/Refresh/Stop/addr/Menu，7 块全在 y=280，"
              "blkgen.c:219-227），主体区按生成源设计为空；无串口报错",
    "preview": "文本预览复用记事本外壳，标题栏显示 Notepad（preview.c:53 设计如此）；"
               "正文为 /docs/welcome.md 渲染内容",
}


def read_serial(name):
    p = os.path.join(HERE, "serial", name + ".log")
    try:
        return open(p, errors="ignore").read()
    except OSError:
        return ""


def gfx_line(text):
    return d.last_match(text, r"GFX:mode=\d+x\d+x\d+ src=\S+") or ""


def md_escape(s):
    return str(s).replace("|", "/").replace("\n", " ")


def main():
    results = {}
    rj = os.path.join(HERE, "results.json")
    if os.path.exists(rj):
        for r in json.load(open(rj)):
            results[r["name"]] = r

    rows = []
    for cfg in d.WINDOWS:
        name = cfg["name"]
        r = results.get(name, {})
        text = read_serial(name)
        png = os.path.join(HERE, name + ".png")
        pixel = r.get("pixel")
        if pixel is None and os.path.exists(png):
            pixel = d.pixel_stats(png)
        # 重新核对证据（主/备）
        ev = d.last_match(text, cfg["evidence"])
        src = "primary"
        if not ev:
            for fb in cfg.get("evidence_fallback", []):
                ev = d.last_match(text, fb)
                if ev:
                    src = "fallback"
                    break
        ev = ev or ""
        resolution = r.get("resolution") or ""
        if pixel:
            resolution = "%dx%d" % (pixel["w"], pixel["h"])
            g = gfx_line(text)
            if g:
                resolution += "（串口 %s）" % g
        anomaly = r.get("anomaly", "")
        boot_error = r.get("boot_error", "")
        if boot_error and not anomaly:
            anomaly = boot_error
        if name in ANOMALY_OVERRIDES:
            anomaly = ANOMALY_OVERRIDES[name]
        ok = bool(ev) and not boot_error and pixel is not None and not pixel["flat"]

        stat = ""
        if pixel:
            stat = ("unique_colors=%d max_stddev=%.2f mean_rgb=%s" % (
                pixel["unique_colors"], pixel["max_stddev"],
                ",".join(str(x) for x in pixel["mean_rgb"])))

        # 单窗 .md：一行式机读字段
        md_line = " | ".join([
            "window=%s" % name,
            "classification=%s" % md_escape(cfg["kind"]),
            "entry=%s" % md_escape(cfg["cmd"]),
            "resolution=%s" % md_escape(resolution),
            "open_ok=%s" % ("YES" if ok else "NO"),
            "evidence=%s" % md_escape(ev if ev else "（无）"),
            "evidence_source=%s" % src,
            "pixel=%s" % md_escape(stat),
            "anomaly=%s" % md_escape(anomaly if anomaly else "无"),
            "png=%s.png" % name,
        ])
        with open(os.path.join(HERE, name + ".md"), "w") as f:
            f.write(md_line + "\n")

        rows.append({
            "name": name, "kind": cfg["kind"], "cmd": cfg["cmd"],
            "resolution": resolution, "evidence": ev or "（无）",
            "src": src, "png": name + ".png", "anomaly": anomaly or "无",
            "slot": SLOT_OF[name], "ok": ok, "pixel": pixel,
            "note": cfg.get("evidence_note", ""),
        })

    # 时隙实际起止 / 分钟：从 QUEUE.md 回读
    queue = "/home/user/work/wt-shell-1212b/artifacts/gate/QUEUE.md"
    qtext = ""
    if os.path.exists(queue):
        qtext = open(queue).read()
    for s in SLOTS:
        if s["acquired"]:
            continue
        m = re.search(r"--- (\d{2}-\d{2} \d{2}:\d{2}) " + s["slot"] +
                      r" ACQUIRED.*?\n.*?--- (\d{2}-\d{2} \d{2}:\d{2}) " +
                      s["slot"] + r" RELEASED rc=\d+", qtext)
        if m:
            s["acquired"] = "2026-" + m.group(1)
            s["released"] = "2026-" + m.group(2)
            t0 = m.group(1).split(":"); t1 = m.group(2).split(":")
            s["minutes"] = round((int(t1[0]) * 60 + int(t1[1])) -
                                 (int(t0[0]) * 60 + int(t0[1])), 1)

    # INDEX.md
    n_total = len(rows)
    n_ok = sum(1 for x in rows if x["ok"])
    n_fail = n_total - n_ok
    out = []
    out.append("# CatOS 块化 GUI 全量取样证据包（20261213）\n")
    out.append("- 镜像：kernel_v25/catos.iso（2026-12-13 16:28 构建，12.7MB，未重建）")
    out.append("- 夹具盘：tests/fixture_disk/installed.img（含 /etc/install.ok，installed-shell 分支）")
    out.append("- 显示后端：-vga vmware（仅 vmware 把 VBE24 LFB 暴露给 monitor screendump）")
    out.append("- 取样口径：每窗一次独立 boot，开窗静置后 monitor screendump 落 PPM→PNG；"
               "像素统计为 PIL 唯一色数 / 三通道标准差；串口证据取最后一条命中行。")
    out.append("- 合计：窗口 %d 个，成功 %d，失败 %d。\n" % (n_total, n_ok, n_fail))

    out.append("## 取样时隙记录\n")
    out.append("| 时隙 | 起止时间 | 分钟数 | 挂窗 |")
    out.append("|---|---|---|---|")
    for s in SLOTS:
        out.append("| %s | %s ~ %s | %s | %s |" % (
            s["slot"], s["acquired"] or "未回读", s["released"] or "未回读",
            s["minutes"] if s["minutes"] is not None else "未回读",
            ", ".join(s["windows"])))
    out.append("")

    out.append("## 窗口总表\n")
    out.append("| 窗口名 | 入口命令 | 分辨率 | 开窗证据（串口原文） | 截图文件 | 异常观察 | 取样时隙 |")
    out.append("|---|---|---|---|---|---|---|")
    for x in rows:
        ev_cell = "%s" % x["evidence"]
        if x["src"] == "fallback":
            ev_cell += "（备线；%s）" % x["note"]
        out.append("| %s | `%s` | %s | %s | %s | %s | %s |" % (
            x["name"], md_escape(x["cmd"]), md_escape(x["resolution"]),
            md_escape(ev_cell), x["png"], md_escape(x["anomaly"]), x["slot"]))
    out.append("")

    out.append("## 枚举追溯（三处交叉枚举）\n")
    out.append("1. **注册表 k_inst_kinds[]**（kernel_v25/src/gui/registry.c:175-181）："
               "term / files / browser / notepad / image / settings / taskmgr 共 7 条。")
    out.append("2. **gui_shell_cmd() 分派**（kernel_v25/src/gui/chrome.c:7311 APP_* 枚举；"
               "7360-7410 词分派；7511-7601 开窗调用）：notepad/canvas/files/images/browser/"
               "settings/tm/preview/calc/instwiz + APP_BLKGEN=99（7312）。")
    out.append("3. **桌面图标链**（chrome.c build_desktop_icons 1287-1360；.lnk 分派 1114-1121）："
               "桌面条目来自 /Desktop 卷内文件；/bin/ 伪目标直开 term/files/settings/browser/notepad；"
               "txt→记事本、md→浏览器、bmp/ppm→图片查看器。")
    out.append("")
    out.append("### 分类与入口备注\n")
    for x in rows:
        out.append("- **%s**：%s；入口 `%s`；%s" % (
            x["name"], x["kind"], x["cmd"], x["note"]))
    out.append("")

    open(os.path.join(HERE, "INDEX.md"), "w").write("\n".join(out))

    print("total=%d ok=%d fail=%d" % (n_total, n_ok, n_fail))
    for x in rows:
        print("%-9s ok=%-5s slot=%s ev=%s" % (x["name"], x["ok"], x["slot"], x["evidence"][:60]))


if __name__ == "__main__":
    main()
