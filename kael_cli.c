/* kael_cli.c -- Kael-256-A1/2026 命令行工具
 *
 * 用法：
 *   ./kael -256 -s "abc"                 对字面字符串做 256 位摘要
 *   ./kael -512 -f bigfile.bin           对文件做 512 位摘要（流式读取）
 *   ./kael -256 -x 00112233 -b 26        对 26 bit 输入（十六进制给出）做摘要
 *   ./kael -256 -k <64位hex密钥> -salt <hex盐> -s "msg"   带密钥模式
 *   cat data | ./kael -256               从标准输入读取
 *   ./kael --selftest                    结构化自检
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "kael.h"

static void die(const char *msg)
{
    fprintf(stderr, "错误：%s\n", msg);
    exit(2);
}

static void print_hex(const uint8_t *p, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++)
        printf("%02x", p[i]);
    printf("\n");
}

static size_t hex_to_bytes(const char *hex, uint8_t *out)
{
    size_t n = 0, i = 0, L = strlen(hex);
    if (L & 1) die("十六进制字符串长度必须为偶数");
    for (i = 0; i < L; i += 2) {
        int hi, lo;
        if (!isxdigit((unsigned char)hex[i]) || !isxdigit((unsigned char)hex[i + 1]))
            die("十六进制字符串含非法字符");
        hi = isdigit((unsigned char)hex[i]) ? hex[i] - '0' : (tolower((unsigned char)hex[i]) - 'a' + 10);
        lo = isdigit((unsigned char)hex[i + 1]) ? hex[i + 1] - '0' : (tolower((unsigned char)hex[i + 1]) - 'a' + 10);
        out[n++] = (uint8_t)((hi << 4) | lo);
    }
    return n;
}

int main(int argc, char **argv)
{
    int use512 = 0;
    int have_msg = 0;
    const char *str = NULL, *hex = NULL, *path = NULL;
    const char *keyhex = NULL, *salthex = NULL;
    long bitlen = -1;
    uint8_t *buf = NULL;
    size_t buflen = 0;
    uint8_t out[64];
    int i;

    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--selftest")) {
            if (kael_selftest() == 0) { printf("SELFTEST OK\n"); return 0; }
            printf("SELFTEST FAILED\n"); return 1;
        }
        else if (!strcmp(argv[i], "-256")) use512 = 0;
        else if (!strcmp(argv[i], "-512")) use512 = 1;
        else if (!strcmp(argv[i], "-s") && i + 1 < argc) { str = argv[++i]; have_msg = 1; }
        else if (!strcmp(argv[i], "-x") && i + 1 < argc) { hex = argv[++i]; have_msg = 1; }
        else if (!strcmp(argv[i], "-f") && i + 1 < argc) { path = argv[++i]; have_msg = 1; }
        else if (!strcmp(argv[i], "-b") && i + 1 < argc) { bitlen = atol(argv[++i]); }
        else if (!strcmp(argv[i], "-k") && i + 1 < argc) { keyhex = argv[++i]; }
        else if (!strcmp(argv[i], "-salt") && i + 1 < argc) { salthex = argv[++i]; }
        else { fprintf(stderr, "未知参数：%s\n", argv[i]); return 2; }
    }

    /* ---- 收集输入 ---- */
    if (str) {
        buflen = strlen(str);
        buf = (uint8_t *)malloc(buflen ? buflen : 1);
        if (!buf) die("内存不足");
        memcpy(buf, str, buflen);
    } else if (hex) {
        buflen = strlen(hex) / 2 + 1;
        buf = (uint8_t *)malloc(buflen);
        if (!buf) die("内存不足");
        buflen = hex_to_bytes(hex, buf);
    } else if (path) {
        FILE *f;
        size_t cap = 1 << 16, n = 0;
        uint8_t *tmp;
        if (!(f = fopen(path, "rb"))) die("无法打开文件");
        buf = (uint8_t *)malloc(cap);
        if (!buf) die("内存不足");
        while ((n = fread(buf + buflen, 1, cap - buflen, f)) > 0) {
            buflen += n;
            if (buflen == cap) {
                cap <<= 1;
                tmp = (uint8_t *)realloc(buf, cap);
                if (!tmp) die("内存不足");
                buf = tmp;
            }
        }
        fclose(f);
    } else if (!have_msg) {
        /* 标准输入 */
        size_t cap = 1 << 16;
        buf = (uint8_t *)malloc(cap);
        if (!buf) die("内存不足");
        while (!feof(stdin)) {
            size_t n;
            if (buflen == cap) {
                uint8_t *tmp;
                cap <<= 1;
                tmp = (uint8_t *)realloc(buf, cap);
                if (!tmp) die("内存不足");
                buf = tmp;
            }
            n = fread(buf + buflen, 1, cap - buflen, stdin);
            buflen += n;
            if (n == 0) break;
        }
    }

    if (bitlen >= 0) {
        if ((size_t)bitlen > buflen * 8) die("-b 指定的比特长度超过输入长度");
    }

    /* ---- 计算 ---- */
    {
        kael_ctx c;
        if (keyhex) {
            uint8_t key[256], salt[256];
            size_t klen = hex_to_bytes(keyhex, key);
            size_t slen = salthex ? hex_to_bytes(salthex, salt) : 0;
            if (klen < 16) die("密钥长度至少 16 字节（推荐 32 字节）");
            kael_keyed256_init(&c, key, klen, slen ? salt : NULL, slen);
        } else {
            kael_init(&c);
        }

        if (bitlen >= 0 && (size_t)bitlen != buflen * 8) {
            size_t whole = (size_t)bitlen / 8, rem = (size_t)bitlen % 8, k;
            kael_absorb_bytes(&c, buf, whole);
            for (k = 0; k < rem; k++)
                kael_absorb_bit(&c, (unsigned)((buf[whole] >> k) & 1u));
        } else {
            kael_absorb_bytes(&c, buf, buflen);
        }

        kael_final(&c, keyhex ? KAEL_DOM_KEYED : (use512 ? KAEL_DOM_512 : KAEL_DOM_256));
        if (use512) kael_squeeze512(&c, out);
        else        kael_squeeze256(&c, out);
    }

    print_hex(out, use512 ? KAEL_512_BYTES : KAEL_256_BYTES);
    free(buf);
    return 0;
}
