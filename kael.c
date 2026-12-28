/* kael.c -- Kael-256-A1/2026 参考实现（可读性优先，非优化版）
 *
 * 端序约定（全文档唯一）：
 *   消息为字节流，字节内第 0 位为最低位(LSB-first)。
 *   全局比特序号 i = 8*byte_index + bit_index。
 *   nibble k 由比特 4k..4k+3 组成，比特 4k 是 nibble 的第 0 位。
 *   状态格 s[r][c] = nibble(64*r + c)，行优先、列内递增。
 *   rate = 行 0/1（nibble 0..127），capacity = 行 2/3（nibble 128..255）。
 *   该约定使本实现完全不需要依赖主机字节序，也没有任何 memcpy 端序陷阱。
 */
#include <string.h>
#include <stdlib.h>
#include "kael.h"
#include "kael_rc.h"

/* ------------------------------------------------------------------ */
/* 1. GF(2^4) 运算，模多项式 m(x) = x^4 + x^3 + 1  (0x19)              */
/* ------------------------------------------------------------------ */

/* 乘以 2（xtime）：最高位溢出时约化掉 x^4 项 */
static uint8_t xtime(uint8_t a)
{
    return (uint8_t)(((a << 1) ^ ((a >> 3) & 1 ? 0x19 : 0x00)) & 0x0F);
}

/* 乘以 6 = 4 + 2 */
static uint8_t mul6(uint8_t a)
{
    return (uint8_t)(xtime(xtime(a)) ^ xtime(a));
}

/* ------------------------------------------------------------------ */
/* 2. 非线性层：4-bit S 盒                                              */
/*    S(x) = A(x^-1) xor 0x6，A 为 3 项循环仿射：                      */
/*    S(x)_i = y_i ^ y_{i+1} ^ y_{i+2} ^ c_i, y = x^-1, c = 0110b      */
/*    差分均匀性 4（4-bit 置换理论最优），线性度 8，代数次数 3。        */
/* ------------------------------------------------------------------ */
static const uint8_t SBOX[16] = {
    0x6, 0xB, 0xF, 0x8, 0xA, 0x9, 0x1, 0x4,
    0x0, 0x2, 0xE, 0x3, 0xD, 0x5, 0x7, 0xC
};

/* ------------------------------------------------------------------ */
/* 3. 线性层参数                                                        */
/* ------------------------------------------------------------------ */

/* ShiftRows：行 r 左循环移位（单位：nibble / 列） */
static const uint8_t SHIFT[4] = { 0, 11, 27, 45 };

/* MixColumns 矩阵（GF(2^4) 上的循环 MDS 矩阵，分支数 5，已穷举验证）
 *   M = [[1,1,2,6],[6,1,1,2],[2,6,1,1],[1,2,6,1]]
 *   逆矩阵为循环矩阵 (5,B,B,3)，分支数同为 5
 */

/* ------------------------------------------------------------------ */
/* 4. 置换 Kael-p：24 轮                                               */
/* ------------------------------------------------------------------ */
static void kael_permute(uint8_t s[4][64])
{
    uint8_t t[4][64];
    int r, i, j, c;

    for (r = 0; r < KAEL_NR; r++) {
        /* (1) AddRC：轮常数注入行 0 与行 2，打破平移/旋转对称与全零不动点 */
        for (c = 0; c < 64; c++) {
            s[0][c] ^= KAEL_RC[r][c];
            s[2][c] ^= KAEL_RC[r][64 + c];
        }

        /* (2) SubNibbles：唯一非线性源，代数次数 3，两轮后可达 9 */
        for (i = 0; i < 4; i++)
            for (j = 0; j < 64; j++)
                s[i][j] = SBOX[s[i][j]];

        /* (3) ShiftRows：跨列扩散，使单列活跃 nibble 分散到不同列 */
        for (i = 0; i < 4; i++)
            for (j = 0; j < 64; j++)
                t[i][j] = s[i][(j + SHIFT[i]) & 63];

        /* (4) MixColumns：列内 MDS 混合，分支数 5（1 个活跃 -> 至少 4 个活跃） */
        for (j = 0; j < 64; j++) {
            uint8_t v0 = t[0][j], v1 = t[1][j], v2 = t[2][j], v3 = t[3][j];
            s[0][j] = (uint8_t)(v0 ^ v1 ^ xtime(v2) ^ mul6(v3));
            s[1][j] = (uint8_t)(mul6(v0) ^ v1 ^ v2 ^ xtime(v3));
            s[2][j] = (uint8_t)(xtime(v0) ^ mul6(v1) ^ v2 ^ v3);
            s[3][j] = (uint8_t)(v0 ^ xtime(v1) ^ mul6(v2) ^ v3);
        }
    }
}

