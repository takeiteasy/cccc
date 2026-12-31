// _BitInt(N) helpers for 64 < N <= 128, which is also what __int128 is. The VM
// calls them for runtime arithmetic and the constant folder for global
// initializers; both compute on the host's unsigned __int128. A wider
// _BitInt is lowered by a native build instead (src/stdlib/wide_bitint/runtime.c,
// shim text only) and is refused by the VM.
//
// Values are little-endian word arrays whose bits above `width` are zero. A
// result is masked back to `width` after every operation.
#include "bytecode.h"
#include "cccc.h"
#include <math.h>
#include <string.h>

typedef unsigned __int128 u128;
typedef __int128          i128;

// Not through uint64_t *: a packed member is at any address.
static u128 load(const void *p, int words) {
    u128 v = 0;
    memcpy(&v, p, words > 1 ? 16 : 8);
    return v;
}

static void store(void *p, int words, u128 v) {
    memcpy(p, &v, words > 1 ? 16 : 8);
}

static u128 mask(int width) {
    return width >= 128 ? ~(u128)0 : ((u128)1 << width) - 1;
}

static i128 sext(u128 v, int width) {
    if (width >= 128)
        return (i128)v;
    u128 sign = (u128)1 << (width - 1);
    return (i128)(((v & mask(width)) ^ sign) - sign);
}

static void put(uint64_t *dst, int words, int width, u128 v) {
    store(dst, words, v & mask(width));
}

// Masks the top word, whatever the word count: the constant folder also
// builds the wider containers of a _BitInt(N>128) global.
void __cccc_bitint_trunc(uint64_t *dst, int words, int width) {
    if (width & 63)
        dst[words - 1] &= ((uint64_t)1 << (width & 63)) - 1;
}

void __cccc_bitint_add(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width) {
    put(dst, words, width, load(a, words) + load(b, words));
}

void __cccc_bitint_sub(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width) {
    put(dst, words, width, load(a, words) - load(b, words));
}

void __cccc_bitint_mul(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width) {
    put(dst, words, width, load(a, words) * load(b, words));
}

// A zero divisor is undefined; it yields 0 rather than trapping the host.
void __cccc_bitint_udiv(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width) {
    u128 d = load(b, words);
    put(dst, words, width, d ? load(a, words) / d : 0);
}

void __cccc_bitint_umod(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width) {
    u128 d = load(b, words);
    put(dst, words, width, d ? load(a, words) % d : 0);
}

void __cccc_bitint_sdiv(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width) {
    i128 x = sext(load(a, words), width), y = sext(load(b, words), width);
    u128 q = 0;
    if (y == -1)
        q = (u128)0 - (u128)x; // the one quotient that can overflow
    else if (y)
        q = (u128)(x / y);
    put(dst, words, width, q);
}

void __cccc_bitint_smod(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                        int words, int width) {
    i128 x = sext(load(a, words), width), y = sext(load(b, words), width);
    put(dst, words, width, (y == 0 || y == -1) ? 0 : (u128)(x % y));
}

void __cccc_bitint_shl(uint64_t *dst, const uint64_t *a, long long shift,
                       int words, int width) {
    put(dst, words, width,
        shift < 0 || shift >= width ? 0 : load(a, words) << shift);
}

void __cccc_bitint_ushr(uint64_t *dst, const uint64_t *a, long long shift,
                        int words, int width) {
    put(dst, words, width,
        shift < 0 || shift >= width ? 0
                                    : (load(a, words) & mask(width)) >> shift);
}

void __cccc_bitint_sshr(uint64_t *dst, const uint64_t *a, long long shift,
                        int words, int width) {
    if (shift < 0 || shift >= width)
        shift = width - 1;
    put(dst, words, width, (u128)(sext(load(a, words), width) >> shift));
}

// Returns -1, 0 or 1.
long long __cccc_bitint_cmp(const uint64_t *a, const uint64_t *b, int words,
                            int width, int is_signed) {
    if (is_signed) {
        i128 x = sext(load(a, words), width), y = sext(load(b, words), width);
        return x < y ? -1 : x > y;
    }
    u128 x = load(a, words) & mask(width), y = load(b, words) & mask(width);
    return x < y ? -1 : x > y;
}

