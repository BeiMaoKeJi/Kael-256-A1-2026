/* kael.h -- Kael-256-A1/2026 参考实现接口
 *
 * 设计要点（详见 SPEC.md）：
 *   - 海绵结构，状态 1024 bit = 4 行 x 64 列 x 4 bit(nibble)
 *   - rate = 512 bit(行 0、行 1)，capacity = 512 bit(行 2、行 3)
 *   - 置换 Kael-p = 24 轮 SPN：AddRC -> SubNibbles -> ShiftRows -> MixColumns
 *   - 端序固定：字节内 LSB-first，全程不使用大端
 *
 * 安全声明：本实现是学习/研究用参考实现，未经密码学审查，
 * 不得用于保护真实重要数据。详见 SECURITY_REPORT.md。
 */
#ifndef KAEL_H
#define KAEL_H

#include <stddef.h>
#include <stdint.h>

#define KAEL_RATE_BITS      512
#define KAEL_RATE_BYTES     64
#define KAEL_STATE_NIBBLES  256
#define KAEL_256_BYTES      32
#define KAEL_512_BYTES      64

/* 域分离字节：区分不同变体，避免 256 位摘要成为 512 位摘要的前缀 */
#define KAEL_DOM_256   0x01
#define KAEL_DOM_512   0x02
#define KAEL_DOM_KEYED 0x03

typedef struct {
    uint8_t  s[4][64];   /* 状态：4 行 x 64 列，每格一个 nibble(0..15) */
    uint8_t  block[64];  /* 当前未满的 512 bit 消息块缓冲（按位填充） */
    uint32_t nbits;      /* block 中已填的比特数，0..511 */
} kael_ctx;

/* ---- 基础流程 ---- */
void kael_init(kael_ctx *c);
void kael_absorb_bytes(kael_ctx *c, const uint8_t *data, size_t len);
void kael_absorb_bit(kael_ctx *c, unsigned bit);       /* 支持任意 bit 长度输入 */
void kael_final(kael_ctx *c, uint8_t domain);          /* 追加域字节 + pad10*1 + 末次置换 */
void kael_squeeze256(const kael_ctx *c, uint8_t out[KAEL_256_BYTES]);
void kael_squeeze512(const kael_ctx *c, uint8_t out[KAEL_512_BYTES]);

/* ---- 一次性接口 ---- */
void kael_hash256(const uint8_t *msg, size_t len, uint8_t out[KAEL_256_BYTES]);
void kael_hash512(const uint8_t *msg, size_t len, uint8_t out[KAEL_512_BYTES]);

/* ---- 带密钥模式（Kael-256-K，可选，非默认） ---- */
void kael_keyed256_init(kael_ctx *c, const uint8_t *key, size_t keylen,
                        const uint8_t *salt, size_t saltlen);

/* ---- 安全随机源（仅用于密钥/盐，禁止用 rand()） ---- */
int  kael_rand_bytes(uint8_t *buf, size_t len);   /* 成功返回 0 */

/* ---- 轻量自检：不依赖外部向量，仅检查"分段吸收 == 一次性吸收" ---- */
int  kael_selftest(void);

#endif /* KAEL_H */
