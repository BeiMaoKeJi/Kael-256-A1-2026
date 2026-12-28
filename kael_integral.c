/* kael_integral.c -- 积分（Square/高阶积分）区分器的穷举见证搜索
 *
 * 做法（这是"见证式"实验，不是除子性质证明）：
 *   选定一组"活跃"位置（nibble 或 bit），让它们遍历所有取值，其余全为 0，
 *   对集合中每个文本逐轮推进，统计整体异或和（XOR-sum）。
 *   若第 r 轮的 XOR-sum 在全部 1024 个 bit 上为 0，则该轮仍保持"平衡"，
 *   即存在一个 2^k 文本、r 轮的积分区分器。
 *
 * 说明：只在"发现区分器"时给结论（有见证即成立）；
 *       "未发现"只能说明这个搜索没找到，不等于不存在（除子性质/MILP 才能给上界）。
 *       因此本实验的价值是：量化"积分性质最多活几轮"，并与 24 轮做差。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kael.c"   /* 复用 SBOX / xtime / mul6 / SHIFT / KAEL_RC */

/* 单轮函数：与 kael_permute 的一轮完全相同（main 里会验证 24 轮 == kael_permute） */
static void round_fun(uint8_t s[4][64], int r)
{
    uint8_t t[4][64];
    int i, j, c;

    for (c = 0; c < 64; c++) {
        s[0][c] ^= KAEL_RC[r][c];
        s[2][c] ^= KAEL_RC[r][64 + c];
    }
    for (i = 0; i < 4; i++)
        for (j = 0; j < 64; j++)
            s[i][j] = SBOX[s[i][j]];
    for (i = 0; i < 4; i++)
        for (j = 0; j < 64; j++)
            t[i][j] = s[i][(j + SHIFT[i]) & 63];
    for (j = 0; j < 64; j++) {
        uint8_t v0 = t[0][j], v1 = t[1][j], v2 = t[2][j], v3 = t[3][j];
        s[0][j] = (uint8_t)(v0 ^ v1 ^ xtime(v2) ^ mul6(v3));
        s[1][j] = (uint8_t)(mul6(v0) ^ v1 ^ v2 ^ xtime(v3));
        s[2][j] = (uint8_t)(xtime(v0) ^ mul6(v1) ^ v2 ^ v3);
        s[3][j] = (uint8_t)(v0 ^ xtime(v1) ^ mul6(v2) ^ v3);
    }
}

typedef struct { int row, col, bit; } pos_t;   /* bit<0 表示整个 nibble 活跃 */

#define MAXR 8   /* 只追踪前 8 轮：积分性质不可能活过这个数量级，够用了 */

/* 流式实现：内存 O(1)，每个文本独立跑 MAXR 轮，逐轮累加到 sum[r] */
static void run_case(const char *name, pos_t *ps, int npos, int nibble_mode)
{
    int k = nibble_mode ? 4 * npos : npos;
    size_t ntext = (size_t)1 << k;
    uint8_t sum[MAXR][4][64];
    uint8_t s[4][64];
    int r, i;
    size_t t;

    memset(sum, 0, sizeof(sum));
    for (t = 0; t < ntext; t++) {
        memset(s, 0, sizeof(s));
        if (nibble_mode) {
            for (i = 0; i < npos; i++)
                s[ps[i].row][ps[i].col] = (uint8_t)((t >> (4 * i)) & 0xF);
        } else {
            for (i = 0; i < npos; i++)
                if ((t >> i) & 1) s[ps[i].row][ps[i].col] |= (uint8_t)(1u << ps[i].bit);
        }
        for (r = 0; r < MAXR; r++) {
            round_fun(s, r);
            for (i = 0; i < 256; i++) sum[r][i >> 6][i & 63] ^= s[i >> 6][i & 63];
        }
    }

    printf("%s  (k=%d, 文本数 %zu)\n", name, k, ntext);
    for (r = 0; r < MAXR; r++) {
        int nz = 0;
        for (i = 0; i < 256; i++) if (sum[r][i >> 6][i & 63]) nz++;
        printf("   第 %2d 轮后：未平衡 nibble 数 = %3d / 256 %s\n",
               r + 1, nz, nz == 0 ? "  <-- 仍平衡" : "");
        if (nz != 0) { printf("   >>> 积分性质在第 %d 轮后失效\n\n", r + 1); return; }
    }
    printf("   >>> 前 %d 轮全部平衡（已到本程序追踪上限）\n\n", MAXR);
}

