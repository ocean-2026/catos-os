#!/usr/bin/env python3
"""fw_chunk_probe.py -- T-2026-12-05-05 / SYS_FILE_WRITE 分块探针（三态）。

判什么
  `kernel_v25/src/task.c` 的 `SYS_FILE_WRITE` 曾用 `sizeof(wbuf)`（指针=4）当
  块长，16 KiB 一次写被拆成 4096 次 4 B 追加（每次一顿 FAT 读改写 + FLUSH）。
  本探针让客人**一次** `api->file_write()` 写 16 KiB，然后核四件事：

    1. staged_disk 回读：size == 16384，md5 == 宿主按同款公式算出的值；
    2. 写耗时 < 阈值（默认 2000 ms，**只许调低、不许调高**）；
       耗时由**客人自己**用 `hw_num(HW_UPTIME_MS)` 前后相减得出（10 ms 粒度），
       宿主侧墙钟只作参考——宿主每读一次屏要发一次 monitor `xp` dump，
       分辨率约 2 s，拿来判 2000 ms 阈值等于自欺；
    3. 写后 `fsck` 摘要 lost / cross / bad / loop 全 0；
    4. 可选：客人回报 `calls=` 必须 == 4（`--require-calls`）。

三态
  PASS    : 四项全过，且回读确实走 `boot.staged_disk`。
  FAIL    : 已判定且有不达标项（rc!=0、超时、size/md5 不符、fsck 非 0、calls!=4）。
  BLOCKED : 判不了（无 prompt、应用不在 ISO、fsck 摘要缺失、客人为没报 ms=、
            staged_disk 不可用、阈值被要求放宽）。**BLOCKED 不是 PASS**，退出码 2。

前置：客人侧一次性写 16 KiB 的应用（工程里尚无，需构建进 ISO 的 /BIN/）
  /BIN/FWPROBE.CE <path> <size>      参考实现（约 26 行，建议 extapp/fwprobe.c）：

      #include "ce_app.h"
      #define HW_UPTIME_MS 13        /* include/hw.h 枚举值；用前按该文件核对 */
      static unsigned char buf[16384];
      int ce_main(int argc, char **argv) {
          const char *p = argc > 1 ? argv[1] : "/TMP/BIG.TXT";
          unsigned n = argc > 2 ? (unsigned)CE_API()->atoi(argv[2]) : 16384u;
          if (n > sizeof(buf)) n = sizeof(buf);
          for (unsigned i = 0; i < n; i++)
              buf[i] = (unsigned char)((i * 37u + (i >> 6)) & 0xFFu);
          int a = CE_API()->hw_num(HW_UPTIME_MS);
          int r = CE_API()->file_write(p, (const char *)buf, (int)n, 0);
          int b = CE_API()->hw_num(HW_UPTIME_MS);
          CE_API()->write("FWPROBE rc="); CE_API()->print_int(r);
          CE_API()->write(" size=");      CE_API()->print_int((int)n);
          CE_API()->write(" ms=");        CE_API()->print_int(b - a);
          CE_API()->write(" done\n");
          return r == 0 ? 0 : 1;
      }

  `HW_UPTIME_MS` 在 `include/hw.h` 是枚举（`HW_CPU_MHZ=1` 起顺序排），当前算得
  13；`src/hw.c:270` 实现为 `timer_ticks * 10`，**10 ms 粒度**——对 2000 ms 阈值
  足够（缺陷态是秒级），但别指望用它测几十毫秒以内。`calls=` 需要内核侧
  `fw_calls` 计数（P2 才加）；应用没有就别打，探针不会替它猜。

用法
  python3 tests/fw_chunk_probe.py --iso kernel_v25/catos.iso \
      --out artifacts/nightshift/t04-03/fwprobe [--port 4651] \
      [--app /BIN/FWPROBE.CE] [--target /TMP/BIG.TXT] [--wall-ms 2000] \
      [--require-calls] [--deadline 60] [--keep-stage]

不提交 guest 产物；stage 目录由 tempfile + 退出时清理。
"""

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
import tempfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(REPO, "kernel_v25", "build"))

import qemu_driver  # noqa: E402
import cc_bootstrap_driver as drv  # noqa: E402

# ---- 阈值：写死，只许调低 ------------------------------------------------
WALL_MS_MAX = 2000
SIZE_EXPECT = 16384
CALLS_EXPECT = 4            # 16384 / E3_FW_CHUNK(4096)
FSCK_KEYS = ("lost", "cross", "bad", "loop")

MARK = "FWPROBE"
RC_RE = re.compile(r"rc=(-?\d+)")
SIZE_RE = re.compile(r"size=(\d+)")
MS_RE = re.compile(r"ms=(\d+)")
CALLS_RE = re.compile(r"calls=(\d+)")
FSCK_RE = re.compile(r"lost=(\d+)\s+cross=(\d+)\s+bad=(\d+)\s+loop=(\d+)")
MISSING_HINTS = ("not found", "no such file", "unknown command",
                 "No such", "cannot open")


