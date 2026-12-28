#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""verify_bs.py -- bitslice 实现 与 参考实现/规范 三方对拍（仅字节对齐输入）"""
import os, random, subprocess, sys
from binascii import hexlify
import kael_spec as K

HERE = os.path.dirname(os.path.abspath(__file__))
REF = os.path.join(HERE, "kael")
BS  = os.path.join(HERE, "kael_bs")

def run(exe, data, outbits):
    r = subprocess.run([exe, "-512" if outbits == 512 else "-256", "-x", hexlify(data).decode()],
                       capture_output=True, text=True)
    if r.returncode: raise RuntimeError(r.stderr)
    return r.stdout.strip()

def main():
    random.seed(2026)
    lengths = [0,1,2,3,7,8,15,16,31,32,33,63,64,65,66,127,128,129,255,256,257,511,512,513,1000,1024]
    lengths += [random.randint(1, 3000) for _ in range(20)]
    fails = 0
    for n in lengths:
        data = bytes(random.getrandbits(8) for _ in range(n))
        for ob in (256, 512):
            a = run(REF, data, ob); b = run(BS, data, ob)
            c = (K.kael512(data) if ob==512 else K.kael256(data)).hex()
            if not (a == b == c):
                fails += 1
                print("FAIL n=%d out=%d\n ref=%s\n bs =%s\n py =%s" % (n, ob, a, b, c))
    print("bitslice 三方对拍：%d 组，失败 %d 组" % (len(lengths)*2, fails))
    return 1 if fails else 0

if __name__ == "__main__":
    sys.exit(main())
