// The lengths @owned and @content take, and where @content may be written.
#include <cccc/ownership.h>
#include <cccc/testing.h>
#include <stddef.h>

typedef enum { ONE = 1 } Count;

struct Accepted {
    char       *text @owned;
    const char *name @content;
    int        *v @owned(n);
    const int  *w @content(m);
    long       *x @owned(few);
    size_t      n;
    int         m : 5;
    Count       few;
};

@test void accepted(void) {
    int             v[2] = {1, 2};
    struct Accepted a    = {.v = v, .n = 2, .w = v, .m = 1, .few = ONE};
    AssertEq(a.v[a.n - 1], 2);
}
