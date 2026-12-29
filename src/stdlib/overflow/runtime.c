// __builtin_{add,sub,mul}_overflow where the host's builtin is no help: clang
// needs __muloti4 for a product over 64 bits, which libgcc lacks, and a
// _BitInt(N) result is kept in a wider type. Compiled into the VM by
// src/core/ops.c and emitted as native shim text, so both run the same code.
//
// op is 0/1/2 for add/sub/mul. An operand is its value sign- or zero-extended
// to 128 bits. The result wraps to `width` bits, is extended again, and its low
// `size` bytes are stored.
static inline int __cccc_native_overflow(int op, unsigned __int128 a,
                                         int a_signed, unsigned __int128 b,
                                         int b_signed, void *result, int size,
                                         int width, int is_unsigned) {
    // Sign and magnitude: a signed and an unsigned operand share no type.
    int neg = a_signed && a >> 127, b_neg = b_signed && b >> 127;
    if (neg)
        a = -a;
    if (b_neg)
        b = -b;
    unsigned __int128 v;
    int               overflow = 0;
    if (op == 2) {
        overflow = __builtin_mul_overflow(a, b, &v);
        neg ^= b_neg;
    } else if (neg == (b_neg ^ op)) {
        overflow = __builtin_add_overflow(a, b, &v);
    } else if (a >= b) {
        v = a - b;
    } else {
        v   = b - a;
        neg = !neg;
    }
    unsigned __int128 half = (unsigned __int128)1 << (width - 1);
    if (is_unsigned)
        overflow |= neg ? v != 0 : (v >> (width - 1)) > 1;
    else
        overflow |= neg ? v > half : v >= half;
    if (neg)
        v = -v;
    v &= half | (half - 1);
    if (!is_unsigned)
        v = (v ^ half) - half;
    __builtin_memcpy(result, &v, (__SIZE_TYPE__)size);
    return overflow;
}
