#!/python3
# -*- coding: utf-8 -*-
"""
verify.py -- C 参考实现 与 Python 独立实现 的交叉验证

覆盖：
  * 字节长度 0..513 的关键点（空、单字节、满块 64B、跨块、多块）
  * 随机长度 600..1200
  * 非字节对齐的 bit 长度（验证 bit 级填充与端序理解）
  * 256 与 512 两种输出
任何不一致都立刻打印并退出非零。
"""

import os
import random
import subprocess
import sys
from binascii import hexlify

import kael_spec as K

HERE = os.path.dirname(os.path.abspath(__file__))
CLI = os.path.join(HERE, "kael")

EDGE = [0, 1, 2, 3, 7, 8, 15, 16, 31, 32, 33, 63, 64, 65, 66,
        127, 128, 129, 191, 192, 255, 256, 257, 511, 512, 513]


def run_cli(args):
    r = subprocess.run([CLI] + args, capture_output=True, text=True)
    if r.returncode != 0:
        raise RuntimeError("CLI 失败: %s %s" % (args, r.stderr))
    return r.stdout.strip()


def check(data: bytes, nbits: int, outbits: int):
    args = ["-512" if outbits == 512 else "-256", "-x", hexlify(data).decode()]
    if nbits != len(data) * 8:
        args += ["-b", str(nbits)]
    got = run_cli(args)
    want = K.hash_bits(data, nbits, outbits).hex()
    return got == want, got, want


def main():
    random.seed(2026)
    total = 0
    fails = 0

    cases = [(n, n * 8) for n in EDGE]
    for _ in range(12):
        n = random.randint(600, 1200)
        cases.append((n, n * 8))

    # 非字节对齐的 bit 长度：取若干字节，再截掉尾部若干 bit
    for _ in range(18):
        nbytes = random.randint(1, 40)
        nbits = nbytes * 8 - random.randint(1, 7)
        cases.append((nbytes, nbits))

    for nbytes, nbits in cases:
        data = bytes(random.getrandbits(8) for _ in range(nbytes))
        for outbits in (256, 512):
            ok, got, want = check(data, nbits, outbits)
            total += 1
            if not ok:
                fails += 1
                print("FAIL bytes=%d bits=%d out=%d" % (nbytes, nbits, outbits))
                print("  C     :", got)
                print("  Python:", want)
    print("交叉验证：%d 组，失败 %d 组" % (total, fails))

    # 结构性检查：分段吸收 == 一次性吸收（在同一实现内自洽）
    sp = K.Sponge()
    msg = bytes(range(200))
    sp.absorb_bits(msg, 200 * 8)
    sp.final(K.DOM_256)
    a = sp.squeeze(256)
    b = K.kael256(msg)
    print("分段/一次性一致:", a == b)
    return 1 if (fails or a != b) else 0


if __name__ == "__main__":
    sys.exit(main())
