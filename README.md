# Kael-256-A1/2026

一个自己设计、自己验证、自己算账的海绵结构哈希函数。1024 位状态（512 位速率 / 512 位容量），24 轮 nibble-SPN 置换 `Kael-p`，可出 256 位与 512 位两种摘要。

仓库里是一条完整的链：**C 参考实现 + bitslice 实现 + 独立 Python 实现 + 生成器 + 交叉验证 + 自测量 + 规格文档 + 安全自评报告**。轮常数与 S 盒都能被第三方按公开规则复算，不必只信作者的说法。

> 这不是生产级密码算法。没有任何第三方密码分析，积分与宽轨迹的结论是实测结果而非证明，参考实现非恒定时间。别拿它保护真实数据，正式场合请继续用 SHA-3 / SHAKE / BLAKE3。

## 参数

| 项 | 值 |
|---|---|
| 状态 | 1024 bit = 4 行 × 64 列 × 4 bit |
| 速率 / 容量 | 512 bit / 512 bit（64 字节一块） |
| 置换 | `Kael-p`，24 轮 |
| 轮结构 | AddRC → SubNibbles → ShiftRows → MixColumns |
| S 盒 | 4-bit 求逆型：`6 B F 8 A 9 1 4 0 2 E 3 D 5 7 C` |
| 域 | GF(2⁴)，模多项式 `x⁴+x³+1` |
| MixColumns | 循环 MDS `[1,1,2,6]`，分支数 5 |
| ShiftRows | 偏移 `(0, 11, 27, 45)` mod 64 |
| 轮常数 | 24 × 512 bit，SHA-256 计数器式 nothing-up-my-sleeve |
| 填充 | `M ‖ domain(8bit) ‖ 0* ‖ 1`，总长对齐 512 bit |
| 域字节 | `0x01`=256 位、`0x02`=512 位、`0x03`=带密钥 |
| 端序 | 字节内 LSB-first，全程不依赖主机端序 |

域分离保证 256 位摘要不是 512 位摘要的前缀，`TESTVECTORS.txt` 里可直接对照。

## 怎么跑

```sh
make && ./kael --selftest      # 编译 + 自检
make check                     # 自检 + 三方对拍 + 积分 + 宽轨迹 + dudect 一次跑完

python3 verify.py              # C ↔ Python 交叉验证，112 组
python3 verify_bs.py           # bitslice ↔ 参考 ↔ Python 三方对拍，92 组

./kael -256 -s "abc"           # 字符串
./kael -512 -f file.bin        # 文件
./kael -256 -x 00112233 -b 26  # 26 bit 非字节对齐输入
cat data | ./kael -256         # stdin
./kael_avalanche 8192          # 逐位雪崩实测
./kael_integral                # 积分区分器穷举
./kael_wide_trail              # 宽轨迹定量
./kael_dudect 40000            # 定时侧信道检测
```

只要 C99 编译器加 Python 3，没有第三方依赖。

## 实测结果（本机，gcc -O2）

| 项目 | 结果 |
|---|---|
| 自检 | `SELFTEST OK` |
| C ↔ Python 对拍 | 112 组全过（含 18 组 1–7 bit 非字节对齐） |
| bitslice 三方对拍 | 92 组全过 |
| 积分区分器 | 6 轮后失效（2²⁰ 文本），2²⁴ 文本探测仍止于 6 轮 |
| 宽轨迹 | 24 轮活跃盒下界 ≥ 150 |
| dudect | 四项 \|t\| 均小于 1.5（判据 4.5） |
| 吞吐 | 参考实现约 4 MB/s，bitslice 约 35 MB/s，约 8.5× |

对应数据文件：`integral_results.txt`、`integral_6nibble.txt`、`wide_trail_results.txt`、`dudect_results.txt`、`avalanche_*.csv`。

速度上没有竞争力，这是 nibble 型 SPN 海绵的结构性代价：每 64 字节输入要做近两万次 nibble 级操作，别拿它跟 SHA-3 比快。

## 为什么这些向量可信

三条互相独立的路径彼此对撞，任何一条出错都会被另外两条抓住：

1. **C 实现** — `xtime/mul6` 现场推导，S 盒与轮常数以硬编码表落地；
2. **Python 实现**（`kael_spec.py`）— 用多项式乘法直接算 GF(2⁴)，用求逆公式现场生成 S 盒，用 `hashlib` 现场生成轮常数，并断言与文档逐项相等；
3. **生成器**（`gen_rc.py` / `gen_anf.py`）— 独立产出 `kael_rc.h` 与 `kael_anf.h`。

`verify.py` 会专门挑 1–7 bit 的尾块，用来抓端序和填充理解上的偏差。

## 目录

| 文件 | 作用 |
|---|---|
| `SPEC.md` | 实现规格，§13 是 bitslice 版本 |
| `SECURITY_REPORT.md` | 安全自评，先读 §0 与 §6 |
| `MANIFEST.txt` | 交付包 31 个文件的 SHA-256 清单，可逐条复核 |
| `kael.c` / `kael.h` | C 参考实现（可读性优先，非恒定时间） |
| `kael_bitslice.c` / `kael_anf.h` | bitslice 实现（纯布尔 ANF S 盒 + 位平面线性层） |
| `kael_spec.py` / `verify.py` / `verify_bs.py` | 独立实现与两套对拍 |
| `kael_*.c` | CLI、雪崩、差分、积分、宽轨迹、dudect 工具 |
| `gen_rc.py` / `gen_anf.py` | 轮常数与 ANF 表生成器 |
| `TESTVECTORS.txt` | 期望值 |

本仓库的 `README.md` 为维护者重写；`MANIFEST.txt` 记录的是交付包内原 README 的哈希，其余 30 项仍可逐条复核通过。

## 带密钥模式的硬约束

密钥与盐只能用 `kael_rand_bytes()`（`getrandom(2)`，失败退 `/dev/urandom`）生成；禁止 `rand()`、`srand(time(NULL))` 或任何固定常量密钥，盐至少 128 bit 且每实例独立。`TESTVECTORS.txt` 中的 key/salt 是公开测试常量，不是真密钥。

## 许可

采用 SNC-1.0（`LicenseRef-SIS-NO-CLAUDE-1.0`），全文见 `LICENSE`：可自由使用、修改、再分发；禁止商业化倒卖；禁止用于训练 AI 模型；二次分发须保留原作者与本源地址。
