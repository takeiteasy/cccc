static int __cccc_issignaling_l(long double x) {
#if __LDBL_MANT_DIG__ == 53
    unsigned long long u;
    __builtin_memcpy(&u, &x, sizeof u);
    return (u & 0x7FF8000000000000ULL) == 0x7FF0000000000000ULL && (u & 0x0007FFFFFFFFFFFFULL) != 0;
#elif __LDBL_MANT_DIG__ == 64
    struct { unsigned long long m; unsigned short se; } v = {0, 0};
    __builtin_memcpy(&v, &x, 10);
    return (v.se & 0x7FFF) == 0x7FFF && !(v.m & 0x4000000000000000ULL) && (v.m & 0x3FFFFFFFFFFFFFFFULL) != 0;
#else
    unsigned long long w[2];
    __builtin_memcpy(w, &x, sizeof w);
    return (w[1] & 0x7FFF800000000000ULL) == 0x7FFF000000000000ULL && ((w[1] & 0x00007FFFFFFFFFFFULL) | w[0]) != 0;
#endif
}
