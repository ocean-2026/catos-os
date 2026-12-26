#!/usr/bin/env python3
"""run.py -- cc_conformance host runner (B5/M1a, 2026-12-05).

Host-only conformance harness for the CatOS tiny C compiler (kernel_v25/extapp/cc.c).

Pipeline (no QEMU, no .ce gate, no ISO):
  1. Build one host executable from tests/host_shim.c + cc.c with gcc
     (-DCC_HOST, real filesystem file I/O through the shim).
  2. For every cases/*.c: feed it to the host cc, capture exit code, output
     image size and the first compiler diagnostic.
  3. Verdict (compile-level only):
       PASS  : cc exits 0 and writes a non-empty output image
       FAIL  : cc exits non-zero, or no image / empty image
     Behavior-level assertions (runtime values, memory layout) are NOT
     checked here -- that needs the gate/QEMU environment and is out of
     this round's isolation boundary.
  4. Write results.md with the real per-case PASS/FAIL table.  A large FAIL
     count is the expected baseline; do not beautify it.

Usage:
  python3 tests/cc_conformance/run.py [--keep-tmp]
"""
import argparse
import datetime
import os
import re
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, "..", ".."))
CC_SRC = os.path.join(ROOT, "kernel_v25", "extapp", "cc.c")
SHIM_SRC = os.path.join(ROOT, "tests", "host_shim.c")
EXTAPP_INC = os.path.join(ROOT, "kernel_v25", "extapp")
KERN_INC = os.path.join(ROOT, "kernel_v25", "include")
CASES_DIR = os.path.join(HERE, "cases")
RESULTS_MD = os.path.join(HERE, "results.md")

sys.path.insert(0, HERE)
import gen_cases  # noqa: E402


def parse_header(text):
    meta = {"category": "-", "baseline": "-", "feature": "-", "expect": "-",
            "exit": "-", "diag": "-"}
    for key in meta:
        m = re.search(r"^\s*\*?\s*%s:\s*(.+?)\s*$" % key, text, re.M)
        if m:
            meta[key] = m.group(1).strip()
    return meta


def host_gcc_version():
    try:
        out = subprocess.run(["gcc", "--version"], capture_output=True,
                              text=True, check=True)
        return out.stdout.splitlines()[0].strip()
    except Exception as e:  # noqa: BLE001
        return "(gcc unavailable: %s)" % e


def build_host_cc(bin_dir):
    os.makedirs(bin_dir, exist_ok=True)
    host_bin = os.path.join(bin_dir, "cc_host")
    cmd = [
        "gcc", "-DCC_HOST",
        "-I", EXTAPP_INC, "-I", KERN_INC,
        SHIM_SRC, CC_SRC,
        "-Wl,--allow-multiple-definition",
        "-o", host_bin,
    ]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        sys.stderr.write("FATAL: host cc build failed:\n")
        sys.stderr.write(proc.stderr)
        sys.exit(2)
    return host_bin


def run_case(host_bin, src, tmpdir):
    out = os.path.join(tmpdir, os.path.basename(src)[:-2] + ".ce")
    cmd = [host_bin, src, out]
    proc = subprocess.run(cmd, capture_output=True, text=True, timeout=30)
    diag = ""
    for line in (proc.stdout + proc.stderr).splitlines():
        if line.startswith("cc:"):
            diag = line.strip()
            break
    size = 0
    if os.path.exists(out):
        size = os.path.getsize(out)
    ok = proc.returncode == 0 and size > 0
    return {
        "exit": proc.returncode,
        "size": size,
        "diag": diag,
        "pass": ok,
        "out": out,
    }