/* ------------------------------------------------------------------ */
/* 5. 吸收 / 挤出                                                       */
/* ------------------------------------------------------------------ */

/* 把一个完整 512 bit 块 XOR 进 rate 部分（行 0、行 1） */
static void kael_xor_block(kael_ctx *c, const uint8_t b[64])
{
    int j;
    for (j = 0; j < 64; j++) {
        int row = j >> 5;          /* 0..31 -> 行0，32..63 -> 行1 */
        int col = 2 * (j & 31);    /* 每字节拆成两个 nibble */
        c->s[row][col]     ^= (uint8_t)(b[j] & 0x0F);        /* 低 nibble 在前 */
        c->s[row][col + 1] ^= (uint8_t)((b[j] >> 4) & 0x0F);
    }
}

/* 块填满后：吸收 + 置换 + 清空缓冲 */
static void kael_flush(kael_ctx *c)
{
    kael_xor_block(c, c->block);
    memset(c->block, 0, KAEL_RATE_BYTES);
    c->nbits = 0;
    kael_permute(c->s);
}

void kael_init(kael_ctx *c)
{
    memset(c, 0, sizeof(*c));   /* IV = 全零状态；首个块直接 XOR 进去 */
}

void kael_absorb_bit(kael_ctx *c, unsigned bit)
{
    c->block[c->nbits >> 3] |= (uint8_t)((bit & 1u) << (c->nbits & 7u));
    c->nbits++;
    if (c->nbits == KAEL_RATE_BITS)
        kael_flush(c);
}

void kael_absorb_bytes(kael_ctx *c, const uint8_t *data, size_t len)
{
    while (len > 0) {
        /* 快速路径：缓冲为空且剩余足够，整块直接吸收 */
        if (c->nbits == 0 && len >= KAEL_RATE_BYTES) {
            kael_xor_block(c, data);
            kael_permute(c->s);
            data += KAEL_RATE_BYTES;
            len  -= KAEL_RATE_BYTES;
            continue;
        }
        /* 字节对齐时按字节写入，避免逐位开销 */
        if ((c->nbits & 7u) == 0) {
            c->block[c->nbits >> 3] = data[0];
            c->nbits += 8;
            if (c->nbits == KAEL_RATE_BITS)
                kael_flush(c);
            data++;
            len--;
            continue;
        }
        /* 非字节对齐（仅 bit 级输入会出现）：逐位写入 */
        {
            unsigned k;
            for (k = 0; k < 8; k++)
                kael_absorb_bit(c, (unsigned)((data[0] >> k) & 1u));
        }
        data++;
        len--;
    }
}

/* 填充：M || domain(8bit) || 0^z || 1，使总长为 512 的整数倍 */
void kael_final(kael_ctx *c, uint8_t domain)
{
    uint32_t z;

    /* 追加 8 bit 域字节（LSB-first） */
    {
        unsigned k;
        for (k = 0; k < 8; k++)
            kael_absorb_bit(c, (unsigned)((domain >> k) & 1u));
    }
    /* 补零直到缓冲内只剩最后 1 bit 位置 */
    z = (uint32_t)(KAEL_RATE_BITS - 1 - c->nbits);
    c->nbits += z;                 /* 缓冲本来就是 0，直接跳过即可 */
    /* 末尾 1 */
    kael_absorb_bit(c, 1u);
    /* 上面的 absorb_bit 在 nbits==511 时写入后恰好触发 flush */
}

void kael_squeeze256(const kael_ctx *c, uint8_t out[KAEL_256_BYTES])
{
    int j;
    for (j = 0; j < 32; j++)
        out[j] = (uint8_t)(c->s[0][2 * j] | (c->s[0][2 * j + 1] << 4));
}

void kael_squeeze512(const kael_ctx *c, uint8_t out[KAEL_512_BYTES])
{
    int j;
    for (j = 0; j < 64; j++) {
        int row = j >> 5;
        int col = 2 * (j & 31);
        out[j] = (uint8_t)(c->s[row][col] | (c->s[row][col + 1] << 4));
    }
}

