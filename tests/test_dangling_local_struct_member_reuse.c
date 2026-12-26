// CCCC_FLAGS: -3
// live()'s struct reuses the stack address of dead()'s, whose address escaped.
// Accessing a member of a live local is never reported.
typedef struct {
    long a;
    long b;
    long c;
} S;

void use(S *p) {
    p->a = 1;
}

static int dead(void) {
    S s = {0, 0, 0};
    use(&s);
    return (int)s.a;
}

static int live(void) {
    S t;
    t.a = 5;
    t.b = 6;
    return (int)(t.a + t.b);
}

int main(void) {
    if (dead() != 1)
        return 1;
    if (live() != 11)
        return 2;
    return 42;
}
