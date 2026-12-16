// CCCC_FLAGS: -fno-preprocess
static const char joined[] = "a"
                             "b";

int main(void) {
    int n = 40;
    if (sizeof(joined) != 3 || 'a' != 97)
        return 1;
    return n + 2;
}
