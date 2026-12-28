#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
kael_spec.py -- Kael-256-A1/2026 的独立 Python 实现（按规范逐条重写，不复用 C 代码）

用途：
  1) 与 C 参考实现交叉验证（任何一处端序/填充/移位理解偏差都会暴露）；
  2) 从代数定义重新推导 S 盒与轮常数，验证 C 里硬编码的表没有被手工改错；
  3) 支持任意 bit 长度输入（C 的 bit 接口同样支持）。

为什么值得独立写一遍：
  C 版本用 xtime/mul6 技巧 + 查表；本版本用"多项式乘法 + 模约化"直接算 GF(2^4)，
  并用求逆公式现场生成 S 盒。两条路径若不产生同一摘要，说明抓到了真问题。
"""

import hashlib

NR = 24                 # 轮数
MOD_POLY = 0x19         # m(x) = x^4 + x^3 + 1
SHIFT = (0, 11, 27, 45) # ShiftRows 偏移（nibble 单位）
M = ((1, 1, 2, 6),
     (6, 1, 1, 2),
     (2, 6, 1, 1),
     (1, 2, 6, 1))

DOM_256, DOM_512, DOM_KEYED = 0x01, 0x02, 0x03


# ---------------------------------------------------------------- GF(2^4)
def gf_mul(a: int, b: int) -> int:
    """GF(2^4) 乘法：先做无进位多项式乘法，再对 m(x) 约化。"""
    r = 0
    for i in range(4):
        if (b >> i) & 1:
            r ^= a << i
    for i in range(6, 3, -1):
        if (r >> i) & 1:
            r ^= MOD_POLY << (i - 4)
    return r & 0xF


def gf_inv(a: int) -> int:
    if a == 0:
        return 0
    for x in range(1, 16):
        if gf_mul(a, x) == 1:
            return x
    raise AssertionError("域构造失败：找不到逆元")


MUL = [[gf_mul(a, b) for b in range(16)] for a in range(16)]
assert all(gf_mul(x, gf_inv(x)) == 1 for x in range(1, 16)), "GF(2^4) 不是域"


# ---------------------------------------------------------- S 盒（按定义生成）
def _affine(y: int) -> int:
    """S(x)_i = y_i ^ y_{i+1} ^ y_{i+2} ^ c_i，y = x^-1，c = 0110b"""
    z = 0
    for i in range(4):
        bit = ((y >> i) & 1) ^ ((y >> ((i + 1) % 4)) & 1) ^ ((y >> ((i + 2) % 4)) & 1)
        z |= bit << i
    return z


SBOX = [_affine(gf_inv(x)) ^ 0x6 for x in range(16)]
SBOX_INV = [SBOX.index(x) for x in range(16)]

# 与文档/C 版本硬编码的表逐项核对
SBOX_DOC = [0x6, 0xB, 0xF, 0x8, 0xA, 0x9, 0x1, 0x4,
            0x0, 0x2, 0xE, 0x3, 0xD, 0x5, 0x7, 0xC]
assert SBOX == SBOX_DOC, "S 盒与文档表不一致"


# ---------------------------------------------------------- 轮常数（哈希生成）
def rc_nibbles(r: int):
    b = (hashlib.sha256(("KAEL-A1/2026-RC-%02d-0" % r).encode()).digest()
         + hashlib.sha256(("KAEL-A1/2026-RC-%02d-1" % r).encode()).digest())
    out = []
    for byte in b:
        out.append(byte & 0x0F)
        out.append(byte >> 4)
    return out


RC = [rc_nibbles(r) for r in range(NR)]


# ---------------------------------------------------------------- 置换
def permute(s):
    """s 为 4 行 x 64 列 nibble 列表；就地执行 24 轮 SPN。"""
    for r in range(NR):
        rc = RC[r]
        # (1) AddRC：行 0、行 2
        for c in range(64):
            s[0][c] ^= rc[c]
            s[2][c] ^= rc[64 + c]
        # (2) SubNibbles
        for i in range(4):
            row = s[i]
            for j in range(64):
                row[j] = SBOX[row[j]]
        # (3) ShiftRows
        t = [[s[i][(j + SHIFT[i]) % 64] for j in range(64)] for i in range(4)]
        # (4) MixColumns（用 16x16 乘法表，等价于逐元素 gf_mul）
        mul = MUL
        for j in range(64):
            v0, v1, v2, v3 = t[0][j], t[1][j], t[2][j], t[3][j]
            s[0][j] = mul[1][v0] ^ mul[1][v1] ^ mul[2][v2] ^ mul[6][v3]
            s[1][j] = mul[6][v0] ^ mul[1][v1] ^ mul[1][v2] ^ mul[2][v3]
            s[2][j] = mul[2][v0] ^ mul[6][v1] ^ mul[1][v2] ^ mul[1][v3]
            s[3][j] = mul[1][v0] ^ mul[2][v1] ^ mul[6][v2] ^ mul[1][v3]


# ---------------------------------------------------------------- 海绵
class Sponge:
    def __init__(self):
        self.s = [[0] * 64 for _ in range(4)]
        self.block = [0] * 512      # 比特缓冲
        self.n = 0

    def _flush(self):
        blk = self.block
        for k in range(128):
            nib = blk[4 * k] | (blk[4 * k + 1] << 1) | (blk[4 * k + 2] << 2) | (blk[4 * k + 3] << 3)
            self.s[k // 64][k % 64] ^= nib
        permute(self.s)
        self.block = [0] * 512
        self.n = 0

    def push_bit(self, b: int):
        self.block[self.n] = b & 1
        self.n += 1
        if self.n == 512:
            self._flush()

    def absorb_bits(self, data: bytes, nbits: int):
        for i in range(nbits):
            self.push_bit((data[i >> 3] >> (i & 7)) & 1)

    def final(self, domain: int):
        for k in range(8):
            self.push_bit((domain >> k) & 1)
        while self.n < 511:
            self.push_bit(0)
        self.push_bit(1)

    def squeeze(self, outbits: int) -> bytes:
        assert outbits in (256, 512)
        n = outbits // 8
        out = bytearray(n)
        for j in range(n):
            row = j // 32
            col = 2 * (j % 32)
            out[j] = self.s[row][col] | (self.s[row][col + 1] << 4)
        return bytes(out)


def hash_bits(data: bytes, nbits: int, outbits: int = 256,
              key: bytes = b"", salt: bytes = b"") -> bytes:
    sp = Sponge()
    dom = DOM_256 if outbits == 256 else DOM_512
    if key:
        dom = DOM_KEYED
        sp.absorb_bits(key, len(key) * 8)
        sp.absorb_bits(salt, len(salt) * 8)
    sp.absorb_bits(data, nbits)
    sp.final(dom)
    return sp.squeeze(outbits)


def kael256(data: bytes) -> bytes:
    return hash_bits(data, len(data) * 8, 256)


def kael512(data: bytes) -> bytes:
    return hash_bits(data, len(data) * 8, 512)


if __name__ == "__main__":
    print("空输入 256:", kael256(b"").hex())
    print("空输入 512:", kael512(b"").hex())
    print("abc     256:", kael256(b"abc").hex())
    print("abc     512:", kael512(b"abc").hex())
