// EXPECT_COMPILE_ERROR
// CCCC_NATIVE_SKIP: the refusal is the VM's
// CCCC_EXPECT_STDERR: passing a vector by value is not supported in the VM; build natively
typedef int i4 __attribute__((vector_size(16)));

// A declaration and an uncalled static function are no use of it.
i4               declared(i4 a);
static inline i4 uncalled(i4 a) { return declared(a); }

static int first(i4 a) { return a[0]; }

int main(void) {
    return first((i4){42});
}
