// CCCC_FLAGS: -Wall -Wno-unused
// CCCC_REJECT_STDERR: warning:
// Correct calls that -Wall says nothing about.
#include <stdio.h>
#include <stddef.h>
#include <stdint.h>
#include <inttypes.h>
typedef enum { A } En;
bool f(int a, int b) { return a == b; }
bool g(long a) { return a; }
bool h(unsigned a) { return a & 1u; }
int main(void) {
    char b[8]; int n; char w[4]; int v[2]; unsigned u = 1; long l = 1; unsigned long ul = 1; size_t z = 1; ptrdiff_t t = 1; En e = A; bool o = 1; const char *s = "x"; unsigned char uc = 1; int64_t i6 = 1; uint32_t u3 = 1; long double ld = 1; float fl = 1; signed char sc = 1; short sh=1; unsigned long long ull=1; long long ll=1;
    printf("%s\n", "x");
    printf("%s %.3s %*s\n", b, s, 3, s);
    printf("%-5d|%+d|% d|%05d|%'d\n", 1, 2, 3, 4, 5);
    printf("%+.3f %-8.2e %#g %08.3f %a\n", 1.0, fl, 2.0, 3.0, 4.0);
    printf("%x %X %o %u %#x\n", 1, 2, 3, 4, uc);
    printf("%d %d %d\n", e, o, u);
    printf("%ld %lu %lx %lld %llu %zu %td %jd\n", l, ul, l, ll, ull, z, t, (intmax_t)1);
    printf("%p %p\n", (void *)s, v);
    printf("%c %hhd %hd %hhu\n", 'a', sc, sh, uc);
    printf("%" PRId64 " %" PRIu32 "\n", i6, u3);
    printf("%Lf %-.*f\n", ld, 2, 1.0);
    sscanf("1 2", "%*d %d", &n); sscanf("ab", "%3s", w); sscanf("ab", "%3[a-z]", w); sscanf("1", "%d", v); sscanf("7","%u",&u); sscanf("7", "%lf", &(double){0});
    sscanf("7", "%5hhd", &sc);
    fprintf(stdout, "%5.1f%%\n", 2.0); snprintf(b, sizeof b, "%s", w);
    return 42;
}
