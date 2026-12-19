// CCCC_FLAGS: --std=c17
// CCCC_REJECT_STDERR: incompatible pointer
// The address of a function is a plain function pointer, and `()` matches a
// prototype.
static int add(int a, int b) { return a + b; }

typedef int (*fn)(int, int);

int main(void) {
    fn   a = &add;
    int (*any)() = add;
    if (_Generic(&add, fn: 1, default: 0) != 1)
        return 1;
    return a(20, 1) + any(20, 1);
}
