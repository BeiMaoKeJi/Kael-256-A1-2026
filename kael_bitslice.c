/* kael_bitslice.c -- Kael-256-A1/2026 的 bitslice 恒定时间实现
 *
 * 与 kael.c 的区别只在"表示方式"，算法完全相同：
 *   128 bit 的 nibble 状态被拆成 4 个位平面，每个位平面 256 bit = 4 个 uint64。
 *   位置索引：位置 p = 64*row + col，对应 s[plane][row] 的第 col 位。
 *
 * 由此得到三个好处：
 *   1) S 盒变成 ANF 纯位运算（无任何数据相关索引）-> 天然恒定时间，无 cache-timing；
 *   2) 256 个 nibble 一次并行处理 -> 比逐 nibble 查表快数倍；
 *   3) ShiftRows 退化为 64 bit 循环移位，MixColumns 退化为位平面的线性组合。
 *
 * 限制：本变体只接受字节对齐输入（bit 级输入请用 kael.c 的接口）。
 */
#include <string.h>
#include <stdint.h>
#include "kael.h"
#include "kael_anf.h"

#define SH0 0
#define SH1 11
#define SH2 27
#define SH3 45

static inline uint64_t rotl64(uint64_t x, int s)
{
    return s ? ((x << s) | (x >> (64 - s))) : x;
}

/* 右循环移位：new[c] = old[(c+s) mod 64]，正是 ShiftRows 需要的方向
 * （左移会让 new[c] = old[c-s]，方向相反，曾在此踩过坑） */
static inline uint64_t rotr64(uint64_t x, int s)
{
    return s ? ((x >> s) | (x << (64 - s))) : x;
}

/* 4 个位平面上、同一行（64 个 nibble）的一次 S 盒求值
 * ANF：输出位 o = CONST[o] ^ XOR(mono) ，mono 由掩码索引的位平面乘积给出 */
static inline void sbox_row(uint64_t p[4])
{
    uint64_t m[16];
    uint64_t o0 = 0, o1 = 0, o2 = 0, o3 = 0;
    int k;

    /* 一次性算出 15 个可能的单项式（1~4 个变量的与） */
    m[1] = p[0]; m[2] = p[1]; m[4] = p[2]; m[8] = p[3];
    m[3] = p[0] & p[1]; m[5] = p[0] & p[2]; m[6] = p[1] & p[2];
    m[9] = p[0] & p[3]; m[10] = p[1] & p[3]; m[12] = p[2] & p[3];
    m[7] = m[3] & p[2]; m[11] = m[3] & p[3];
    m[13] = m[5] & p[3]; m[14] = m[6] & p[3];
    m[15] = m[7] & p[3];

    for (k = 0; k < KAEL_ANF_CNT[0]; k++) o0 ^= m[KAEL_ANF_MONO[0][k]];
    for (k = 0; k < KAEL_ANF_CNT[1]; k++) o1 ^= m[KAEL_ANF_MONO[1][k]];
    for (k = 0; k < KAEL_ANF_CNT[2]; k++) o2 ^= m[KAEL_ANF_MONO[2][k]];
    for (k = 0; k < KAEL_ANF_CNT[3]; k++) o3 ^= m[KAEL_ANF_MONO[3][k]];

    if (KAEL_ANF_CONST[0]) o0 = ~o0;
    if (KAEL_ANF_CONST[1]) o1 = ~o1;
    if (KAEL_ANF_CONST[2]) o2 = ~o2;
    if (KAEL_ANF_CONST[3]) o3 = ~o3;

    p[0] = o0; p[1] = o1; p[2] = o2; p[3] = o3;
}

/* MixColumns：对每一列（= 每个 bit 位置）做 v <- M*v，GF(2^4)
 * 位平面上的闭式：mul2(a) = (a3,a0,a1,a2^a3)，mul6(a) = (a2,a3^a0,a0^a1,a1) */
static inline void mix_columns(uint64_t s[4][4])
{
    uint64_t w2[4][4], w6[4][4], y[4][4];
    int r, q;
    for (r = 0; r < 4; r++) {
        uint64_t a0 = s[0][r], a1 = s[1][r], a2 = s[2][r], a3 = s[3][r];
        w2[r][0] = a3; w2[r][1] = a0; w2[r][2] = a1; w2[r][3] = a2 ^ a3;
        w6[r][0] = a2; w6[r][1] = a3 ^ a0; w6[r][2] = a0 ^ a1; w6[r][3] = a1;
    }
    /* 注意：s/y 的布局是 [plane][row]（与调用方一致），而 w2/w6 是 [row][plane]。
     * 这里必须写成 y[plane][row]，否则 memcpy 会把 4x4 矩阵转置掉（踩过坑）。 */
    for (q = 0; q < 4; q++) {
        y[q][0] = s[q][0] ^ s[q][1] ^ w2[2][q] ^ w6[3][q];
        y[q][1] = w6[0][q] ^ s[q][1] ^ s[q][2] ^ w2[3][q];
        y[q][2] = w2[0][q] ^ w6[1][q] ^ s[q][2] ^ s[q][3];
        y[q][3] = s[q][0] ^ w2[1][q] ^ w6[2][q] ^ s[q][3];
    }
    memcpy(s, y, sizeof(y));
}