int main(int argc, char **argv)
{
    int deep = (argc > 1) ? atoi(argv[1]) : 0;
    /* 先验证 round_fun 的 24 轮结果与参考置换完全一致，防止测试逻辑本身出错 */
    {
        uint8_t a[4][64], b[4][64];
        int r, c;
        unsigned seed = 99991;
        for (r = 0; r < 4; r++)
            for (c = 0; c < 64; c++) {
                seed = seed * 1103515245u + 12345u;
                a[r][c] = (uint8_t)((seed >> 16) & 15);
            }
        memcpy(b, a, sizeof(a));
        kael_permute(a);
        for (r = 0; r < KAEL_NR; r++)
            round_fun(b, r);
        if (memcmp(a, b, sizeof(a)) != 0) {
            printf("自检失败：round_fun 与 kael_permute 不一致，停止。\n");
            return 1;
        }
        printf("自检通过：round_fun 逐轮调用 24 次 == kael_permute\n\n");
    }

    {
        pos_t p1[] = { {0, 0, -1} };
        pos_t p2[] = { {0, 0, -1}, {0, 1, -1} };
        pos_t p3[] = { {0, 0, -1}, {0, 1, -1}, {0, 2, -1} };
        pos_t p4[] = { {0, 0, -1}, {0, 1, -1}, {0, 2, -1}, {0, 3, -1} };
        pos_t pc[] = { {0, 0, -1}, {1, 0, -1}, {2, 0, -1}, {3, 0, -1} };
        pos_t pb[] = { {0, 0, 0}, {0, 0, 1}, {0, 0, 2}, {0, 0, 3},
                       {0, 1, 0}, {0, 1, 1}, {0, 1, 2}, {0, 1, 3} };
        pos_t pm[] = { {3, 20, 0}, {3, 20, 1}, {3, 20, 2}, {3, 20, 3} };

        run_case("1 个 nibble 活跃，位于 (行0,列0)", p1, 1, 1);
        run_case("2 个相邻 nibble 活跃", p2, 2, 1);
        run_case("3 个相邻 nibble 活跃", p3, 3, 1);
        run_case("4 个相邻 nibble 活跃（同一行）", p4, 4, 1);
        run_case("同一列的 4 个 nibble 活跃", pc, 4, 1);
        run_case("8 个 bit 活跃（2 个 nibble 的 8 位）", pb, 8, 0);
        run_case("4 个 bit 活跃（1 个 nibble 的 4 位）", pm, 4, 0);

        {
            pos_t p5[] = { {0,0,-1},{0,1,-1},{0,2,-1},{0,3,-1},{0,4,-1} };
            pos_t p6[] = { {0,0,-1},{1,0,-1},{2,0,-1},{3,0,-1},{0,1,-1} };
            pos_t p3c[] = { {0,0,-1},{1,0,-1},{2,0,-1} };
            pos_t pdiag[] = { {0,0,-1},{1,10,-1},{2,27,-1},{3,45,-1} };
            run_case("5 个相邻 nibble 活跃（同一行）", p5, 5, 1);
            run_case("5 个 nibble 活跃（一列 4 个 + 隔壁 1 个）", p6, 5, 1);
            run_case("3 个 nibble 活跃（同一列 3 行）", p3c, 3, 1);
            run_case("4 个 nibble 活跃（按 ShiftRows 偏移分散）", pdiag, 4, 1);

            if (deep >= 6) {
                static pos_t p6n[6];
                int i;
                for (i = 0; i < 6; i++) { p6n[i].row = 0; p6n[i].col = i; p6n[i].bit = -1; }
                run_case("6 个相邻 nibble 活跃（同一行，2^24 文本）", p6n, 6, 1);
            }
        }
    }
    printf("结论读法：最后一行的轮数就是本搜索找到的最长积分区分器；\n");
    printf("        与 24 轮的差值是纯积分攻击还需要的\"后续轮\"数。\n");
    return 0;
}
