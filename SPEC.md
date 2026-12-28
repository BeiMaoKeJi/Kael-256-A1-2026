# Kael-256-A1/2026 实现规格（SPEC）

> 本文件描述**已实现**的算法，与第一阶段理论设计文档一一对应。设计代号在实现阶段定名为
> **Kael-256-A1/2026**（置换名 `Kael-p`），其余参数、层结构、填充、域分离、端序约定与
> 理论文档完全一致，未做任何“实现时偷偷改动”的调整。

---

## 1. 文件清单

| 文件 | 作用 |
|---|---|
| `kael.h` / `kael.c` | C 参考实现（可读性优先，非恒定时间、非优化） |
| `kael_rc.h` | 轮常数表，由 `gen_rc.py` 生成，**不要手改** |
| `gen_rc.py` | 轮常数生成器（SHA-256 nothing-up-my-sleeve），任何人可复算 |
| `kael_cli.c` | 命令行工具：字符串/十六进制/文件/stdin、bit 长度、带密钥模式 |
| `kael_spec.py` | **独立** Python 实现：从代数定义现场推导 S 盒与轮常数 |
| `verify.py` | C ↔ Python 交叉验证（含非字节对齐 bit 长度） |
| `vectors.py` | 生成 `TESTVECTORS.txt` |
| `kael_avalanche.c` | 雪崩/逐位翻转率实测，输出 CSV |
| `kael_diff.c` | 差分测试 + 碰撞冒烟测试 + 位平衡 |
| `gen_anf.py` | 生成 `kael_anf.h`：S 盒真值表 → ANF 单项式掩码 + 轮常数位平面 |
| `kael_anf.h` | bitslice 用表（`KAEL_ANF_*`、`KAEL_RC_W[24][4][2]`），由 `gen_anf.py` 生成，**不要手改** |
| `kael_bitslice.c` / `.h` | bitslice 实现（纯布尔 ANF S 盒 + 位平面线性层），`kbs_hash256/512` |
| `kael_bs_cli.c` | bitslice 的命令行（用于对拍与测速） |
| `verify_bs.py` | bitslice ↔ 参考实现 ↔ Python 三方对拍（92 组，仅字节对齐） |
| `kael_dudect.c` | dudect 风格定时侧信道检测（Welch t 检验） |
| `kael_integral.c` | 积分（Square）区分器穷举见证搜索 |
| `kael_wide_trail.c` | 宽轨迹定量：分支数/MDS/移位前提穷举 + 定理套用 |
| `integral_results.txt` / `integral_6nibble.txt` | 积分搜索结果（后者含 2²⁴ 文本探测） |
| `wide_trail_results.txt` / `dudect_results.txt` | 宽轨迹与定时检测的实际输出 |
| `Makefile` | 构建（含 `make check` 一键全跑） |

## 2. 编译与运行

```sh
make                      # 产出 kael / kael_bs / kael_dudect / kael_integral / kael_wide_trail 等
make check                # 自检 + 三方对拍 + 积分 + 宽轨迹 + dudect 一次跑完
./kael --selftest
./kael -256 -s "abc"
./kael -512 -f file.bin
./kael -256 -x 00112233 -b 26          # 26 bit 输入
cat data | ./kael -256
python3 verify.py                      # 交叉验证
python3 vectors.py                     # 重生成测试向量表
./kael_avalanche 8192                  # 雪崩实测
./kael_diff                            # 差分 + 碰撞
./kael_bs -256 -f file.bin             # bitslice 版本（仅字节对齐输入）
python3 verify_bs.py                   # bitslice 三方对拍
./kael_integral ; ./kael_wide_trail ; ./kael_dudect 40000
```

## 3. 参数（最终实现值）

| 项 | 值 |
|---|---|
| 状态 | 1024 bit = 4 行 × 64 列 × 4 bit |
| rate | 512 bit（行 0、行 1）= 64 字节/块 |
| capacity | 512 bit（行 2、行 3） |
| 置换 | `Kael-p`，**24 轮** |
| 轮结构 | AddRC → SubNibbles → ShiftRows → MixColumns |
| S 盒 | 4-bit，`6 B F 8 A 9 1 4 0 2 E 3 D 5 7 C` |
| GF | GF(2⁴)，模多项式 `x⁴+x³+1`（0x19） |
| MixColumns | 循环 MDS `[1,1,2,6]`，分支数 5，逆 `[5,B,B,3]` |
| ShiftRows | 偏移 `(0, 11, 27, 45)`（模 64） |
| 轮常数 | 24 × 512 bit，SHA-256 计数器模式 |
| 域字节 | `0x01`=256 位模式，`0x02`=512 位模式，`0x03`=带密钥模式 |
| 输出 | 256 bit（行 0）或 512 bit（行 0+1） |
| 初始化向量 | 全零状态 |

