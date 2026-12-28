#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
vectors.py -- 生成测试向量表 TESTVECTORS.txt

覆盖：空输入、单字节、短文本、恰好填满一个块(64B)、超过一个块、多块、超长数据、
以及非字节对齐的 3 bit 输入。
超长数据走 C 实现的 -f 接口；短向量同时用 Python 独立实现复算并断言一致。

注意：下面出现的 key/salt 仅为本表使用的**公开测试用**常量，
不是任何真实部署的密钥，也不得照搬为生产密钥。
"""

import os
import subprocess
import sys

import kael_spec as K

HERE = os.path.dirname(os.path.abspath(__file__))
CLI = os.path.join(HERE, "kael")


def c_hex(data: bytes, outbits: int) -> str:
    return subprocess.run([CLI, "-512" if outbits == 512 else "-256",
                           "-x", data.hex()], capture_output=True, text=True,
                          check=True).stdout.strip()


def c_file(path: str, outbits: int, extra=None) -> str:
    args = [CLI, "-512" if outbits == 512 else "-256", "-f", path]
    if extra:
        args += extra
    return subprocess.run(args, capture_output=True, text=True, check=True).stdout.strip()


def main():
    lines = []
    lines.append("Kael-256-A1/2026 测试向量表")
    lines.append("生成脚本：vectors.py    实现：kael(k=256/512) 与 kael_spec.py")
    lines.append("端序：字节内 LSB-first；nibble 低位在前；状态 s[r][c]=nibble(64r+c)")
    lines.append("=" * 78)

    cases = [
        ("空输入", b""),
        ("单字节 0x00", b"\x00"),
        ("单字节 0x61 ('a')", b"a"),
        ("短文本 \"abc\"", b"abc"),
        ("短文本 fox", b"The quick brown fox jumps over the lazy dog"),
        ("恰好一块 64B 全0", bytes(64)),
        ("恰好一块 64B 0x00..0x3f", bytes(range(64))),
        ("一块+1B (65B)", bytes(range(65))),
        ("恰好两块 128B 全0", bytes(128)),
        ("1000B 'A'", b"A" * 1000),
    ]

    for name, data in cases:
        h256 = c_hex(data, 256)
        h512 = c_hex(data, 512)
        assert h256 == K.kael256(data).hex(), "Python 与 C 不一致: " + name
        assert h512 == K.kael512(data).hex(), "Python 与 C 不一致: " + name
        lines.append("")
        lines.append("[%s]  长度 %d 字节 (%d bit)" % (name, len(data), len(data) * 8))
        lines.append("  Kael-256-A1 : " + h256)
        lines.append("  Kael-512-A1 : " + h512)

    # 非字节对齐：3 bit 输入 0b101
    d3 = bytes([0b101])
    h256 = subprocess.run([CLI, "-256", "-x", "05", "-b", "3"],
                          capture_output=True, text=True, check=True).stdout.strip()
    assert h256 == K.hash_bits(d3, 3, 256).hex(), "bit 级输入不一致"
    lines.append("")
    lines.append("[非字节对齐 3 bit (0b101)]  长度 3 bit")
    lines.append("  Kael-256-A1 : " + h256)

    # 超长数据：1 MiB / 10 MiB 递增长度序列
    for mb in (1, 10):
        n = mb * 1024 * 1024
        path = os.path.join(HERE, "_tmp_%dmb.bin" % mb)
        with open(path, "wb") as f:
            chunk = bytes(range(256))
            written = 0
            while written < n:
                f.write(chunk)
                written += 256
        lines.append("")
        lines.append("[超长数据 %d MiB 递增长度序列 00,01,..,ff 循环]" % mb)
        lines.append("  Kael-256-A1 : " + c_file(path, 256))
        lines.append("  Kael-512-A1 : " + c_file(path, 512))
        os.remove(path)

    # 带密钥模式（测试用常量，非真实密钥）
    key = bytes(range(32))
    salt = bytes([0xA5] * 16)
    msg = b"kael keyed test"
    hk = subprocess.run([CLI, "-256", "-k", key.hex(), "-salt", salt.hex(), "-s", msg.decode()],
                        capture_output=True, text=True, check=True).stdout.strip()
    assert hk == K.hash_bits(msg, len(msg) * 8, 256, key=key, salt=salt).hex(), "带密钥模式不一致"
    lines.append("")
    lines.append("[带密钥模式 Kael-256-K，测试用 key/salt，非真实密钥]")
    lines.append("  key  = " + key.hex())
    lines.append("  salt = " + salt.hex())
    lines.append("  msg  = " + msg.decode())
    lines.append("  Kael-256-K : " + hk)

    lines.append("")
    lines.append("=" * 78)
    lines.append("任何实现若不能复现上表，即为实现错误（不是算法差异）。")

    text = "\n".join(lines) + "\n"
    with open(os.path.join(HERE, "TESTVECTORS.txt"), "w") as f:
        f.write(text)
    print(text)
    return 0


if __name__ == "__main__":
    sys.exit(main())