void __cccc_bitint_from_i64(uint64_t *dst, long long val, int words,
                            int width) {
    put(dst, words, width, (u128)(i128)val);
}

void __cccc_bitint_from_u64(uint64_t *dst, unsigned long long val, int words,
                            int width) {
    put(dst, words, width, val);
}

// Sign- or zero-extends (per is_signed_src) when growing, truncates when
// shrinking.
void __cccc_bitint_extend(uint64_t *dst, const uint64_t *src, int words_src,
                          int width_src, int words_dst, int width_dst,
                          int is_signed_src) {
    u128 v = load(src, words_src);
    put(dst, words_dst, width_dst,
        is_signed_src ? (u128)sext(v, width_src) : v);
}

long long __cccc_bitint_to_i64(const uint64_t *a, int words, int width,
                               int is_signed) {
    (void)words;
    (void)width;
    (void)is_signed;
    return (long long)load(a, 1);
}

// The double comes back as its raw IEEE-754 bit pattern: the VM keeps float
// and integer registers apart.
long long __cccc_bitint_to_double(const uint64_t *a, int words, int width,
                                  int is_signed) {
    u128   v = load(a, words);
    double d = is_signed ? (double)sext(v, width) : (double)(v & mask(width));
    long long bits;
    memcpy(&bits, &d, sizeof bits);
    return bits;
}

void __cccc_bitint_from_double(uint64_t *dst, long long val_bits, int words,
                               int width, int is_signed) {
    double val;
    memcpy(&val, &val_bits, sizeof val);
    u128 max = mask(is_signed ? width - 1 : width);
    u128 v   = 0;
    if (cccc_f64_fits(val, width, !is_signed)) {
        v = (u128)fabs(val);
        v = val < 0 ? (u128)0 - v : v;
    } else {
        feraiseexcept(FE_INVALID);
        if (val > 0)
            v = max;
        else if (val < 0 && is_signed)
            v = ~max;
    }
    put(dst, words, width, v);
}

void __cccc_bitint_and(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width) {
    put(dst, words, width, load(a, words) & load(b, words));
}

void __cccc_bitint_or(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                      int words, int width) {
    put(dst, words, width, load(a, words) | load(b, words));
}

void __cccc_bitint_xor(uint64_t *dst, const uint64_t *a, const uint64_t *b,
                       int words, int width) {
    put(dst, words, width, load(a, words) ^ load(b, words));
}

void __cccc_bitint_not(uint64_t *dst, const uint64_t *a, int words, int width) {
    put(dst, words, width, ~load(a, words));
}

void __cccc_bitint_neg(uint64_t *dst, const uint64_t *a, int words, int width) {
    put(dst, words, width, (u128)0 - load(a, words));
}

// Truth test for boolean contexts, where the value is already masked.
int __cccc_bitint_nonzero(const uint64_t *a, int words) {
    return load(a, words) != 0;
}

// Parses the digits of a wb/uwb literal wider than 64 bits; `base` is
// 2/8/10/16.
void __cccc_bitint_from_str(uint64_t *dst, const char *str, int base, int words,
                            int width) {
    u128 v = 0;
    for (; *str && *str != '\''; str++) {
        int  digit;
        char c = *str;
        if (c >= '0' && c <= '9')
            digit = c - '0';
        else if (c >= 'a' && c <= 'f')
            digit = c - 'a' + 10;
        else if (c >= 'A' && c <= 'F')
            digit = c - 'A' + 10;
        else
            break;
        if (digit >= base)
            break;
        v = v * (unsigned)base + (unsigned)digit;
    }
    put(dst, words, width, v);
}

// A bit-field of a wide _BitInt type is packed at `bit_off` bits into the byte
// at `base`, with no guarantee that the full sizeof(declared type) bytes are
// present, so the field is read and written a byte at a time.