static void kbs_permute(uint64_t s[4][4])
{
    int r, q;
    (void)q;
    for (r = 0; r < KAEL_NR24; r++) {
        /* (1) AddRC：行 0、行 2 */
        for (q = 0; q < 4; q++) {
            s[q][0] ^= KAEL_RC_W[r][q][0];
            s[q][2] ^= KAEL_RC_W[r][q][1];
        }
        /* (2) SubNibbles：4 个位平面并行，纯位运算（恒定时间） */
        {
            /* 按行取 4 个平面作为一组送入 sbox_row */
            uint64_t pp[4];
            int row;
            for (row = 0; row < 4; row++) {
                pp[0] = s[0][row]; pp[1] = s[1][row]; pp[2] = s[2][row]; pp[3] = s[3][row];
                sbox_row(pp);
                s[0][row] = pp[0]; s[1][row] = pp[1]; s[2][row] = pp[2]; s[3][row] = pp[3];
            }
        }
        /* (3) ShiftRows：整行循环移位（nibble 数 = bit 位置数） */
        for (q = 0; q < 4; q++) {
            s[q][0] = rotr64(s[q][0], SH0);
            s[q][1] = rotr64(s[q][1], SH1);
            s[q][2] = rotr64(s[q][2], SH2);
            s[q][3] = rotr64(s[q][3], SH3);
        }
        /* (4) MixColumns */
        mix_columns(s);
    }
}

/* ---------------- 吸收 / 挤出（字节对齐） ---------------- */
static void kbs_absorb_block(uint64_t s[4][4], const uint8_t b[64])
{
    int j, q;
    for (j = 0; j < 64; j++) {
        int row = j >> 5, col = 2 * (j & 31);
        uint64_t lo = (uint64_t)(b[j] & 0x0F), hi = (uint64_t)(b[j] >> 4);
        for (q = 0; q < 4; q++) {
            s[q][row] ^= ((lo >> q) & 1ULL) << col;
            s[q][row] ^= ((hi >> q) & 1ULL) << (col + 1);
        }
    }
}

typedef struct {
    uint64_t s[4][4];
    uint8_t  buf[64];
    int      n;          /* 已填字节数 0..63 */
} kbs_ctx;

static void kbs_init(kbs_ctx *c)
{
    memset(c, 0, sizeof(*c));
}

static void kbs_flush(kbs_ctx *c)
{
    kbs_absorb_block(c->s, c->buf);
    kbs_permute(c->s);
    memset(c->buf, 0, sizeof(c->buf));
    c->n = 0;
}

static void kbs_absorb(kbs_ctx *c, const uint8_t *p, size_t len)
{
    while (len--) {
        c->buf[c->n++] = *p++;
        if (c->n == 64) kbs_flush(c);
    }
}

static void kbs_final(kbs_ctx *c, uint8_t domain)
{
    c->buf[c->n++] = domain;          /* 域字节 */
    if (c->n == 64) kbs_flush(c);     /* 恰好填满：尾部 1 落入下一块的 bit511 */
    c->buf[63] ^= 0x80;               /* 末位 1（bit 511）—— 等价于 pad10*1 的 1 */
    kbs_flush(c);
}

static void kbs_squeeze256(const kbs_ctx *c, uint8_t out[32])
{
    int j, q;
    for (j = 0; j < 32; j++) {
        int row = j >> 5, col = 2 * (j & 31);
        uint8_t v = 0;
        for (q = 0; q < 4; q++) {
            v |= (uint8_t)(((c->s[q][row] >> col) & 1) << q);
            v |= (uint8_t)(((c->s[q][row] >> (col + 1)) & 1) << (q + 4));
        }
        out[j] = v;
    }
}

static void kbs_squeeze512(const kbs_ctx *c, uint8_t out[64])
{
    int j, q;
    for (j = 0; j < 64; j++) {
        int row = j >> 5, col = 2 * (j & 31);
        uint8_t v = 0;
        for (q = 0; q < 4; q++) {
            v |= (uint8_t)(((c->s[q][row] >> col) & 1) << q);
            v |= (uint8_t)(((c->s[q][row] >> (col + 1)) & 1) << (q + 4));
        }
        out[j] = v;
    }
}

void kbs_hash256(const uint8_t *m, size_t len, uint8_t out[32])
{
    kbs_ctx c;
    kbs_init(&c);
    kbs_absorb(&c, m, len);
    kbs_final(&c, KAEL_DOM_256);
    kbs_squeeze256(&c, out);
}

void kbs_hash512(const uint8_t *m, size_t len, uint8_t out[64])
{
    kbs_ctx c;
    kbs_init(&c);
    kbs_absorb(&c, m, len);
    kbs_final(&c, KAEL_DOM_512);
    kbs_squeeze512(&c, out);
}
