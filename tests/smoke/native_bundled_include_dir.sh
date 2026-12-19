# A native build given cccc's own include directory with -I compiles against
# the host's headers, not cccc's copies.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"

cat > prog.c <<'SRC'
#include <errno.h>
#include <inttypes.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

int main(void) {
    struct tm t = {.tm_year = 100, .tm_mday = 1};
    if (timegm(&t) != 946684800)
        return 1;
    char buf[64];
    snprintf(buf, sizeof buf, "%" PRId64, (int64_t)-7);
    if (strcmp(buf, "-7") != 0)
        return 2;
    errno = ERANGE;
    if (errno != ERANGE || SIGINT != 2)
        return 3;
    return 42;
}
SRC

expect_exit 0 "$CCCC" -I "$ROOT/include" -o prog prog.c
expect_exit 42 ./prog
