// CCCC_FLAGS: --std=gnu17
int get(int x) {
    return x - 1;
}

int main(void) {
    auto int get(int);
    int r = get(42);
    int get(int x) {
        return x;
    }
    return r;
}