// Reads `width` bits at bit `bit_off`, then sign- or zero-extends (per
// is_signed) through the `words`-word buffer at `dst`.
void __cccc_bitfield_extract(uint64_t *dst, const unsigned char *base,
                             long long bit_off, int width, int words,
                             int is_signed) {
    u128      v         = 0;
    long long byte_idx  = bit_off / 8;
    int       cur_shift = (int)(bit_off % 8);
    int       dst_bit   = 0;
    while (dst_bit < width) {
        int  avail  = 8 - cur_shift;
        int  take   = avail < width - dst_bit ? avail : width - dst_bit;
        u128 chunk  = (base[byte_idx] >> cur_shift) & ((1u << take) - 1);
        v          |= chunk << dst_bit;
        dst_bit    += take;
        cur_shift   = 0;
        byte_idx++;
    }
    store(dst, words, is_signed ? (u128)sext(v, width) : v);
}

// Writes the low `width` bits of the word array `src` into the field, leaving
// the other bits of the spanned bytes intact.
void __cccc_bitfield_insert(unsigned char *base, const uint64_t *src,
                            long long bit_off, int width) {
    long long byte_idx  = bit_off / 8;
    int       cur_shift = (int)(bit_off % 8);
    int       src_bit   = 0;
    while (src_bit < width) {
        int      avail = 8 - cur_shift;
        int      take  = avail < width - src_bit ? avail : width - src_bit;
        unsigned val   = 0;
        for (int i = 0; i < take; i++)
            val |=
                (unsigned)((src[(src_bit + i) >> 6] >> ((src_bit + i) & 63)) &
                           1)
                << i;
        unsigned msk = ((1u << take) - 1) << cur_shift;
        base[byte_idx] =
            (unsigned char)((base[byte_idx] & ~msk) | (val << cur_shift));
        src_bit   += take;
        cur_shift  = 0;
        byte_idx++;
    }
}

// ---------- registration ----------

void register_wide_bitint_functions(VirtualMachine *vm) {
    cc_register_cfunc(vm, "__cccc_bitint_add", (void *)__cccc_bitint_add, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_sub", (void *)__cccc_bitint_sub, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_mul", (void *)__cccc_bitint_mul, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_udiv", (void *)__cccc_bitint_udiv, 5,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_umod", (void *)__cccc_bitint_umod, 5,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_sdiv", (void *)__cccc_bitint_sdiv, 5,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_smod", (void *)__cccc_bitint_smod, 5,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_shl", (void *)__cccc_bitint_shl, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_ushr", (void *)__cccc_bitint_ushr, 5,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_sshr", (void *)__cccc_bitint_sshr, 5,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_cmp", (void *)__cccc_bitint_cmp, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_trunc", (void *)__cccc_bitint_trunc, 3,
                      0);
    cc_register_cfunc(vm, "__cccc_bitint_from_i64",
                      (void *)__cccc_bitint_from_i64, 4, 0);
    cc_register_cfunc(vm, "__cccc_bitint_from_u64",
                      (void *)__cccc_bitint_from_u64, 4, 0);
    cc_register_cfunc(vm, "__cccc_bitint_to_i64", (void *)__cccc_bitint_to_i64,
                      4, 0);
    cc_register_cfunc(vm, "__cccc_bitint_to_double",
                      (void *)__cccc_bitint_to_double, 4, 0);
    cc_register_cfunc(vm, "__cccc_bitint_from_double",
                      (void *)__cccc_bitint_from_double, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_extend", (void *)__cccc_bitint_extend,
                      7, 0);
    cc_register_cfunc(vm, "__cccc_bitint_and", (void *)__cccc_bitint_and, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_or", (void *)__cccc_bitint_or, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_xor", (void *)__cccc_bitint_xor, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitint_not", (void *)__cccc_bitint_not, 4, 0);
    cc_register_cfunc(vm, "__cccc_bitint_neg", (void *)__cccc_bitint_neg, 4, 0);
    cc_register_cfunc(vm, "__cccc_bitint_nonzero",
                      (void *)__cccc_bitint_nonzero, 2, 0);
    cc_register_cfunc(vm, "__cccc_bitint_from_str",
                      (void *)__cccc_bitint_from_str, 5, 0);
    cc_register_cfunc(vm, "__cccc_bitfield_extract",
                      (void *)__cccc_bitfield_extract, 6, 0);
    cc_register_cfunc(vm, "__cccc_bitfield_insert",
                      (void *)__cccc_bitfield_insert, 4, 0);
}
