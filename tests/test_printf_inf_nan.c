// printf spells inf/nan in lowercase (uppercase for F E G A), ignores
// precision and the 0 flag for them, and prints %a exactly.
#include <math.h>
#include <stdio.h>
#include <string.h>

static char buf[64];

#define CHECK(code, expect, ...)                    \
    do {                                            \
        snprintf(buf, sizeof buf, __VA_ARGS__);    \
        if (strcmp(buf, expect) != 0)               \
            return code;                            \
    } while (0)

int main(void) {
    CHECK(1, "inf", "%f", INFINITY);
    CHECK(2, "INF", "%F", INFINITY);
    CHECK(3, "-inf", "%e", -INFINITY);
    CHECK(4, "-INF", "%E", -INFINITY);
    CHECK(5, "inf", "%g", INFINITY);
    CHECK(6, "INF", "%G", INFINITY);
    CHECK(7, "nan", "%f", NAN);
    CHECK(8, "NAN", "%G", NAN);
    CHECK(9, "     inf", "%8f", INFINITY);
    CHECK(10, "NAN     ", "%-8F", NAN);
    CHECK(11, "     inf", "%08f", INFINITY);
    CHECK(12, "+inf", "%+f", INFINITY);
    CHECK(13, "inf", "%.1g", INFINITY);
    CHECK(14, "NAN", "%.2G", NAN);
    CHECK(15, "inf", "%.0e", INFINITY);
    CHECK(16, "inf", "%a", INFINITY);
    CHECK(17, "-INF", "%A", -INFINITY);
    CHECK(18, "0x1p+0", "%a", 1.0);
    CHECK(19, "0x1.999999999999ap-4", "%a", 0.1);
    CHECK(20, "0X1.FFP+7", "%A", 255.5);
    CHECK(21, "0x1.00p+0", "%.2a", 1.0);
    return 42;
}
