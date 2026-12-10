/* Integer division as the VM does it: a zero divisor stops the program, and
   the minimum value divided by -1 wraps. */
extern void exit(int);
static __attribute__((noreturn, unused)) void __cccc_div_by_zero(int mod, long long a) {
    __builtin_printf(mod ? "\n========== MODULO BY ZERO ==========\nAttempted modulo by zero\nOperands: %lld %% 0\n======================================\n"
                         : "\n========== DIVISION BY ZERO ==========\nAttempted division by zero\nOperands: %lld / 0\n======================================\n", a);
    exit(255);
}
#define __CCCC_IDIV(a, b, mod) ({ \
    __auto_type __cccc_x = +(a); \
    __auto_type __cccc_y = +(b); \
    if (__cccc_y == 0) __cccc_div_by_zero(mod, (long long)__cccc_x); \
    (__cccc_y == -1 && (__typeof__(__cccc_y))-1 < 0) \
        ? ((mod) ? (__typeof__(__cccc_x))0 : (__typeof__(__cccc_x))(0 - (unsigned long long)__cccc_x)) \
        : ((mod) ? __cccc_x % __cccc_y : __cccc_x / __cccc_y); })
