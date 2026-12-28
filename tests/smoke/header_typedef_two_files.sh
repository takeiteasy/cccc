# A typedef of a header's tagless struct in one of two files, in either order.
. "$(dirname "$0")/lib.sh"

cat >h.h <<'EOS'
typedef struct { int a, b; } H;
EOS
cat >one.c <<'EOS'
#include <stdlib.h>
#include "h.h"
int other(div_t, H);
int main(void) { return other(div(80, 2), (H){1, 1}); }
EOS
cat >two.c <<'EOS'
#include <stdlib.h>
#include "h.h"
typedef div_t D;
typedef H G;
int other(D d, G g) { return d.quot + g.a + g.b; }
EOS

for files in "one.c two.c" "two.c one.c"; do
    expect_exit 42 "$CCCC" run $files
    expect_exit 0 "$CCCC" -o both $files
    expect_exit 42 ./both
done
