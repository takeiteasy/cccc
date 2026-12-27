// CCCC_VM_SKIP: _BitInt over 128 bits is native only
// Comparisons of _BitInt values wider than 128 bits, checked by subtraction.
typedef _BitInt(200) wide;

int main(void) {
    wide big      = (wide)1 << 150;
    wide values[] = {-big - 1, -big, -8, -5, -1, 0, 1, 7, big, big + 1};
    int  n        = sizeof values / sizeof values[0];
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            wide a = values[i], b = values[j];
            if ((a < b) != (i < j) || (a <= b) != (i <= j) || (a > b) != (i > j) ||
                (a >= b) != (i >= j) || (a == b) != (i == j) || (a != b) != (i != j))
                return 1;
        }
    unsigned _BitInt(200) top = -1, one = 1;
    if (top < one || !(one < top))
        return 2;
    return 42;
}
