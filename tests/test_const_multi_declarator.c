// Every declarator of a declaration may initialize a const object.
struct S {
    const int a;
    int       b;
};

int main(void) {
    const int a = 1, b = 2, c[2] = {3, 4};
    const int *p = &a, *const q = &b;
    constexpr int k = 5, m = 6;
    auto x = 7, y = 8;
    struct S s = {1, 2}, t = {.b = 3, .a = 4};
    const struct S u = {5, 6}, v = u;
    int n = 0;
    for (const int i = 1, j = 2; n < 1; n++)
        n += i + j - 3;
    if (a + b + c[0] + c[1] != 10 || *p != 1 || *q != 2)
        return 1;
    if (k + m != 11 || x + y != 15)
        return 2;
    if (s.a + s.b != 3 || t.a + t.b != 7 || u.a + v.b != 11)
        return 3;
    return 42;
}
