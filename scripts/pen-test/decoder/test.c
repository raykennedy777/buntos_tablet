#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdbool.h>
#include <stdint.h>
typedef uint8_t u8; typedef int64_t s64;
#define ARRAY_SIZE(a) ((int)(sizeof(a)/sizeof(*(a))))
#define min(a,b) ((a)<(b)?(a):(b))
#define max(a,b) ((a)>(b)?(a):(b))
#define clamp(v,l,h) min(max(v,l),h)
#include "novatek-nvt-pen.h"
/* in: "<contact id> <time us> <word>", out: the same with the pressure */
int main(void){ struct nvt_pen_decoder d; long id,last=-1; long long t; unsigned w;
 while(scanf("%ld %lld %u",&id,&t,&w)==3){ if(id!=last) nvt_pen_reset(&d); last=id; printf("%ld %lld %d\n",id,t,nvt_pen_decode(&d,w,t)); } }