## 4. 端序契约（唯一，不允许实现自行选择）

1. 消息是字节流，**字节内 LSB-first**：字节 `B_i` 的第 `j` 位（`j=0` 为最低位）对应全局比特 `8i+j`。
2. nibble `k` = 比特 `4k..4k+3`，比特 `4k` 是 nibble 的第 0 位（低位在前）。
3. 状态格 `s[r][c] = nibble(64r+c)`，行优先。
4. 输入映射：字节 `j`（0..63）→ `s[j>>5][2*(j&31)]` 取低 nibble、`s[j>>5][2*(j&31)+1]` 取高 nibble，异或进去。
5. 输出映射：字节 `j` → `s[j>>5][2*(j&31)] | s[…]<<4`（低 nibble 在前）。
6. 全程不使用大端，不依赖主机字节序；`kael.c` 中没有任何跨端序的 `memcpy`/类型双关。

## 5. 轮函数（与代码一一对应）

对 `r = 0..23`：

1. **AddRC**：`s[0][c] ^= RC[r][c]`，`s[2][c] ^= RC[r][64+c]`（`c=0..63`）。
2. **SubNibbles**：`s[i][j] = SBOX[s[i][j]]`，全部 256 个 nibble。
3. **ShiftRows**：`t[i][j] = s[i][(j+SHIFT[i]) % 64]`。
4. **MixColumns**：对每列 `j`，`v=(t[0][j],t[1][j],t[2][j],t[3][j])ᵀ`，`v ← M·v`（GF(2⁴)）。

GF(2⁴) 乘法实现：`xtime(a) = ((a<<1) ^ ((a>>3)&1 ? 0x19 : 0)) & 0xF`，`mul6 = xtime(xtime(a)) ^ xtime(a)`。

## 6. 填充与域分离

```
pad(M) = M || domain(8 bit) || 0^z || 1,   z 为使总长成为 512 整数倍的最小非负整数
```

- 实现方式：先写入 8 bit 域字节；若此时缓冲恰好填满则先置换清空；随后补零到 `nbits=511`，再写入 1。
- 极端情形（消息长度 ≡ 56 mod 64 字节）已验证：填充会跨到下一个块，测试向量 `65B`、`128B` 覆盖。
- 域字节保证 256 位摘要**不是** 512 位摘要的前缀（`TESTVECTORS.txt` 可直接对照验证）。

## 7. API

```c
void kael_init(kael_ctx*);                               // 状态清零
void kael_absorb_bytes(ctx, const uint8_t*, size_t);     // 字节流，支持任意长度/分段
void kael_absorb_bit(ctx, unsigned bit);                 // 位级，支持非字节对齐
void kael_final(ctx, uint8_t domain);                    // 域字节 + 填充 + 末次置换
void kael_squeeze256(ctx, uint8_t out[32]);
void kael_squeeze512(ctx, uint8_t out[64]);
void kael_hash256(const uint8_t*, size_t, uint8_t[32]);
void kael_hash512(const uint8_t*, size_t, uint8_t[64]);
void kael_keyed256_init(ctx, key, keylen, salt, saltlen); // 域字节 0x03
int  kael_rand_bytes(uint8_t*, size_t);                  // getrandom(2)，失败退 /dev/urandom
int  kael_selftest(void);
```

**密钥/盐生成规则（强制）**：只用 `kael_rand_bytes()`（`getrandom(2)` / `/dev/urandom`）。
禁止 `rand()`、`srand(time(NULL))`、任何固定常量密钥。盐 ≥ 128 bit，每实例独立生成。
`TESTVECTORS.txt` 里的 key/salt 是**公开测试常量**，不是真实密钥。

## 8. 与第一阶段理论文档的差异

- 仅改名（LYRA → Kael-256-A1/2026），并把轮常数种子串改为 `KAEL-A1/2026-RC-%02d-%d`；
- 其余结构、参数、S 盒、MDS、ShiftRows、轮数、填充、端序**完全不变**；
- 第一阶段列为“可选优化”的两项均**未偷偷实施**：S 盒仍是线性度 8 的求逆盒，轮数仍是 24。

## 9. 三条独立路径互相牵制（为什么这些向量可信）

1. **C 实现**：`xtime/mul6` 推导 + 硬编码 S 盒表 + 硬编码轮常数表。
2. **Python 实现**：用“多项式乘法 + 模约化”直接算 GF(2⁴)、用求逆公式**现场生成** S 盒、
   用 `hashlib` **现场生成**轮常数，并断言与文档表逐项相等。
3. **生成器**：`gen_rc.py` 独立产出 `kael_rc.h`。

`verify.py` 结果：**112 组输入（56 个长度点 × 2 种输出）全部一致，失败 0**，
其中 18 组是非字节对齐 bit 长度（1..7 bit 尾块），专门用来抓端序/填充理解偏差。

