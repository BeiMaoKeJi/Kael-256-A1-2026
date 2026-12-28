#define _POSIX_C_SOURCE 199309L
/* kael_dudect.c -- dudect 风格的定时侧信道检测（简化版）
 *
 * 思路（Reparaz–Balasch–Verbauwhede 的 dudect）：
 *   把两类输入交叉送入同一个被测函数，各测 N 次耗时，
 *   对两类的耗时分布做 Welch t 检验。|t| 大 => 两类耗时分布可分 => 存在时序泄露。
 * 判据（dudect 惯例）：|t| < 4.5 通过；4.5 < |t| < 10 警告；|t| > 10 判为泄露。
 *
 * 局限：本机是共享虚拟机，存在调度噪声；因此"未检出"不等于"无泄露"，
 *       只是"在这个环境、这个样本量下没测出来"。真实评估需要固定频率的裸机或芯片测量。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include "kael.h"
#include "kael_bitslice.h"

static unsigned long long rs = 0x243F6A8885A308D3ULL;
static unsigned char rnd8(void)
{
    rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
    return (unsigned char)(rs >> 33);
}

static double now_s(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

typedef void (*hashfn)(const unsigned char *, size_t, unsigned char *);

static void ref256(const unsigned char *m, size_t n, unsigned char *o) { kael_hash256(m, n, o); }
static void bs256(const unsigned char *m, size_t n, unsigned char *o) { kbs_hash256(m, n, o); }

/* 两类输入的构造：
 * mode 0：A = 全零 64 字节，B = 随机 64 字节（检测"整体输入相关"的时序）
 * mode 1：A/B 只差第 0 个 nibble（0 vs 15），其余随机同种子（检测"S 盒索引相关"的时序） */
static void build(int mode, int cls, unsigned char m[64])
{
    int i;
    if (mode == 0) {
        for (i = 0; i < 64; i++) m[i] = cls ? rnd8() : 0;
    } else {
        unsigned char base[64];
        for (i = 0; i < 64; i++) base[i] = rnd8();
        memcpy(m, base, 64);
        m[0] = (unsigned char)((base[0] & 0xF0) | (cls ? 0x0F : 0x00));
    }
}

static void ttest(hashfn f, int mode, int N, const char *tag)
{
    static double t0[1 << 21], t1[1 << 21];
    int n0 = 0, n1 = 0, i;
    unsigned char m[64], out[64];
    double mu0, mu1, v0, v1, t;

    /* 预热 */
    for (i = 0; i < 2000; i++) { build(mode, i & 1, m); f(m, 64, out); }

    for (i = 0; i < N; i++) {
        int cls = (int)(rnd8() & 1);
        double a, b;
        build(mode, cls, m);
        a = now_s(); f(m, 64, out); b = now_s();
        if (cls) { if (n1 < (1 << 21)) t1[n1++] = b - a; }
        else     { if (n0 < (1 << 21)) t0[n0++] = b - a; }
    }

    mu0 = mu1 = 0;
    for (i = 0; i < n0; i++) mu0 += t0[i];
    for (i = 0; i < n1; i++) mu1 += t1[i];
    mu0 /= n0; mu1 /= n1;
    v0 = v1 = 0;
    for (i = 0; i < n0; i++) v0 += (t0[i] - mu0) * (t0[i] - mu0);
    for (i = 0; i < n1; i++) v1 += (t1[i] - mu1) * (t1[i] - mu1);
    v0 /= (n0 - 1); v1 /= (n1 - 1);

    t = (mu0 - mu1) / sqrt(v0 / n0 + v1 / n1);
    printf("%-28s n0=%d n1=%d  mean=%.3fus / %.3fus  |t|=%6.2f  %s\n",
           tag, n0, n1, mu0 * 1e6, mu1 * 1e6, fabs(t),
           fabs(t) > 10 ? "泄露(>10)" : (fabs(t) > 4.5 ? "警告(4.5~10)" : "通过(<4.5)"));
}

int main(int argc, char **argv)
{
    int N = (argc > 1) ? atoi(argv[1]) : 60000;

    printf("=== dudect 简化版：Welch t 检验，判据 |t|<4.5 通过 ===\n");
    printf("说明：共享虚拟机的调度噪声会掩盖细小差异；本结果只代表本环境。\n\n");

    printf("-- 参考实现（nibble 查表，非恒定时间）--\n");
    ttest(ref256, 0, N, "  全零 vs 随机");
    ttest(ref256, 1, N, "  单 nibble 0 vs 15");

    printf("\n-- bitslice 实现（纯位运算，无查表）--\n");
    ttest(bs256, 0, N, "  全零 vs 随机");
    ttest(bs256, 1, N, "  单 nibble 0 vs 15");

    printf("\n注：|t|<4.5 只说明「在本机、本样本量下两类耗时不可区分」，不构成恒定时间的证明。\n");
    return 0;
}
