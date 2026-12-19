// C23 wcstol/wcstoll/wcstoul/wcstoull accept an optional L"0b"/L"0B" prefix when
// base is 0 or 2; host libcs differ (macOS and glibc before 2.38 reject it).
// Compiled into the VM by src/stdlib/wide.c and emitted verbatim as a native
// build/-m shim text, so both run the same code. Guest calls are renamed to
// __cccc_native_<name>. The wide twin of c23_strtol/runtime.c.
//
// The text includes no headers: the redeclarations below stand in for the
// host <wchar.h> a program that only includes <inttypes.h> never pulled in.

extern long long wcstoll(const __WCHAR_TYPE__ *, __WCHAR_TYPE__ **, int);
extern unsigned long long wcstoull(const __WCHAR_TYPE__ *, __WCHAR_TYPE__ **,
                                   int);

#define __CCCC_WBIN_SPACE(c) ((c) == ' ' || ((c) >= '\t' && (c) <= '\r'))

// Copies nptr without the "0b" after the sign and white space; returns NULL if
// nptr has no such prefix (or on allocation failure).
static inline __WCHAR_TYPE__ *__cccc_wbin_strip(const __WCHAR_TYPE__ *nptr,
                                                int                   base) {
    if (base != 0 && base != 2)
        return 0;
    const __WCHAR_TYPE__ *p = nptr;
    while (__CCCC_WBIN_SPACE(*p))
        p++;
    const __WCHAR_TYPE__ *digits = p;
    if (*digits == '+' || *digits == '-')
        digits++;
    if (!(digits[0] == '0' && (digits[1] == 'b' || digits[1] == 'B') &&
          (digits[2] == '0' || digits[2] == '1')))
        return 0;
    __SIZE_TYPE__ prefix_len = (__SIZE_TYPE__)(digits - nptr);
    __SIZE_TYPE__ rest_len   = 0;
    while (digits[2 + rest_len])
        rest_len++;
    __WCHAR_TYPE__ *tmp = __builtin_malloc(
        (prefix_len + rest_len + 1) * sizeof(__WCHAR_TYPE__));
    if (!tmp)
        return 0;
    __builtin_memcpy(tmp, nptr, prefix_len * sizeof(__WCHAR_TYPE__));
    __builtin_memcpy(tmp + prefix_len, digits + 2,
                     (rest_len + 1) * sizeof(__WCHAR_TYPE__));
    return tmp;
}

static inline long long __cccc_native_wcstoll(const __WCHAR_TYPE__ *nptr,
                                              __WCHAR_TYPE__      **endptr,
                                              int                   base) {
    __WCHAR_TYPE__ *tmp = __cccc_wbin_strip(nptr, base);
    if (!tmp)
        return wcstoll(nptr, endptr, base);
    __WCHAR_TYPE__ *tmp_end;
    long long       result = wcstoll(tmp, &tmp_end, 2);
    if (endptr)
        *endptr = (__WCHAR_TYPE__ *)nptr + (tmp_end - tmp) + 2;
    __builtin_free(tmp);
    return result;
}

static inline unsigned long long
__cccc_native_wcstoull(const __WCHAR_TYPE__ *nptr, __WCHAR_TYPE__ **endptr,
                       int base) {
    __WCHAR_TYPE__ *tmp = __cccc_wbin_strip(nptr, base);
    if (!tmp)
        return wcstoull(nptr, endptr, base);
    __WCHAR_TYPE__    *tmp_end;
    unsigned long long result = wcstoull(tmp, &tmp_end, 2);
    if (endptr)
        *endptr = (__WCHAR_TYPE__ *)nptr + (tmp_end - tmp) + 2;
    __builtin_free(tmp);
    return result;
}

static inline long __cccc_native_wcstol(const __WCHAR_TYPE__ *nptr,
                                        __WCHAR_TYPE__      **endptr,
                                        int                   base) {
    return (long)__cccc_native_wcstoll(nptr, endptr, base);
}

static inline unsigned long __cccc_native_wcstoul(const __WCHAR_TYPE__ *nptr,
                                                  __WCHAR_TYPE__      **endptr,
                                                  int                   base) {
    return (unsigned long)__cccc_native_wcstoull(nptr, endptr, base);
}

static inline __INTMAX_TYPE__
__cccc_native_wcstoimax(const __WCHAR_TYPE__ *nptr, __WCHAR_TYPE__ **endptr,
                        int base) {
    return (__INTMAX_TYPE__)__cccc_native_wcstoll(nptr, endptr, base);
}

static inline __UINTMAX_TYPE__
__cccc_native_wcstoumax(const __WCHAR_TYPE__ *nptr, __WCHAR_TYPE__ **endptr,
                        int base) {
    return (__UINTMAX_TYPE__)__cccc_native_wcstoull(nptr, endptr, base);
}