/* ------------------------------------------------------------------ */
/* 6. 一次性接口                                                        */
/* ------------------------------------------------------------------ */
void kael_hash256(const uint8_t *msg, size_t len, uint8_t out[KAEL_256_BYTES])
{
    kael_ctx c;
    kael_init(&c);
    kael_absorb_bytes(&c, msg, len);
    kael_final(&c, KAEL_DOM_256);
    kael_squeeze256(&c, out);
}

void kael_hash512(const uint8_t *msg, size_t len, uint8_t out[KAEL_512_BYTES])
{
    kael_ctx c;
    kael_init(&c);
    kael_absorb_bytes(&c, msg, len);
    kael_final(&c, KAEL_DOM_512);
    kael_squeeze512(&c, out);
}

/* ------------------------------------------------------------------ */
/* 7. 带密钥模式：key(>=16B) 先吸收，再 salt，再消息，域字节 0x03       */
/*    这不是 HMAC 的替代品；安全性依赖"带密钥海绵"假设，界约 2^(c/2)。  */
/* ------------------------------------------------------------------ */
void kael_keyed256_init(kael_ctx *c, const uint8_t *key, size_t keylen,
                        const uint8_t *salt, size_t saltlen)
{
    kael_init(c);
    if (key && keylen)
        kael_absorb_bytes(c, key, keylen);
    if (salt && saltlen)
        kael_absorb_bytes(c, salt, saltlen);
}

/* ------------------------------------------------------------------ */
/* 8. 安全随机源：getrandom(2) 优先，退化为 /dev/urandom。             */
/*    绝不使用 rand()/srand()/time() 生成密钥或盐。                     */
/* ------------------------------------------------------------------ */
#if defined(__linux__)
#include <sys/random.h>
#include <errno.h>
#include <stdio.h>
int kael_rand_bytes(uint8_t *buf, size_t len)
{
    size_t got = 0;
    while (got < len) {
        ssize_t r = getrandom(buf + got, len - got, 0);
        if (r < 0) {
            if (errno == EINTR) continue;
            break;                      /* 退化到 /dev/urandom */
        }
        got += (size_t)r;
    }
    if (got == len)
        return 0;
    {
        FILE *f = fopen("/dev/urandom", "rb");
        if (!f) return -1;
        got = fread(buf, 1, len, f);
        fclose(f);
        return (got == len) ? 0 : -1;
    }
}
#else
int kael_rand_bytes(uint8_t *buf, size_t len)
{
    FILE *f = fopen("/dev/urandom", "rb");
    size_t got;
    if (!f) return -1;
    got = fread(buf, 1, len, f);
    fclose(f);
    return (got == len) ? 0 : -1;
}
#endif

/* ------------------------------------------------------------------ */
/* 9. 自检：只验证结构性不变量（分段 == 一次性），不依赖外部向量        */
/* ------------------------------------------------------------------ */
int kael_selftest(void)
{
    uint8_t msg[300], a[32], b[32];
    size_t i;
    kael_ctx c;

    for (i = 0; i < sizeof(msg); i++)
        msg[i] = (uint8_t)(i * 37 + 11);

    kael_hash256(msg, sizeof(msg), a);

    kael_init(&c);
    kael_absorb_bytes(&c, msg, 1);
    kael_absorb_bytes(&c, msg + 1, 63);     /* 恰好一块 */
    kael_absorb_bytes(&c, msg + 64, 0);
    kael_absorb_bytes(&c, msg + 64, 129);
    kael_absorb_bytes(&c, msg + 193, sizeof(msg) - 193);
    kael_final(&c, KAEL_DOM_256);
    kael_squeeze256(&c, b);

    if (memcmp(a, b, 32) != 0)
        return -1;

    /* 再测一次带跨块边界的任意切分 */
    kael_init(&c);
    for (i = 0; i < sizeof(msg); i += 7)
        kael_absorb_bytes(&c, msg + i, (i + 7 <= sizeof(msg)) ? 7 : sizeof(msg) - i);
    kael_final(&c, KAEL_DOM_256);
    kael_squeeze256(&c, b);
    return (memcmp(a, b, 32) == 0) ? 0 : -1;
}
