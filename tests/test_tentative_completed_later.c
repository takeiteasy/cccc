struct S;
struct S v;
static struct S w;
extern struct T external;
struct S {
    int a;
};

int main(void) {
    return v.a + w.a + 42;
}
