// Weak definitions yield to strong ones from another input, and aliases bind
// to their targets.
// CCCC_FLAGS: tests/fixtures/weak_strong_defs.c
__attribute__((weak)) int picked(void) {
    return 1;
}
__attribute__((weak)) int level = 1;
__attribute__((weak)) int only_weak(void) {
    return 10;
}

static int impl(void) {
    return 7;
}
int aliased(void) __attribute__((alias("impl")));
int chained(void) __attribute__((alias("aliased")));
int (*through_pointer)(void) = aliased;

int        storage = 5;
extern int second_name __attribute__((alias("storage")));
int       *second_address = &second_name;

int main(void) {
    if (picked() != 2 || level != 2)
        return 1;
    if (only_weak() != 10)
        return 2;
    if (aliased() != 7 || chained() != 7 || through_pointer() != 7)
        return 3;
    second_name = 9;
    if (storage != 9 || *second_address != 9)
        return 4;
    return 42;
}
