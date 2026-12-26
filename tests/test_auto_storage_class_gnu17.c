// CCCC_FLAGS: --std=gnu17
// Before C23 `auto` is always a storage class.
int main(void) {
    auto int x = 40;
    auto     y = 2;
    return x + y;
}
