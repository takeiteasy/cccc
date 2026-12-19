// A pointer to const member does not make the struct const.
struct P { const int *p; };

int main(void) {
    int      x = 1;
    struct P a = {&x};
    struct P b = {0};
    b          = a;
    struct P c = b;
    return c.p == &x ? 42 : 1;
}
