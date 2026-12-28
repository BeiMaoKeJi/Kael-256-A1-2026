#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
生成 Kael-256-A1/2026 的轮常数表 kael_rc.h

轮常数来源（nothing-up-my-sleeve）：
    RC[r] = SHA256("KAEL-A1/2026-RC-%02d-0") || SHA256("KAEL-A1/2026-RC-%02d-1")
共 64 字节 = 128 个 nibble，其中：
    nibble(2j)     = byte[j] & 0x0F      (低位在前，与全文档的 LSB-first 约定一致)
    nibble(2j + 1) = byte[j] >> 4
注入位置：
    nibble 0..63   -> 行 0 的各列
    nibble 64..127 -> 行 2 的各列

任何人都可以用本脚本独立复算并比对 kael_rc.h，设计者没有埋后门的自由度。
"""

import hashlib

NR = 24          # 轮数
RC_NIBBLES = 128 # 每轮 128 个 nibble = 512 bit


def rc_bytes(r: int, half: int) -> bytes:
    tag = "KAEL-A1/2026-RC-%02d-%d" % (r, half)
    return hashlib.sha256(tag.encode("ascii")).digest()


def rc_nibbles(r: int):
    b = rc_bytes(r, 0) + rc_bytes(r, 1)
    out = []
    for byte in b:
        out.append(byte & 0x0F)
        out.append((byte >> 4) & 0x0F)
    assert len(out) == RC_NIBBLES
    return out


def main():
    rows = []
    for r in range(NR):
        vals = rc_nibbles(r)
        rows.append("    {   /* 第 %2d 轮 */" % r)
        for i in range(0, RC_NIBBLES, 16):
            tail = "" if i + 16 < RC_NIBBLES else "  "
            rows.append("        " + ", ".join("0x%X" % v for v in vals[i:i + 16]) + tail + ",")
        rows.append("    },")
    body = "\n".join(rows)
    text = """/* kael_rc.h -- Kael-256-A1/2026 轮常数表（由 gen_rc.py 生成，请勿手改）
 *
 * 生成规则见 gen_rc.py 顶部注释：
 *   RC[r] = SHA256("KAEL-A1/2026-RC-<r>-0") || SHA256("KAEL-A1/2026-RC-<r>-1")
 * 每个字节拆成低/高两个 nibble，低位在前（LSB-first），共 128 个 nibble。
 * nibble 0..63 注入行 0，nibble 64..127 注入行 2。
 */
#ifndef KAEL_RC_H
#define KAEL_RC_H

#include <stdint.h>

#define KAEL_NR 24            /* 轮数 */
#define KAEL_RC_NIBBLES 128   /* 每轮常数的 nibble 数 */

static const uint8_t KAEL_RC[KAEL_NR][KAEL_RC_NIBBLES] = {
%s
};

#endif /* KAEL_RC_H */
""" % body
    with open("kael_rc.h", "w") as f:
        f.write(text)
    print("kael_rc.h 已生成：%d 轮 x %d nibble" % (NR, RC_NIBBLES))
    print("首轮前 16 个 nibble：", ["0x%X" % v for v in rc_nibbles(0)[:16]])


if __name__ == "__main__":
    main()