## 10. 性能实测（本机，gcc -O2，64 MiB 输入）

| 变体 | 参考实现 | bitslice | 提速 |
|---|---|---|---|
| Kael-256-A1 | 4.1 MB/s | **34.7 MB/s** | **8.5×** |
| Kael-512-A1 | 4.3 MB/s | **35.0 MB/s** | **8.1×** |

慢的原因很具体，不是“实现没写好”那么简单：1024 bit 状态 × 24 轮 × 4 层 ≈ 每 64 字节输入
要做约 1.9×10⁴ 次 nibble 级操作。这是 nibble 型 SPN 海绵的结构性代价。
第一轮只交了参考实现；第二轮补了 **bitslice 版本**（位平面 + ANF 布尔 S 盒），
提速 8.5× 到 34.7 MB/s，并且**结构上消除了查表**。仍未做：nibble 打包查表、
多核并行、SHA-3 式 lane 并行、SIMD/AVX2 位切片向量化。
对照：优化后的 SHA-3 在同类机器上是数百 MB/s 量级。**因此本实现对“速度”没有任何竞争力**，
也不应被拿来比速度。

## 11. 已知限制（实现层面）

- **参考实现非恒定时间**：`SBOX[s[i][j]]` 是数据相关索引。第一轮文档曾称“存在 cache-timing 泄露面”，
  第二轮做了更正：表只有 16 字节 = **1 条 cache line**，行粒度攻击基本不成立；残余风险在更细粒度
  （store-to-load forwarding / 内存消歧 / bank 争用），本机无设备实测。**bitslice 版本无查表**，
  本机 dudect 未检出（|t| < 1），但这不等于已证明恒定时间。
  （`kael_diff`/`kael_avalanche`/`kael_dudect` 里的 xorshift 只用于生成测试消息，与算法无关。）
- **单线程、无 SIMD、无硬件指令**；未做栈/寄存器层面的侧信道加固。
- 文件接口一次性读入内存（`kael_cli.c` 用 realloc 扩容），超大文件会吃内存；
  库接口本身是流式的，可直接对接分块读取。
- 无 fuzz 测试；ASan/UBSan 已跑过无报错。
- **bitslice 版本只接受字节对齐输入**（bit 级输入请用 `kael.c` 接口），且未做跨平台 uint64 端序假设的验证
  （实现内部只用 `<<`/`>>`/掩码，不依赖字节序）。

## 12. 复现全部结果的命令

```sh
make && ./kael --selftest
python3 verify.py            # 112 组 C↔Python
python3 verify_bs.py         # 92 组 bitslice 三方对拍
python3 vectors.py
./kael_avalanche 8192
./kael_diff
./kael_integral ; ./kael_wide_trail ; ./kael_dudect 40000
```

---

## 13. bitslice 实现（第二轮新增）

**动机**：把“数据相关查表”换成“纯布尔电路”，既提速又结构性消除索引侧信道。

| 项 | 做法 |
|---|---|
| 状态表示 | 4 个位平面 `uint64_t s[4][4]`：第一维=平面（bit0..bit3），第二维=行；每平面 256 bit = 4 个字 |
| S 盒 | `gen_anf.py` 对真值表做 Möbius 变换得每个输出位的 ANF 单项式集合，存成 32 bit 掩码；运行时对 64 个 nibble **并行**按掩码求值（每输出位 6/8/11/7 项，最多 10 项） |
| ShiftRows | 位平面下退化为 64 bit 循环移位（`rotr64`），每行一个常数 |
| MixColumns | 位平面闭式：`mul2(a) = (a3, a0, a1, a2^a3)`、`mul6(a) = (a2, a3^a0, a0^a1, a1)`，每列 4 个 nibble 同时算 |
| AddRC | 轮常数预生成为位平面（`KAEL_RC_W[24][4][2]`），直接异或 |
| 输入限制 | 只接受字节对齐；填充在字节边界上做（bit 级填充仍由参考实现负责） |

**已验证**：`verify_bs.py` 92 组三方对拍 0 失败；置换级逐层比对（AddRC / S / ShiftRows / MixColumns）
差异全为 0，整置换 256 nibble 全等。`kael_dudect` 中参考实现与 bitslice 的 |t| 分别为 0.13–0.24 与 0.31–0.66。

**两个必须记住的坑（已修复，写在代码注释里）**：
1. **循环移位方向**：用 `rotl` 会得到 `new[c] = old[c - s]` 与规范相反，必须用 `rotr64`；
2. **矩阵转置陷阱**：`s` 是 `[plane][row]`，若中间数组写成 `y[row][plane]`，整块 `memcpy` 会把 4×4 矩阵**转置**，
   必须写成 `y[plane][row]`。
