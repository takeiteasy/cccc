// Comptime code names a global whatever follows its declarator (an attribute,
// an asm label, a further declarator) and however alignment is spelled.
#pragma cccc comptime include <cccc/reflection.h>
alignas(16) int with_alignas = 1;
int             gnu_attr __attribute__((aligned(16))) = 2;
int             std_attr [[gnu::aligned(16)]] = 3;
int             asm_label __asm__("asm_label_sym") = 4;
int             first __attribute__((unused)) = 5, second = 6;
int            *ptr_attr __attribute__((unused)) = &gnu_attr;
int             arr_attr[4] __attribute__((aligned(16))) = {1, 2, 3, 4};
static int      static_attr __attribute__((unused)) = 7;
int             proto_attr(void) __attribute__((noinline));
int             proto_attr(void) { return 8; }

[[cccc::comptime]]
void gen(void) {
    Obj *fn = MakeFunction("sum", GetType("int"));
    WithFn(fn) {
        FnSetBody(fn, Quote("return with_alignas + gnu_attr + std_attr + "
                            "asm_label + first + second + *ptr_attr + "
                            "arr_attr[3] + static_attr + proto_attr();"));
    }
}
gen();

int main(void) {
    return sum() == 1 + 2 + 3 + 4 + 5 + 6 + 2 + 4 + 7 + 8 ? 42 : 1;
}
