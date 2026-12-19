// CCCC_REJECT_STDERR: warning|error
#include <stddef.h>

static void take_cp(const char *p) { (void)p; }
static void take_any(void *p) { (void)p; }
static void take_cc(const char *const *p) { (void)p; }

int main(void) {
    int          a    = 0;
    int         *p    = &a;
    const int   *cp   = p;
    volatile int *vp  = p;
    void        *v    = p;
    int         *back = v;
    int          arr[3] = {0};
    int        (*pa)[3] = &arr;
    int        (*pu)[]  = pa;
    const char  *s    = "x";
    const char *const *pcc = &s;
    char        *m    = NULL;
    int r = 0;
    r += (p == cp) + (cp == p) + (p == v) + (p == NULL) + (p == 0);
    r += (pa == (void *)pu) + (arr == p) + (vp == p) + (back == p);
    r += (pcc == &s);
    take_cp(m);
    take_any(&a);
    take_cc(pcc);
    return r > 0 ? 42 : 41;
}
