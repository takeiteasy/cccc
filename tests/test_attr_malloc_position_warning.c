// CCCC_FLAGS: -Wattributes
// CCCC_EXPECT_STDERR: argument 1 of 'by_number' is not a pointer
// CCCC_EXPECT_STDERR: argument 3 of 'by_pointer' is not a pointer
// CCCC_EXPECT_STDERR: argument 0 of 'by_pointer' is not a pointer
void by_number(int);
void by_pointer(void *);
__attribute__((malloc(by_number, 1))) void *a(void);
__attribute__((malloc(by_pointer, 3))) void *b(void);
__attribute__((malloc(by_pointer, 0))) void *c(void);

int main(void) {
    return 42;
}
