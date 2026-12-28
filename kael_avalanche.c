/* kael_avalanche.c -- 雪崩效应实测
 *
 * 做法：随机消息 M，翻转其中 1 个比特得到 M'，统计
 *   每个输出位的翻转次数 -> 翻转率（理想 0.5）
 *   每个输入比特位置的"平均输出翻转位数"（理想 = 输出位数的一半）
 * 并汇总整体均值/极值/标准差。
 *
 * 注意：本文件里的 xorshift 只用于"生成测试消息"，不是密码学随机源。
 *       密钥/盐必须走 kael_rand_bytes()。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "kael.h"

static unsigned long long rs = 0x9E3779B97F4A7C15ULL;

static unsigned char rnd8(void)
{
    rs ^= rs << 13;
    rs ^= rs >> 7;
    rs ^= rs << 17;
    return (unsigned char)(rs >> 33);
}

static int bitof(const unsigned char *h, int i)
{
    return (h[i >> 3] >> (i & 7)) & 1;
}

static void run(const char *tag, int outbits, size_t msglen, int trials)
{
    static long long flips[512];
    static long long wsum[512];      /* 每个输入比特位置造成的输出翻转位数总和 */
    static long long wcnt[512];
    unsigned char m[4096], h0[64], h1[64];
    int t, i;
    long long totbits = 0;
    double mean, var, mn, mx;

    memset(flips, 0, sizeof(flips));
    memset(wsum, 0, sizeof(wsum));
    memset(wcnt, 0, sizeof(wcnt));

    for (t = 0; t < trials; t++) {
        int p, w = 0;
        size_t k;
        for (k = 0; k < msglen; k++)
            m[k] = rnd8();
        if (outbits == 256) kael_hash256(m, msglen, h0);
        else                kael_hash512(m, msglen, h0);

        p = (int)(((unsigned)rnd8() * 251u + (unsigned)rnd8()) % (unsigned)(msglen * 8));
        m[p >> 3] ^= (unsigned char)(1u << (p & 7));

        if (outbits == 256) kael_hash256(m, msglen, h1);
        else                kael_hash512(m, msglen, h1);

        for (i = 0; i < outbits; i++) {
            int d = bitof(h0, i) ^ bitof(h1, i);
            flips[i] += d;
            w += d;
        }
        totbits += w;
        wsum[p] += w;
        wcnt[p] += 1;
    }

    /* 汇总 */
    mean = 0; mn = 1e9; mx = -1e9;
    for (i = 0; i < outbits; i++) {
        double r = (double)flips[i] / trials;
        mean += r;
        if (r < mn) mn = r;
        if (r > mx) mx = r;
    }
    mean /= outbits;
    var = 0;
    for (i = 0; i < outbits; i++) {
        double d = (double)flips[i] / trials - mean;
        var += d * d;
    }
    var /= (outbits - 1);

    printf("[%s] 输出 %d bit，消息 %zu 字节，试验 %d 次\n", tag, outbits, msglen, trials);
    printf("  每输出位平均翻转率 = %.4f  (理想 0.5000)\n", mean);
    printf("  逐位翻转率范围     = [%.4f, %.4f]   标准差 = %.4f\n", mn, mx, sqrt(var));
    printf("  平均输出汉明重量   = %.2f  (理想 %.1f，占 %.2f%%)\n",
           (double)totbits / trials, outbits / 2.0,
           100.0 * (double)totbits / trials / outbits);
    {
        double wmn = 1e9, wmx = -1e9, wm = 0; int n = 0;
        for (i = 0; i < (int)(msglen * 8); i++) {
            if (!wcnt[i]) continue;
            {
                double r = (double)wsum[i] / wcnt[i];
                if (r < wmn) wmn = r;
                if (r > wmx) wmx = r;
                wm += r; n++;
            }
        }
        wm /= n;
        printf("  逐输入位位置的平均翻转位数 = %.2f  范围 [%.2f, %.2f]（理想 %.1f）\n",
               wm, wmn, wmx, outbits / 2.0);
    }

    /* 输出逐位明细 CSV */
    {
        char fn[64];
        FILE *f;
        sprintf(fn, "avalanche_%d_%zu.csv", outbits, msglen);
        f = fopen(fn, "w");
        if (f) {
            fprintf(f, "bit_index,flips,trials,rate\n");
            for (i = 0; i < outbits; i++)
                fprintf(f, "%d,%lld,%d,%.6f\n", i, flips[i], trials, (double)flips[i] / trials);
            fclose(f);
            printf("  逐位翻转率已写入 %s\n", fn);
        }
    }
}

int main(int argc, char **argv)
{
    int trials = (argc > 1) ? atoi(argv[1]) : 8192;
    run("满一块消息", 256, 64, trials);
    run("单字节消息", 256, 1, trials);
    run("满一块消息", 512, 64, trials);
    printf("\n说明：以上仅反映统计层面的扩散表现，不能作为安全性证据。\n");
    return 0;
}
