// A struct with a const member is initialized member by member in native output.
typedef const int CI;

struct S {
    const int a;
    int       b;
};
struct B {
    const int a : 3;
    int       b;
};
struct N {
    struct {
        const int x;
    } in;
    const int arr[2];
    CI        t;
};
union U {
    const int a;
    float     f;
};

static int sum(const struct S *p) {
    return p->a + p->b;
}

int main(void) {
    struct S    s = {1, 2};
    struct S    d = {.b = 3, .a = 4};
    struct S    c = s;
    struct B    bf = {1, 2};
    struct N    n  = {{3}, {4, 5}, 6};
    union U     u  = {7};
    static struct S g = {5, 6};

    if (sum(&(struct S){1, 2}) != 3)
        return 1;
    if (s.a + s.b != 3 || d.a != 4 || d.b != 3 || c.a != 1 || c.b != 2)
        return 2;
    if (bf.a + bf.b != 3)
        return 3;
    if (n.in.x + n.arr[0] + n.arr[1] + n.t != 18)
        return 4;
    if (u.a != 7 || g.a + g.b != 11)
        return 5;
    return 42;
}
