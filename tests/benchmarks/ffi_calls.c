#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef BENCH_N
#define BENCH_N 1000000
#endif

int main(void) {
    char buf[32];
    long total = 0;
    for (int i = 0; i < BENCH_N; i++) {
        int n  = snprintf(buf, sizeof buf, "%d", i);
        total += (long)strlen(buf) + n;
        total += (long)sqrt((double)i);
    }
    printf("result: %ld\n", total);
    return 42;
}
