/* kael_bitslice.h -- bitslice 恒定时间实现的接口（算法与 kael.c 完全相同） */
#ifndef KAEL_BITSLICE_H
#define KAEL_BITSLICE_H
#include <stddef.h>
#include <stdint.h>
void kbs_hash256(const uint8_t *msg, size_t len, uint8_t out[32]);
void kbs_hash512(const uint8_t *msg, size_t len, uint8_t out[64]);
#endif
