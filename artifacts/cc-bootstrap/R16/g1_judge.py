#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""g1_judge.py -- 判读 G1：[E]/[X] 串口轨迹 + CC2 落盘，一条命令给结论。

规则（与 §18.19 判据表一致）：
  1. 无 E 行                      -> NOT RUN（打点没生效或客人没起壳）
  2. E 行数 > X 行数               -> FAIL(kernel-stall)  卡在 fs，某次调用没返回
  3. 任一 X rc != 0                -> FAIL(rejected)      打印 rc 原值（-3 指针/-13 权限/-1 fs）
  4. 任一 X landed < sz            -> FAIL(short-write)   短写
  5. E 行数 < 期望次数             -> FAIL(guest-stopped) 客人自己不再发（cc 侧）
  6. CC2 头 image_size + 20 != 文件大小 -> FAIL(truncated-image)（前缀镜像）
  7. 其余                          -> PASS(complete)
退出码：0 PASS / 1 FAIL / 2 NOT RUN
"""
import argparse, os, re, struct, sys

E_RE = re.compile(r'^E a2=(?:0x)?([0-9a-fA-F]+)\s+sz=(?:0x)?([0-9a-fA-F]+)\s+m=(?:0x)?([0-9a-fA-F]+)')
X_RE = re.compile(r'^X rc=(?:0x)?([0-9a-fA-F]+)\s+landed=(?:0x)?([0-9a-fA-F]+)\s+t=(?:0x)?([0-9a-fA-F]+)')
IMG_RE = re.compile(r'code (\d+) B, data (\d+) B')
IMAGE_RE = re.compile(r'image (\d+) bytes')


def parse_serial(path):
    E, X = [], []
    if not os.path.exists(path):
        return E, X
    for line in open(path, encoding='utf-8', errors='replace'):
        line = line.strip()
        m = E_RE.match(line)
        if m:
            E.append(tuple(int(g, 16) for g in m.groups())); continue
        m = X_RE.match(line)
        if m:
            X.append(tuple(int(g, 16) for g in m.groups()))
    return E, X


def parse_screen(path):
    code = data = img = None
    if not os.path.exists(path):
        return code, data, img
    txt = open(path, encoding='utf-8', errors='replace').read()
    m = IMG_RE.search(txt)
    if m:
        code, data = int(m.group(1)), int(m.group(2))
    m = IMAGE_RE.search(txt)
    if m:
        img = int(m.group(1))
    return code, data, img


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--serial', required=True)
    ap.add_argument('--cc2', required=True)
    ap.add_argument('--screen', default=None)
    a = ap.parse_args()

    E, X = parse_serial(a.serial)
    code, data, img = parse_screen(a.screen or os.path.join(os.path.dirname(a.serial), 'stage1-screen.txt'))

    print('== G1 judge ==')
    print('E lines=%d  X lines=%d' % (len(E), len(X)))
    if code is not None:
        expect = 1 + (code + 16383) // 16384 + (data + 16383) // 16384 + 1
        print('guest screen: code=%d data=%d image=%s -> expected syscalls=%d'
              % (code, data, img, expect))
    else:
        expect = None
        print('guest screen: (not found; expected-count check skipped)')

    if not E:
        print('RESULT: NOT RUN   (no [E] lines: instrumentation not active or guest never started)')
        return 2

    if len(E) > len(X):
        print('RESULT: FAIL(kernel-stall)   %d call(s) entered SYS_FILE_WRITE but never returned'
              % (len(E) - len(X)))
        return 1

    bad = [(rc, landed, sz) for (_, sz, _), (rc, landed, _) in zip(E, X) if rc != 0]
    if bad:
        rc, landed, sz = bad[0]
        rcs = rc - (1 << 32) if rc >= (1 << 31) else rc
        print('RESULT: FAIL(rejected)   rc=%d on %d of %d calls (first: sz=%d landed=%d)'
              % (rcs, len(bad), len(E), sz, landed))
        return 1

    short = [(landed, sz) for (_, sz, _), (rc, landed, _) in zip(E, X) if landed < sz]
    if short:
        print('RESULT: FAIL(short-write)   %d of %d calls landed fewer bytes (first: %d of %d)'
              % (len(short), len(X), short[0][0], short[0][1]))
        return 1

    if expect is not None and len(E) < expect:
        print('RESULT: FAIL(guest-stopped)   only %d of %d expected writes; guest stopped issuing'
              % (len(E), expect))
        return 1

    # CC2 image height check
    if not os.path.exists(a.cc2):
        print('RESULT: FAIL(no-image)   %s missing' % a.cc2)
        return 1
    raw = open(a.cc2, 'rb').read()
    if len(raw) < 20 or raw[:4] != b'CE01':
        print('RESULT: FAIL(no-image)   %s is not a CE01 image' % a.cc2)
        return 1
    entry, bss, api_off, image_size = struct.unpack('<IIII', raw[4:20])
    ok = (image_size + 20 == len(raw))
    print('cc2: file=%d header.image_size=%d (header+20=%d) -> %s'
          % (len(raw), image_size, image_size + 20, 'complete' if ok else 'TRUNCATED'))
    if not ok:
        print('RESULT: FAIL(truncated-image)   file is a prefix of the declared image')
        return 1

    print('RESULT: PASS(complete)   all %d writes landed fully; CC2 height matches header' % len(X))
    return 0


if __name__ == '__main__':
    sys.exit(main())
