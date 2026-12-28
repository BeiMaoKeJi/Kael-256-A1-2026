CC ?= cc
CFLAGS ?= -O2 -std=c99 -Wall -Wextra -pedantic
TARGETS = kael kael_avalanche kael_diff kael_bs kael_dudect kael_integral kael_wide_trail

all: $(TARGETS)

kael: kael_cli.c kael.c kael.h kael_rc.h
	$(CC) $(CFLAGS) -o $@ kael_cli.c kael.c

kael_avalanche: kael_avalanche.c kael.c kael.h kael_rc.h
	$(CC) $(CFLAGS) -o $@ kael_avalanche.c kael.c -lm

kael_diff: kael_diff.c kael.c kael.h kael_rc.h
	$(CC) $(CFLAGS) -o $@ kael_diff.c kael.c -lm

# bitslice（恒定时间取向）实现 + 其 CLI
kael_bs: kael_bs_cli.c kael_bitslice.c kael_bitslice.h kael_anf.h
	$(CC) $(CFLAGS) -o $@ kael_bs_cli.c kael_bitslice.c

# dudect 风格的定时侧信道检测（需要 -lm 与 POSIX 时钟）
kael_dudect: kael_dudect.c kael.c kael_bitslice.c kael.h kael_bitslice.h kael_rc.h kael_anf.h
	$(CC) $(CFLAGS) -o $@ kael_dudect.c kael.c kael_bitslice.c -lm

# 积分区分器的穷举见证搜索（内含 round_fun 与 kael_permute 的一致性自检）
kael_integral: kael_integral.c kael.c kael.h kael_rc.h
	$(CC) $(CFLAGS) -o $@ kael_integral.c

# 宽轨迹定量：前提穷举验证 + 定理套用
kael_wide_trail: kael_wide_trail.c
	$(CC) $(CFLAGS) -o $@ kael_wide_trail.c

# 一条命令跑完全部验证与测评
check: all
	./kael --selftest
	./kael_integral > integral_results.txt
	./kael_wide_trail > wide_trail_results.txt
	./kael_dudect 40000 > dudect_results.txt
	python3 verify.py
	python3 verify_bs.py

clean:
	rm -f $(TARGETS)

.PHONY: all clean check
