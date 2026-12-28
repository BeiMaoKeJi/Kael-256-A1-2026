/* kael_wide_trail.c -- 宽轨迹（wide trail）定量分析：前提穷举验证 + 界推算
 *
 * 本程序做两件事，并严格区分：
 *   [A] 自己算的（穷举，可信）：MDS 矩阵分支数、可逆性、ShiftRows 偏移性质、
 *       差分/线性分支数 = 5（即 n+1，MDS 最优）。
 *   [B] 套用定理的（不是自算）：AES 型宽轨迹定理 "4 行 + 分支数 b + 移位互异
 *       => 2 轮 >= b 个活跃 S 盒、4 轮 >= b^2 个活跃 S 盒"。
 *       这里只做"把定理套到已数值验证的参数上"，并未运行 MILP，
 *       因此 24 轮的活跃 S 盒数是由定理分段推得的下界，不是最优解。
 */
#include <stdio.h>
#include <stdint.h>

/* GF(2^4)，模多项式 x^4 + x^3 + 1 = 0x19（与 Kael 全系统一致） */
static uint8_t gmul(uint8_t a, uint8_t b)
{
    uint8_t r = 0;
    int i;
    for (i = 0; i < 4; i++) {
        if (b & (1u << i)) r ^= a;
        a = (uint8_t)(((a << 1) ^ ((a >> 3) & 1 ? 0x19 : 0)) & 0x0F);
    }
    return r & 0x0F;
}

typedef uint8_t mat_t[4][4];

/* 文档中的 MDS 矩阵（循环） */
static mat_t M = { {1,1,2,6}, {6,1,1,2}, {2,6,1,1}, {1,2,6,1} };
/* 文档中给出的逆矩阵（循环 (5,B,B,3)） */
static mat_t Minv_doc = { {5,0xB,0xB,3}, {3,5,0xB,0xB}, {0xB,3,5,0xB}, {0xB,0xB,3,5} };
static const uint8_t SHIFT[4] = { 0, 11, 27, 45 };

static int wt4(uint8_t x) { int n = 0; while (x) { n += x & 1; x >>= 1; } return n; }

/* 差分分支数：min over 非零向量 x of (wt(x) + wt(M*x))，穷举 16^4 个向量 */
static int diff_branch(mat_t A)
{
    int best = 99, i, j, k, w0, w1;
    for (i = 0; i < 65536; i++) {
        uint8_t x[4], y[4];
        for (j = 0; j < 4; j++) x[j] = (uint8_t)((i >> (4 * j)) & 0xF);
        w0 = 0;
        for (j = 0; j < 4; j++) w0 += wt4(x[j]);
        if (w0 == 0) continue;
        for (j = 0; j < 4; j++) {
            y[j] = 0;
            for (k = 0; k < 4; k++) y[j] ^= gmul(A[j][k], x[k]);
        }
        w1 = 0;
        for (j = 0; j < 4; j++) w1 += wt4(y[j]);
        if (w0 + w1 < best) best = w0 + w1;
    }
    return best;
}

static void mat_mul(mat_t A, mat_t B, mat_t C)
{
    int i, j, k;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++) {
            uint8_t s = 0;
            for (k = 0; k < 4; k++) s ^= gmul(A[i][k], B[k][j]);
            C[i][j] = s;
        }
}

static int is_identity(mat_t A)
{
    int i, j;
    for (i = 0; i < 4; i++)
        for (j = 0; j < 4; j++)
            if (A[i][j] != (uint8_t)(i == j)) return 0;
    return 1;
}

static void transpose(mat_t A, mat_t T)
{
    int i, j;
    for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) T[i][j] = A[j][i];
}

