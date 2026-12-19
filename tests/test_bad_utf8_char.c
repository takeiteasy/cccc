int main(void) {
    char c = 'ÿ';
    return c == '\xff' ? 42 : 1;
}
