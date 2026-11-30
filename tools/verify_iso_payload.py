#!/usr/bin/env python3
"""门禁前置事实：确认 catos.iso 里装的就是当前 kernel_v25/build/kernel.bin（被 boot 的载荷）。

为什么不用时间戳：`ISO mtime >= PE mtime` 只是推理，只重编 PE 不重做 ISO 时依然成立。
事实链是三根箭头，缺一根就会出现"假绿"：
  ① kernel.pe --objcopy--> build/kernel.bin     （gate_all 用 objcopy + cmp 断言）
  ② build/kernel.bin --append--> catos.iso      （本脚本断言：镜像里就是这份 bin 字节）
  ③ catos.iso 内的 bin 段 sha == bin 的 sha      （本脚本的 MATCH）
本脚本负责 ②③：ISO9660 文件连续存放，用载荷中段一段锚点定位起始偏移，取等长切片做 sha256 比对。

用法:
  python3 tools/verify_iso_payload.py <iso> <blob>     # blob = kernel_v25/build/kernel.bin
输出:
  ISO_BLOB_SHA256=<sha>  （从镜像里取出的那份载荷的 sha，gate_all 用它来 stamp 门禁日志）
退出码 0 = 一致；1 = 不一致；2 = 参数/读取错误。
"""
import hashlib
import sys

ANCHOR_LEN = 512


def sha256(b):
    return hashlib.sha256(b).hexdigest()


def main():
    if len(sys.argv) < 3:
        print("usage: verify_iso_pe.py <iso> <pe>")
        return 2
    iso_path, blob_path = sys.argv[1], sys.argv[2]
    try:
        blob = open(blob_path, "rb").read()
        iso = open(iso_path, "rb").read()
    except OSError as e:
        print("ERR read: %s" % e)
        return 2
    if len(blob) < ANCHOR_LEN * 2 or len(iso) < len(blob):
        print("ERR too small: blob=%d iso=%d" % (len(blob), len(iso)))
        return 2

    mid = len(blob) // 2
    anchor = blob[mid:mid + ANCHOR_LEN]
    blob_sha = sha256(blob)
    found = 0
    while True:
        idx = iso.find(anchor, found)
        if idx < 0:
            break
        found = idx + 1
        start = idx - mid
        if start < 0 or start + len(blob) > len(iso):
            continue
        if sha256(iso[start:start + len(blob)]) == blob_sha:
            print("ISO_BLOB_SHA256=%s" % blob_sha)
            print("ISO_BLOB_OFFSET=%d SIZE=%d" % (start, len(blob)))
            print("RESULT=MATCH")
            return 0

    print("ISO_BLOB_SHA256=%s" % blob_sha)
    print("RESULT=MISMATCH  (镜像内未找到与 build/kernel.bin 一致的字节段)")
    return 1


if __name__ == "__main__":
    sys.exit(main())