def pattern_bytes(n):
    """与客人 fwprobe.c 逐字节一致的 16 KiB 内容。"""
    return bytes(((i * 37 + (i >> 6)) & 0xFF) for i in range(n))


def screen(s):
    try:
        return qemu_driver.screen_text(s)
    except Exception:                                   # noqa: BLE001
        return ""


def run_collect(s, line, expect_re, deadline):
    """发一条命令，轮询屏幕直到 expect_re 命中 / 出现应用缺失提示 / 超时。

    返回 (屏幕文本, 宿主墙钟秒, 是否命中)。宿主墙钟分辨率约 2 s（每次读屏
    一次 monitor xp dump），**不参与判定**。
    """
    qemu_driver.type_text(s, line, 0.02)
    t0 = time.time()
    qemu_driver.sendkey(s, "ret", 0.0)
    text = ""
    while time.time() - t0 < deadline:
        text = screen(s)
        if expect_re.search(text):
            return text, time.time() - t0, True
        if any(h in text for h in MISSING_HINTS):
            return text, time.time() - t0, False
        time.sleep(0.5)
    return text, time.time() - t0, False


def finish(res, out):
    with open(os.path.join(out, "result.json"), "w", encoding="utf-8") as fh:
        json.dump(res, fh, ensure_ascii=False, indent=2, sort_keys=True)
    with open(os.path.join(out, "verdict.txt"), "w", encoding="utf-8") as fh:
        fh.write("%s %s\n" % (res["state"], res.get("probe", "")))
        for r in res["reasons"]:
            fh.write("  %s\n" % r)
    print("%s: %s" % (res["state"], "; ".join(res["reasons"])))
    print("result: %s" % os.path.join(out, "result.json"))
    return 0 if res["state"] == "PASS" else (
        1 if res["state"] == "FAIL" else 2)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--iso", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--port", type=int, default=4651)
    ap.add_argument("--app", default="/BIN/FWPROBE.CE")
    ap.add_argument("--target", default="/TMP/BIG.TXT")
    ap.add_argument("--size", type=int, default=SIZE_EXPECT)
    ap.add_argument("--wall-ms", type=int, default=WALL_MS_MAX)
    ap.add_argument("--require-calls", action="store_true")
    ap.add_argument("--deadline", type=float, default=60.0)
    ap.add_argument("--keep-stage", action="store_true")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    res = {"probe": "fw_chunk", "state": "BLOCKED", "reasons": [],
           "checks": {},
           "thresholds": {"wall_ms_max": WALL_MS_MAX, "size": SIZE_EXPECT,
                          "calls": CALLS_EXPECT}}

    def blocked(why):
        res["state"] = "BLOCKED"
        res["reasons"].append(why)
        return finish(res, args.out)

    # 0) 阈值守卫：放宽即拒
    if args.wall_ms > WALL_MS_MAX:
        res["thresholds"]["wall_ms_requested"] = args.wall_ms
        return blocked(
            "refusing to relax threshold: --wall-ms %d > hard cap %d "
            "(thresholds may only be lowered, never raised)"
            % (args.wall_ms, WALL_MS_MAX))
    if args.size != SIZE_EXPECT:
        return blocked("--size %d != %d: the probe is defined as ONE 16 KiB "
                       "write; changing the size changes what is proven"
                       % (args.size, SIZE_EXPECT))
    res["thresholds"]["wall_ms_used"] = args.wall_ms

    qemu = qemu_driver.find_qemu()
    if not qemu:
        return blocked("qemu-system-i386 not found")
    if not os.path.isfile(args.iso):
        return blocked("iso missing: %s" % args.iso)

    stage = tempfile.mkdtemp(prefix="catos_fwprobe_stage_")
    disk = os.path.join(stage, "disk.img")
    try:
        drv.prep_disk(disk, os.path.abspath(__file__))  # 当前实现不读 src 参数
    except Exception as e:                              # noqa: BLE001
        shutil.rmtree(stage, ignore_errors=True)
        return blocked("prep_disk failed: %r" % e)
    res["stage"] = stage

    proc = sock = None
    try:
        proc, sock = qemu_driver.boot(
            qemu, args.iso, args.port, disk=disk,
            serial=os.path.join(args.out, "serial.log"))
        qemu_driver.force_text(sock)
        if not qemu_driver.wait_for_prompt(sock, 90):
            return blocked("no shell prompt within 90 s (guest not ready)")
        qemu_driver.clear_screen(sock)

        # 1) 客人一次写 16 KiB
        line = "%s %s %d" % (args.app, args.target, args.size)
        text, host_s, ok = run_collect(sock, line, re.compile(MARK),
                                       args.deadline)
        res["guest_line"] = line
        res["guest_screen_tail"] = text[-300:]
        res["checks"]["host_wall_ms"] = int(host_s * 1000)
        res["checks"]["host_wall_note"] = (
            "informational only: screen polling resolution ~2 s")
        res["checks"]["marker_seen"] = ok
        if not ok:
            if any(h in text for h in MISSING_HINTS):
                return blocked("guest app not runnable (%s missing from ISO?) "
                               "screen=%r" % (args.app, text[-160:]))
            return blocked("no %s marker within %.0f s and no app error text; "
                           "cannot distinguish 'missing' from 'hung' screen=%r"
                           % (MARK, args.deadline, text[-160:]))

        m_rc, m_sz, m_ms, m_calls = (RC_RE.search(text), SIZE_RE.search(text),
                                     MS_RE.search(text), CALLS_RE.search(text))
        res["checks"]["rc"] = int(m_rc.group(1)) if m_rc else None
        res["checks"]["guest_size"] = int(m_sz.group(1)) if m_sz else None
        res["checks"]["guest_ms"] = int(m_ms.group(1)) if m_ms else None
        res["checks"]["calls"] = int(m_calls.group(1)) if m_calls else None

        # 2) 写后 fsck（只读全卷扫描）
        ftext, f_host_s, fok = run_collect(sock, "fsck", FSCK_RE, args.deadline)
        fm = FSCK_RE.search(ftext)
        res["checks"]["fsck_host_s"] = round(f_host_s, 1)
        if not fm:
            res["checks"]["fsck_screen_tail"] = ftext[-200:]
            return blocked("fsck summary 'lost= cross= bad= loop=' not seen; "
                           "cleanliness cannot be judged")
        res["checks"]["fsck"] = dict(zip(FSCK_KEYS,
                                         (int(x) for x in fm.groups())))

        # 3) staged_disk 回读（唯一合法路径；R13 的假红就是读错副本）
        staged = getattr(qemu_driver.boot, "staged_disk", None)
        res["checks"]["readback_disk"] = staged
        if not staged or not os.path.isfile(staged):
            return blocked("boot.staged_disk unavailable; refusing to read the "
                           "seed copy (that is the R13 false-red trap)")
        rb = drv.read_back(staged, os.path.basename(args.target).upper())
        if rb is None:
            res["checks"]["readback"] = None
            res["checks"]["size_ok"] = False
            res["checks"]["md5_ok"] = False
        else:
            data, size, md5 = rb
            exp_md5 = hashlib.md5(pattern_bytes(args.size)).hexdigest()
            res["checks"]["readback"] = {"size": size, "md5": md5,
                                         "md5_expect": exp_md5}
            res["checks"]["size_ok"] = (size == args.size)
            res["checks"]["md5_ok"] = (md5 == exp_md5)
    finally:
        if proc is not None:
            qemu_driver.kill_qemu(proc)
        if not args.keep_stage:
            shutil.rmtree(stage, ignore_errors=True)

    # 4) 判定
    c = res["checks"]
    if c.get("guest_ms") is None:
        return blocked("guest reported no ms= (timing cannot be judged; the "
                       "host-side wall clock is too coarse at ~2 s)")
    fails = []
    # P2 口径：成功时内核返回实际落盘字节数，旧内核返回 0 —— 两种都算成功，
    # 只有 rc==size 才证明"一次调用整段落盘"（P2 生效的直接证据）。
    _rc = c.get("rc")
    if _rc not in (0, args.size):
        fails.append("rc=%r (expect 0 legacy or %d landed-bytes)" % (_rc, args.size))
    print("rc=%r  rc==size? %s" % (_rc, "YES (P2 landed-bytes)" if _rc == args.size else "no (legacy 0)"))
    if c.get("guest_size") != args.size:
        fails.append("guest size=%r (expect %d)"
                     % (c.get("guest_size"), args.size))
    rb = c.get("readback") or {}
    if not c.get("size_ok"):
        fails.append("readback size=%r (expect %d)"
                     % (rb.get("size"), args.size))
    if not c.get("md5_ok"):
        fails.append("readback md5=%r (expect %r)"
                     % (rb.get("md5"), rb.get("md5_expect")))
    if c["guest_ms"] >= args.wall_ms:
        fails.append("guest write %d ms >= %d ms"
                     % (c["guest_ms"], args.wall_ms))
    fs = c.get("fsck") or {}
    bad = [k for k in FSCK_KEYS if fs.get(k, 1) != 0]
    if bad:
        fails.append("fsck not clean: %s" % {k: fs.get(k) for k in bad})
    if args.require_calls:
        if c.get("calls") is None:
            return blocked("--require-calls given but guest reported no calls= "
                           "(needs the P2 fw_calls counter)")
        if c["calls"] != CALLS_EXPECT:
            fails.append("calls=%d != %d (4-byte chunking still present?)"
                         % (c["calls"], CALLS_EXPECT))

    if fails:
        res["state"] = "FAIL"
        res["reasons"].extend(fails)
    else:
        res["state"] = "PASS"
        res["reasons"].append(
            "16 KiB one-shot write: size/md5 match, guest %d ms, fsck clean%s"
            % (c["guest_ms"],
               ", calls=%d" % c["calls"] if c.get("calls") else ""))
    return finish(res, args.out)


if __name__ == "__main__":
    sys.exit(main())
