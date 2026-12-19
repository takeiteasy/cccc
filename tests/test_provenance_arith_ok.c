// CCCC_NATIVE_SKIP: provenance tracking is VM-only
// CCCC_FLAGS: --safety=provenance,arith
// CCCC_REJECT_STDOUT: INVALID POINTER ARITHMETIC
// One past the end is a valid result, and so are subtracting back from it and
// stepping through the object.
int main(void) {
    int  a[4] = {1, 2, 3, 4};
    int *p    = (int *)&a;
    int  s    = 0;
    for (int i = 0; i < 4; i++)
        s += *(p + i);
    int *end  = p + 4;
    int *back = end - 4;
    return end - p == 4 && back == p && s == 10 ? 42 : 1;
}