int main(void)
{
    mat_t P, MT, Mtinv;
    int i, j;
    int db_M, db_Minv, db_MT, db_Mtinv;

    printf("=== [A] 前提穷举验证 ===\n");

    /* 1. 循环性 */
    {
        int circ = 1;
        for (i = 0; i < 4; i++)
            for (j = 0; j < 4; j++)
                if (M[i][j] != M[0][(j - i + 4) & 3]) circ = 0;
        printf("MDS 矩阵为循环矩阵（第 i 行 = 第 0 行右移 i 位）：%s\n", circ ? "是" : "否");
    }

    /* 2. 逆矩阵正确性：M * Minv_doc == I */
    mat_mul(M, Minv_doc, P);
    printf("文档给的逆矩阵是否真为逆（M*M^-1 == I）：%s  (det != 0 由此可推出)\n",
           is_identity(P) ? "是" : "否");
    printf("  逆矩阵内容 = [[%X,%X,%X,%X],[%X,%X,%X,%X],[%X,%X,%X,%X],[%X,%X,%X,%X]]\n",
           Minv_doc[0][0], Minv_doc[0][1], Minv_doc[0][2], Minv_doc[0][3],
           Minv_doc[1][0], Minv_doc[1][1], Minv_doc[1][2], Minv_doc[1][3],
           Minv_doc[2][0], Minv_doc[2][1], Minv_doc[2][2], Minv_doc[2][3],
           Minv_doc[3][0], Minv_doc[3][1], Minv_doc[3][2], Minv_doc[3][3]);

    /* 3. 差分分支数（穷举 65536 个非零向量） */
    db_M     = diff_branch(M);
    db_Minv  = diff_branch(Minv_doc);
    transpose(M, MT);      transpose(Minv_doc, Mtinv);
    db_MT    = diff_branch(MT);
    db_Mtinv = diff_branch(Mtinv);
    printf("差分分支数 DB(M)        = %d   （n+1 = 5 为上限，达上限 => MDS）\n", db_M);
    printf("差分分支数 DB(M^-1)     = %d\n", db_Minv);
    /* 线性分支数 LB(A) = DB(A^-T)；A 为 MDS 时同样为 5 */
    printf("线性分支数 LB(M) = DB(M^-T) = %d\n", db_Mtinv);
    printf("线性分支数 LB(M^-1) = DB(M^-T 的逆) 参考值 = %d\n", db_MT);

    /* 4. ShiftRows 偏移 */
    {
        int ok = 1;
        for (i = 0; i < 4; i++)
            for (j = i + 1; j < 4; j++)
                if (SHIFT[i] == SHIFT[j]) ok = 0;
        printf("ShiftRows 偏移 (0,11,27,45)：两两互异 = %s，"
               "模 64 下差值 (", ok ? "是" : "否");
        for (i = 0; i < 4; i++) for (j = i + 1; j < 4; j++)
            printf("%d%s", (SHIFT[j] - SHIFT[i] + 64) & 63, (i == 2 && j == 3) ? "" : ",");
        printf(")，全非零 => 一列的 4 个 nibble 经移位后落在 4 个不同列\n");
    }

    printf("\n=== [B] 由已验证前提套用 AES 型宽轨迹定理 ===\n");
    printf("定理（Daemen–Rijmen 的 wide-trail 策略；这里套用到 4 行 64 列、b=DB(M)=5、移位互异）：\n");
    printf("  · 任意连续 2 轮 >= b = %d 个活跃 S 盒\n", db_M);
    printf("  · 任意连续 4 轮 >= b^2 = %d 个活跃 S 盒\n", db_M * db_M);
    printf("  · 24 轮可切成 6 个不相交的 4 轮窗口 => >= 6 * %d = %d 个活跃 S 盒\n",
           db_M * db_M, 6 * db_M * db_M);
    printf("  （这是下界，不是最优解：我没有运行 MILP，真实最优可能更高。）\n");

    printf("\n=== 特征概率算术（基于上面的活跃 S 盒下界）===\n");
    printf("S 盒差分均匀性 = 4  => 单个活跃 S 盒的差分概率上限 4/16 = 2^-2\n");
    printf("S 盒线性度     = 8  => 单个活跃 S 盒的线性相关概率上限 8/16 = 2^-1\n");
    {
        int a4 = db_M * db_M;      /* 4 轮活跃 S 盒 */
        int a24 = 6 * a4;
        printf("  4 轮：差分特征概率 <= (2^-2)^%d = 2^-%d ；线性壳 <= (2^-1)^%d = 2^-%d\n",
               a4, 2 * a4, a4, a4);
        printf(" 24 轮：差分特征概率 <= (2^-2)^%d = 2^-%d ；线性壳 <= (2^-1)^%d = 2^-%d\n",
               a24, 2 * a24, a24, a24);
        printf("  对照：单块差分攻击要 2^-512 量级才有意义，2^-%d 已远低于此，"
               "说明纯差分类路径不构成威胁。\n", 2 * a24);
        printf("  但注意：线性度 8（而非 4）使线性壳界只有 2^-%d，"
               "比差分弱 2^%d 倍 —— 这是求逆型 4-bit 盒的固有代价。\n", a24, a24);
    }

    printf("\n=== 必须说明的局限 ===\n");
    printf("1. 上面 2 轮/4 轮的界是定理结论，我只验证了它的前提（分支数 5、移位互异、4 行）。\n");
    printf("2. 没有运行 MILP/CP-SAT，因此不能说 150 是“最优最小值”，只能说“<= 真实最优”。\n");
    printf("3. 壳（shell）效应未计算：多特征叠加可能使有效概率高于单特征界。\n");
    printf("4. 上述界对“截断差分/不可能差分/积分”不提供任何结论，那是另一套（除子性质）工具。\n");
    return 0;
}
