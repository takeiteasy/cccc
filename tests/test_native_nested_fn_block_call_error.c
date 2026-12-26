// CCCC_FLAGS: -o /dev/null
// EXPECT_COMPILE_ERROR
// CCCC_EXPECT_STDERR: a block cannot call nested function 'get'
int main(void) {
    int k = 42;
    int get(void) {
        return k;
    }
    int (^b)(void) = ^{
      return get();
    };
    return b();
}
