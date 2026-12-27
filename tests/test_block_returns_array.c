// The inferred result of a block returning an array is a pointer.
static int                     y[2] = {40, 2};
[[gnu::aligned(16)]] static char text[24] = "text";

int main(void) {
    int *(^ints)(void) = ^{ return y; };
    if (ints()[0] + ints()[1] != 42 || sizeof(ints()) != sizeof(int *))
        return 1;
    if (sizeof(^{ return text; }()) != sizeof(char *) || ^{ return text; }()[1] != 'e')
        return 2;
    if (_Generic(^{ return "abc"; }(), char *: 0, default: 1))
        return 3;
    return ^{ return y; }()[0] + 2;
}