def run_ce_sim(ce_path, timeout=25):
    """M1b: execute the compiled .ce on the host CE emulator and return
    (exit_code, diagnostic).  None means the emulator rejected the image."""
    sim = os.path.join(ROOT, "tests", "ce_sim.py")
    try:
        r = subprocess.run([sys.executable, sim, ce_path],
                           capture_output=True, text=True, timeout=timeout)
    except Exception as e:  # noqa: BLE001
        return None, "sim exception: %s" % e
    m = re.search(r"rc=(-?\d+)", r.stdout)
    if r.returncode != 0 or not m:
        tail = (r.stdout + r.stderr).strip().splitlines()
        return None, "sim: " + (tail[-1] if tail else "no output")
    return int(m.group(1)), ""


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep-tmp", action="store_true",
                    help="keep the temporary output directory")
    args = ap.parse_args()

    gen_cases.main()  # make sure cases/ is materialized

    gcc_ver = host_gcc_version()
    bin_dir = os.path.join(HERE, "build")
    host_bin = build_host_cc(bin_dir)

    cases = sorted(f for f in os.listdir(CASES_DIR) if f.endswith(".c"))
    if not cases:
        sys.stderr.write("FATAL: no cases in %s\n" % CASES_DIR)
        sys.exit(2)

    tmpdir = tempfile.mkdtemp(prefix="ccconf_")
    rows = []
    n_pass = n_fail = 0

    for fname in cases:
        src = os.path.join(CASES_DIR, fname)
        with open(src, encoding="utf-8") as f:
            meta = parse_header(f.read())
        res = run_case(host_bin, src, tmpdir)
        # Negative cases carry "* expect: reject": the compiler MUST refuse
        # them, so "rejected" is the pass condition (and compiling them is a
        # language-semantics bug, not a win).
        rt = "-"
        if meta["expect"] == "reject":
            # A clean rejection is exit 1 with a "cc:" diagnostic; a crash
            # (signal / other exit code / no diagnostic) must NOT count.
            # If the header pins a `diag:` substring, the diagnostic must
            # contain that keyword field.
            ok = (not res["pass"]) and res["exit"] == 1 and res["diag"].startswith("cc:")
            if ok and meta["diag"] != "-" and meta["diag"] not in res["diag"]:
                ok = False
            rt = "compile-reject" if ok else ("crash-exit=%s diag=%r" % (res["exit"], res["diag"][:40]))
        else:
            ok = res["pass"]
            if ok and meta["exit"] != "-":
                try:
                    want = int(meta["exit"])
                except ValueError:
                    want = -1
                ce = res["out"]
                rc, sdiag = run_ce_sim(ce)
                ok = (rc == want)
                rt = ("rc=%s expect=%s" % (rc if rc is not None else "ERR", want))
                if sdiag:
                    rt += " " + sdiag[:60]
                if sdiag:
                    res["diag"] = sdiag
        verdict = "PASS" if ok else "FAIL"
        if ok:
            n_pass += 1
        else:
            n_fail += 1
        rows.append({
            "file": fname,
            "category": meta["category"],
            "baseline": meta["baseline"],
            "feature": meta["feature"],
            "verdict": verdict,
            "size": res["size"],
            "rt": rt,
            "diag": res["diag"] or "-",
        })

    now = datetime.datetime.now().strftime("%Y-%m-%d %H:%M:%S")
    lines = []
    lines.append("# cc_conformance 宿主基线结果（B5/M1a）\n")
    lines.append("- 运行时间: %s" % now)
    lines.append("- 宿主 gcc: `%s`" % gcc_ver)
    lines.append("- 编译器源码: `kernel_v25/extapp/cc.c`（宿主 shim 跑，不起 QEMU）")
    lines.append("- 用例总数: **%d**" % len(rows))
    lines.append("- 实际 PASS: **%d**；实际 FAIL: **%d**" % (n_pass, n_fail))
    lines.append("")
    lines.append("> 判定口径：编译级 + M1b 起带 `* exit: N` 的用例经 "
                 "`tests/ce_sim.py`（宿主 CE/x87 模拟器）运行并校验 ce_main 返回值。"
                 "PASS = 编译成功且（有 exit 时）运行返回期望值；reject 用例要求编译拒绝。"
                 "基线 FAIL 数保留为历史对照，不美化。\n")
    lines.append("| # | 用例 | 类别 | 基线 | 实际 | 镜像 B | 运行 | 诊断 |")
    lines.append("|---|------|------|------|------|--------|------|------|")
    for i, r in enumerate(rows, 1):
        diag = r["diag"].replace("|", "\\|")[:80]
        lines.append("| %d | `%s` | %s | %s | **%s** | %d | %s | %s |" % (
            i, r["file"], r["category"], r["baseline"], r["verdict"],
            r["size"], r["rt"], diag))
    lines.append("")

    with open(RESULTS_MD, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))

    print("cases=%d PASS=%d FAIL=%d -> %s" % (len(rows), n_pass, n_fail, RESULTS_MD))
    if not args.keep_tmp:
        import shutil
        shutil.rmtree(tmpdir, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
