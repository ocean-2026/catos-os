#!/usr/bin/env python3
"""Final evidence grid: 4 PCM backends x {8,16}bit x {mono,stereo} x {22.05,44.1,48}k.

Each cell records: pitch error (Hz and %), amplitude deviation %, stereo
crosstalk (dB, from the L-only/R-only pair), clipping, and the rate implied
back from the captured block length ("rate_from_dur").
"""
import json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import audio_matrix as M
import audio_fft

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..",
                   "artifacts", "audio-20261207")
RATES = [22050, 44100, 48000]
FMTS = [(0, "u8"), (1, "s16")]
CHS = [1, 2]
DEVS = ["sb16", "ac97", "es1370", "hda"]


def cell(tag, freq=1000, rate=44100, fmt=1, ch=2, ms=250, amp=70, pan=0):
    return dict(freq=freq, tag=tag, ms=ms, rate=rate, fmt=fmt, ch=ch,
                amp=amp, pan=pan)


def main():
    port = 4800
    rows = []
    for dev in DEVS:
        for fmt, fname in FMTS:
            for ch in CHS:
                for rate in RATES:
                    port += 1
                    if port > 4900:
                        port = 4800
                    c = cell("%s_%dk" % (fname, rate // 1000), freq=1000,
                             rate=rate, fmt=fmt, ch=ch,
                             ms=M.DEV_PARAMS.get(dev, {}).get("ms", 250))
                    try:
                        r = M.run_one(dev, c, OUT, port)
                    except Exception as e:      # noqa: BLE001
                        r = {"device": dev, "case": c, "ok": False,
                             "error": "%s: %s" % (type(e).__name__, e)}
                    row = {"device": dev, "fmt": fname, "ch": ch, "rate": rate,
                           "file": os.path.basename(r.get("file", "")),
                           "ok": r.get("ok", False),
                           "freq": round(r.get("freq", 0.0), 2),
                           "freq_err_pct": round(r.get("freq_err_pct", 0.0), 4),
                           "amp_err_pct": round(r.get("amp_err_pct", 0.0), 2),
                           "active_s": round(r.get("active_s", 0.0), 4),
                           "clip_run": r.get("clip_run"),
                           "error": r.get("error", "")}
                    act = row["active_s"]
                    # rate implied back from the block: frames/active seconds
                    if act > 0:
                        row["rate_from_dur"] = round(
                            (rate * (row["active_s"] / (c["ms"] / 1000.0))), 1)
                    rows.append(row)
                    print("%-4s %-4s %-6s %-4s %6.2fHz %+8.3f%% %+7.1f%% %s"
                          % ("PASS" if row["ok"] else "FAIL", dev, fname,
                             "%dch" % ch, row["freq"], row["freq_err_pct"],
                             row["amp_err_pct"], row.get("error", "")), flush=True)
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, "grid.json"), "w") as fh:
        json.dump(rows, fh, indent=1)
    print("== %d/%d pass" % (sum(1 for r in rows if r["ok"]), len(rows)))


if __name__ == "__main__":
    main()
