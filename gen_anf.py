#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gen_anf.py -- 为 bitslice 实现生成两张表：
  1) S 盒的 ANF 单项式列表（每个输出位由哪些单项式异或而成）
  2) 轮常数的位平面展开（每轮 4 个平面 x 2 行的 64 bit 字）

bitslice 的意义：把 256 个 nibble 拆成 4 个位平面，每个位平面 256 bit（4 个字），
于是 S 盒变成纯位运算（ANF 求值），全部 256 个 nibble 一次并行处理，
既消除了查表带来的 cache-timing 泄露，也大幅提速。
"""

import hashlib

NR = 24
MOD = 0x19


def mul(a, b):
    r = 0
    for i in range(4):
        if (b >> i) & 1:
            r ^= a << i
    for i in range(6, 3, -1):
        if (r >> i) & 1:
            r ^= MOD << (i - 4)
    return r & 0xF


def inv(a):
    if a == 0:
        return 0
    return next(x for x in range(1, 16) if mul(a, x) == 1)


def aff(y):
    z = 0
    for i in range(4):
        bit = ((y >> i) & 1) ^ ((y >> ((i + 1) % 4)) & 1) ^ ((y >> ((i + 2) % 4)) & 1)
        z |= bit << i
    return z


SBOX = [aff(inv(x)) ^ 0x6 for x in range(16)]


def anf(f):
    """Möbius 变换求 ANF 系数（mask 0 为常数项）"""
    t = f[:]
    step = 1
    while step < 16:
        for i in range(16):
            if i & step:
                t[i] ^= t[i - step]
        step <<= 1
    return t


def sbox_anf():
    out = []
    for o in range(4):
        cf = anf([(SBOX[x] >> o) & 1 for x in range(16)])
        monos = [m for m in range(1, 16) if cf[m]]
        const = cf[0]
        out.append((const, monos))
        # 自检：ANF 求值必须复原 S 盒
        for x in range(16):
            v = const
            for m in monos:
                prod = 1
                for b in range(4):
                    if (m >> b) & 1:
                        prod &= (x >> b) & 1
                v ^= prod
            assert (v & 1) == ((SBOX[x] >> o) & 1), "ANF 还原失败"
    return out


def rc_nibbles(r):
    b = (hashlib.sha256(("KAEL-A1/2026-RC-%02d-0" % r).encode()).digest()
         + hashlib.sha256(("KAEL-A1/2026-RC-%02d-1" % r).encode()).digest())
    out = []
    for byte in b:
        out.append(byte & 0x0F)
        out.append(byte >> 4)
    return out


def rc_planes(r):
    """返回 [plane][row] 的 64 bit 值：row0 用 nibble 0..63，row2 用 64..127"""
    nib = rc_nibbles(r)
    words = [[0, 0], [0, 0], [0, 0], [0, 0]]   # [plane][0=row0,1=row2]
    for c in range(64):
        for q in range(4):
            words[q][0] |= ((nib[c] >> q) & 1) << c
            words[q][1] |= ((nib[64 + c] >> q) & 1) << c
    return words


def main():
    s = sbox_anf()
    lines = []
    lines.append("/* kael_anf.h -- bitslice 用表（gen_anf.py 生成，请勿手改）")
    lines.append(" * 1) S 盒 ANF：输出位 o = CONST(o) ^ XOR(mono in MONO[o])")
    lines.append(" *    单项式用 4 bit 掩码表示：bit b = 变量 x_b 参与")
    lines.append(" * 2) 轮常数位平面：RC_W[r][plane][row]，row0=行0, row1=行2")
    lines.append(" */")
    lines.append("#ifndef KAEL_ANF_H")
    lines.append("#define KAEL_ANF_H")
    lines.append("#include <stdint.h>")
    lines.append("")
    lines.append("#define KAEL_NR24 24")
    lines.append("")

    # 每个输出位：常数项 + 单项式个数 + 掩码数组（固定最长 11 个）
    for o in range(4):
        const, monos = s[o]
        lines.append("/* 输出位 %d：常数项 %d，%d 个单项式 */" % (o, const, len(monos)))
    lines.append("")
    maxn = max(len(s[o][1]) for o in range(4))
    lines.append("#define KAEL_ANF_MAX %d" % maxn)
    lines.append("static const uint8_t KAEL_ANF_CONST[4] = { %s };"
                 % ", ".join(str(s[o][0]) for o in range(4)))
    lines.append("static const uint8_t KAEL_ANF_CNT[4] = { %s };"
                 % ", ".join(str(len(s[o][1])) for o in range(4)))
    lines.append("static const uint8_t KAEL_ANF_MONO[4][KAEL_ANF_MAX] = {")
    for o in range(4):
        monos = s[o][1] + [0] * (maxn - len(s[o][1]))
        lines.append("    { " + ", ".join("0x%X" % m for m in monos) + " },")
    lines.append("};")
    lines.append("")

    # 轮常数位平面
    lines.append("static const uint64_t KAEL_RC_W[KAEL_NR24][4][2] = {")
    for r in range(NR):
        w = rc_planes(r)
        lines.append("    { /* r=%2d */" % r)
        for q in range(4):
            lines.append("      { 0x%016XULL, 0x%016XULL }," % (w[q][0], w[q][1]))
        lines.append("    },")
    lines.append("};")
    lines.append("")
    lines.append("#endif /* KAEL_ANF_H */")

    text = "\n".join(lines) + "\n"
    with open("kael_anf.h", "w") as f:
        f.write(text)
    print("kael_anf.h 已生成")
    for o in range(4):
        print("  输出位 %d：常数 %d，单项式 %s" % (o, s[o][0], [hex(m) for m in s[o][1]]))


if __name__ == "__main__":
    main()
