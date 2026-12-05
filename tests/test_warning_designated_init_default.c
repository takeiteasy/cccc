// CCCC_EXPECT_STDERR: positional initialization of field in struct
struct foo {
    int a;
} __attribute__((designated_init));

int main(void) {
    struct foo f = {42};
    return f.a;
}
