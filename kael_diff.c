/* kael_diff.c -- 基础差分测试 + 碰撞冒烟测试
 *
 * 重要：这些测试只能发现"明显缺陷"（例如某处扩散失效、输出某位恒定、
 * 存在平凡差分/平凡碰撞），完全不能证明算法安全。
 *
 * 差分部分：
 *   对每个输入比特位置 p，随机取 T 条消息 M，比较 H(M) 与 H(M ^ 2^p)，
 *   统计输出汉明重量。理想值 = 输出位数/2；若出现系统性偏小，说明差分传播不良。
 *
 * 碰撞部分：
 *   (1) 32 bit 截断下 2^17 条不同消息的碰撞数，与生日界理论值 n^2/(2*2^32) 比较；
 *   (2) 完整 256 bit 下 2^19 条消息是否出现任何重复；
 *   (3) 每个输出位的 0/1 平衡性。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "kael.h"

static unsigned long long rs = 0xD1B54A32D192ED03ULL;
static unsigned char rnd8(void)
{
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (unsigned char)(rs >> 33);
}

/* ---------------- (A) 差分 ---------------- */
static void differential(int outbits, int trials)
{
    uint8_t m[128], a[64], b[64];
    long long sum = 0, sum2 = 0, n = 0;
    int mn = 9999, mx = -1, lowcnt = 0;
    int p, t;

    for (p = 0; p < 512; p++) {
        for (t = 0; t < trials; t++) {
            int k, w;
            for (k = 0; k < 64; k++) m[k] = rnd8();
            if (outbits == 256) { kael_hash256(m, 64, a); m[p >> 3] ^= (uint8_t)(1u << (p & 7)); kael_hash256(m, 64, b); }
            else                { kael_hash512(m, 64, a); m[p >> 3] ^= (uint8_t)(1u << (p & 7)); kael_hash512(m, 64, b); }
            {
                int i, w2 = 0;
                for (i = 0; i < outbits; i++)
                    w2 += ((a[i >> 3] >> (i & 7)) ^ (b[i >> 3] >> (i & 7))) & 1;
                w = w2;
            }
            sum += w; sum2 += (long long)w * w; n++;
            if (w < mn) mn = w;
            if (w > mx) mx = w;
            if (w < outbits / 4) lowcnt++;   /* 低于理想值一半的样本数 */
        }
    }
    {
        double mean = (double)sum / n;
        double var = (double)sum2 / n - mean * mean;
        printf("[差分] 输出 %d bit，单比特输入差 %d 个位置 x %d 条消息 = %lld 组\n",
               outbits, 512, trials, n);
        printf("  输出重量 均值 %.3f（理想 %.1f）  标准差 %.3f  范围 [%d, %d]\n",
               mean, outbits / 2.0, sqrt(var > 0 ? var : 0), mn, mx);
        printf("  重量 < 理想一半的样本：%d / %lld  (%.4f%%)\n",
               lowcnt, n, 100.0 * lowcnt / n);
    }
}

/* ---------------- (B) 碰撞 ---------------- */
static int cmp32(const void *x, const void *y)
{
    uint32_t a = *(const uint32_t *)x, b = *(const uint32_t *)y;
    return (a > b) - (a < b);
}
typedef struct { uint8_t d[32]; } rec32;
static int cmp_rec(const void *x, const void *y)
{
    return memcmp(((const rec32 *)x)->d, ((const rec32 *)y)->d, 32);
}

static void collision32(int n)
{
    uint32_t *v = malloc((size_t)n * 4);
    uint8_t h[32];
    int i, groups = 0; long long pairs = 0;
    for (i = 0; i < n; i++) {
        uint8_t m[16];
        int k;
        for (k = 0; k < 8; k++) m[k] = (uint8_t)((unsigned)i >> (8 * k));
        for (k = 8; k < 16; k++) m[k] = rnd8();
        kael_hash256(m, 16, h);
        v[i] = (uint32_t)h[0] | ((uint32_t)h[1] << 8) | ((uint32_t)h[2] << 16) | ((uint32_t)h[3] << 24);
    }
    qsort(v, (size_t)n, 4, cmp32);
    i = 0;
    while (i < n) {
        int j = i, cnt;
        while (j + 1 < n && v[j + 1] == v[i]) j++;
        cnt = j - i + 1;
        if (cnt > 1) { groups++; pairs += (long long)cnt * (cnt - 1) / 2; }
        i = j + 1;
    }
    printf("[碰撞/32bit 截断] %d 条消息：%d 组重复，共 %lld 对；生日界理论期望 %.2f 对\n",
           n, groups, pairs, (double)n * (double)n / 2.0 / 4294967296.0);
    free(v);
}

static void collision256(int n)
{
    rec32 *r = malloc((size_t)n * sizeof(rec32));
    int i, dup = 0;
    uint8_t bal[32];
    long long ones[256] = { 0 };
    memset(bal, 0, sizeof(bal));
    for (i = 0; i < n; i++) {
        uint8_t m[16];
        int k;
        for (k = 0; k < 8; k++) m[k] = (uint8_t)((unsigned)i >> (8 * k));
        for (k = 8; k < 16; k++) m[k] = rnd8();
        kael_hash256(m, 16, r[i].d);
        {
            int b;
            for (b = 0; b < 256; b++)
                ones[b] += (r[i].d[b >> 3] >> (b & 7)) & 1;
        }
    }
    qsort(r, (size_t)n, sizeof(rec32), cmp_rec);
    for (i = 1; i < n; i++)
        if (memcmp(r[i].d, r[i - 1].d, 32) == 0) dup++;
    printf("[碰撞/完整 256bit] %d 条消息：重复记录 %d 条（生日界理论期望 %.2e）\n",
           n, dup, (double)n * (double)n / 2.0 / pow(2.0, 256.0));
    {
        long long lo = ones[0], hi = ones[0]; int b;
        for (b = 1; b < 256; b++) { if (ones[b] < lo) lo = ones[b]; if (ones[b] > hi) hi = ones[b]; }
        printf("[位平衡] 每输出位 1 的比例范围 [%.4f, %.4f]（理想 0.5000）\n",
               (double)lo / n, (double)hi / n);
    }
    free(r);
}

int main(int argc, char **argv)
{
    if (argc > 1) rs = strtoull(argv[1], NULL, 0) | 1ULL;
    differential(256, 256);
    differential(512, 128);
    collision32(1 << 17);
    collision256(1 << 19);
    printf("\n说明：以上结果仅为「未发现明显缺陷」，不构成安全性证明。\n");
    return 0;
}
