#!/usr/bin/env python3
"""v2.94.1 host-side HTTPS reachability + certificate algorithm probe.

Probes a list of real HTTPS endpoints directly from the host (curl/openssl),
records:
  * HTTP status code + downloaded bytes (curl)
  * presented certificate chain: subject / issuer / public-key type /
    signatureAlgorithm / validity (openssl s_client -showcerts)
  * negotiated cipher suite + server temp key

Evidence is written under --out (default artifacts/review/v2941-https/host-probe):
  raw/<host>.sclient.txt   raw s_client transcript
  summary.json             structured per-host results
  summary.md               human-readable table

Note: this deployment sits behind an outbound TLS-intercepting gateway; the
presented chain is the gateway's own EC P-256 chain anchored to the gateway CA.
The real upstream site's certificate/algorithm is NOT exposed to this host --
that fact is recorded explicitly in the summary rather than assumed away.
"""
import argparse, json, os, re, subprocess, sys, tempfile

HOSTS = [
    "www.baidu.com", "httpbin.org", "cloudflare.com", "bing.com",
    "github.com", "www.qq.com", "example.com",
]

CHAIN_RE = re.compile(
    r"^\s*(?:(\d+)\s+)?(s|i|a|v):(.*)$")
CIPHER_RE = re.compile(r"New, TLSv[\d.]+, Cipher is (\S+)")
TEMPKEY_RE = re.compile(r"Server Temp Key: (.*)")


def run(cmd, timeout=15):
    try:
        p = subprocess.run(cmd, capture_output=True, timeout=timeout)
        return p.returncode, p.stdout.decode("utf-8", "replace"), p.stderr.decode("utf-8", "replace")
    except subprocess.TimeoutExpired:
        return 124, "", "timeout"


def curl_probe(host):
    code, out, err = run(["curl", "-s", "-o", "/dev/null", "-w",
                          "%{http_code} %{size_download}",
                          "--connect-timeout", "6", "--max-time", "12",
                          "https://%s/" % host])
    parts = out.strip().split()
    status = parts[0] if parts else "ERR"
    size = parts[1] if len(parts) > 1 else "0"
    return {"http_status": status, "bytes": size, "curl_rc": code}


def sclient_probe(host):
    rawdir = None
    code, out, err = run(["openssl", "s_client", "-connect", "%s:443" % host,
                          "-servername", host, "-showcerts"], timeout=15)
    chain = []
    cur = None
    cipher = ""
    tempkey = ""
    for line in out.splitlines():
        m = CIPHER_RE.search(line)
        if m:
            cipher = m.group(1)
        m = TEMPKEY_RE.search(line)
        if m:
            tempkey = m.group(1).strip()
        m = CHAIN_RE.match(line)
        if m:
            depth, tag, val = m.group(1), m.group(2), m.group(3).strip()
            if tag == "s":
                cur = {"depth": int(depth), "subject": val}
                chain.append(cur)
            elif cur is not None:
                if tag == "i":
                    cur["issuer"] = val
                elif tag == "a":
                    cur["pkey"] = val
                elif tag == "v":
                    cur["validity"] = val
    return {"chain": chain, "cipher": cipher, "temp_key": tempkey,
            "sclient_ok": code == 0, "raw": out}


def main():
    ap = argparse.ArgumentParser()
    here = os.path.dirname(os.path.abspath(__file__))
    repo = os.path.dirname(here)
    ap.add_argument("--out", default=os.path.join(repo, "artifacts", "review",
                                                   "v2941-https", "host-probe"))
    ap.add_argument("--hosts", nargs="*", default=HOSTS)
    args = ap.parse_args()
    os.makedirs(os.path.join(args.out, "raw"), exist_ok=True)

    results = []
    for host in args.hosts:
        rec = {"host": host}
        rec.update(curl_probe(host))
        sc = sclient_probe(host)
        raw = sc.pop("raw")
        rec["tls"] = sc
        with open(os.path.join(args.out, "raw", host + ".sclient.txt"), "w") as f:
            f.write(raw)
        results.append(rec)
        print("%-16s http=%-4s bytes=%-7s cipher=%s chain=%d" % (
            host, rec["http_status"], rec["bytes"], sc["cipher"], len(sc["chain"])))

    with open(os.path.join(args.out, "summary.json"), "w") as f:
        json.dump(results, f, indent=2, ensure_ascii=False)

    lines = ["# v2.94.1 host HTTPS probe", ""]
    lines.append("| host | http | bytes | cipher | chain depth | leaf pkey / sigAlg |")
    lines.append("|---|---|---|---|---|---|")
    for r in results:
        leaf = r["tls"]["chain"][0] if r["tls"]["chain"] else {}
        lines.append("| %s | %s | %s | %s | %d | %s |" % (
            r["host"], r["http_status"], r["bytes"], r["tls"]["cipher"],
            len(r["tls"]["chain"]), leaf.get("pkey", "-")))
    lines.append("")
    lines.append("> Deployment note: the outbound gateway intercepts TLS and presents "
                 "its own EC P-256 chain; upstream site algorithms are not exposed here.")
    with open(os.path.join(args.out, "summary.md"), "w") as f:
        f.write("\n".join(lines))
    print("evidence ->", args.out)
    return 0


if __name__ == "__main__":
    sys.exit(main())
