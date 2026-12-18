// <stdint.h> and <inttypes.h>: least and fast types, widths, and the PRI and
// SCN macros for every typedef.
#include <inttypes.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define SAME(a, T) _Generic((a), T: 1, default: 0)

int main(void) {
    if (!SAME(INT64_C(1), int64_t) || !SAME(UINT64_C(1), uint64_t) ||
        !SAME(INTMAX_C(1), intmax_t) || !SAME(UINTMAX_C(1), uintmax_t))
        return 1;
    if (!SAME(INT32_MIN, int) || INT32_WIDTH != 32 || INT_FAST16_WIDTH != (int)(sizeof(int_fast16_t) * 8))
        return 2;
    if (sizeof(int_least8_t) != 1 || sizeof(int_least64_t) != 8 || sizeof(uint_fast8_t) != 1)
        return 3;
    if (INT_FAST16_MAX != (int_fast16_t)INT_FAST16_MAX || UINT_FAST32_MAX < 0xffffffffu)
        return 4;

    char buf[128];
    snprintf(buf, sizeof buf, "%" PRId64 " %" PRIuFAST16 " %" PRIxLEAST8 " %" PRIdMAX " %" PRIX32,
             (int64_t)-5, (uint_fast16_t)65535, (uint_least8_t)0xab, (intmax_t)-9, (uint32_t)0xbeef);
    if (strcmp(buf, "-5 65535 ab -9 BEEF") != 0)
        return 5;
    if (strcmp(PRIb8, "hhb") != 0 || strcmp(PRIB16, "hB") != 0 || strcmp(SCNb32, "b") != 0)
        return 6;

    int64_t        a;
    uint_fast16_t  b;
    int_least8_t   c;
    if (sscanf("-77 4660 -3", "%" SCNd64 " %" SCNuFAST16 " %" SCNdLEAST8, &a, &b, &c) != 3)
        return 7;
    if (a != -77 || b != 4660 || c != -3)
        return 8;

    if (imaxabs(-12) != 12)
        return 9;
    imaxdiv_t d = imaxdiv(-17, 5);
    if (d.quot != -3 || d.rem != -2)
        return 10;
    char *end;
    if (strtoimax("-123x", &end, 10) != -123 || *end != 'x' || strtoumax("ff", NULL, 16) != 255)
        return 11;
    wchar_t *wend;
    if (wcstoimax(L"-123x", &wend, 10) != -123 || *wend != L'x' || wcstoumax(L"ff", NULL, 16) != 255)
        return 12;
    return 42;
}
