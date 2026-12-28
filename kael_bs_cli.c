/* kael_bs_cli.c -- bitslice 实现的命令行入口（用于对拍与测速） */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "kael_bitslice.h"

static size_t hex2bin(const char *h, uint8_t *o){ size_t n=0,i; for(i=0;i+1<strlen(h)&&h[i];i+=2){ int a=h[i],b=h[i+1];
 a=isdigit(a)?a-'0':tolower(a)-'a'+10; b=isdigit(b)?b-'0':tolower(b)-'a'+10; o[n++]=(uint8_t)((a<<4)|b);} return n; }

int main(int argc, char **argv){
    int use512=0; const char *str=NULL,*hex=NULL,*path=NULL; int i; uint8_t out[64]; uint8_t *buf=NULL; size_t len=0;
    for(i=1;i<argc;i++){
        if(!strcmp(argv[i],"-256")) use512=0;
        else if(!strcmp(argv[i],"-512")) use512=1;
        else if(!strcmp(argv[i],"-s")&&i+1<argc) str=argv[++i];
        else if(!strcmp(argv[i],"-x")&&i+1<argc) hex=argv[++i];
        else if(!strcmp(argv[i],"-f")&&i+1<argc) path=argv[++i];
        else { fprintf(stderr,"未知参数 %s\n",argv[i]); return 2; }
    }
    if(str){ len=strlen(str); buf=(uint8_t*)malloc(len?len:1); memcpy(buf,str,len); }
    else if(hex){ len=strlen(hex)/2+1; buf=(uint8_t*)malloc(len); len=hex2bin(hex,buf); }
    else if(path){ FILE*f=fopen(path,"rb"); long n; if(!f){perror("open");return 2;} fseek(f,0,SEEK_END); n=ftell(f); fseek(f,0,SEEK_SET);
        buf=(uint8_t*)malloc((size_t)n+1); len=fread(buf,1,(size_t)n,f); fclose(f); }
    else { size_t cap=1<<16, k; buf=(uint8_t*)malloc(cap);
        while(!feof(stdin)){ if(len==cap){ cap<<=1; buf=(uint8_t*)realloc(buf,cap);} k=fread(buf+len,1,cap-len,stdin); len+=k; if(!k)break; } }
    if(use512){ kbs_hash512(buf,len,out); for(i=0;i<64;i++) printf("%02x",out[i]); }
    else { kbs_hash256(buf,len,out); for(i=0;i<32;i++) printf("%02x",out[i]); }
    printf("\n"); free(buf); return 0;
}
