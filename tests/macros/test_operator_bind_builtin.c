// A program's own spellings for the builtins, without <cccc/operators.h>.
// `<=>` is free to mean something else.

[[cccc::operator("<~>", infix, 100, none)]] __cccc_compare;

[[cccc::operator("<=>", infix, 100, none)]]
static int same_parity(int a, int b) { return (a & 1) == (b & 1); }

_Static_assert((1 <~> 2) == -1);

int main(void) {
    int a = 5, b = 3;
    if ((a <~> b) != 1 || (a <=> b) != 1)
        return 1;
    return __cccc_compare(b, a) == -1 ? 42 : 2;
}
