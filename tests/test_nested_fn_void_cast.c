// `(void)f;` on a nested function uses no pointer.
int main(void) {
    int get(void) {
        return 42;
    }
    (void)get;
    return get();
}
