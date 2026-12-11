// CCCC_NATIVE_SKIP: -c=native emits the __block variable undeclared in the inner block
// A block, two nested functions and another block reach a __block variable of the outermost function.
int main(void) {
    __block int v = 42;
    int (^b)(void) = ^{
        int g(void) {
            int h(void) {
                int (^c)(void) = ^{
                    return v;
                };
                return c();
            }
            return h();
        }
        return g();
    };
    return b();
}
