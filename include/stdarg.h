/* stdarg.h - variable argument lists for CCCC */

#ifndef __CCCC_STDARG_H
#define __CCCC_STDARG_H

typedef __builtin_va_list va_list;

#if __STDC_VERSION__ >= 202311L
#define va_start(ap, ...) __builtin_va_start(ap __VA_OPT__(, ) __VA_ARGS__)
#else
#define va_start(ap, last) __builtin_va_start(ap, last)
#endif
#define va_arg(ap, type)   __builtin_va_arg(ap, type)
#define va_copy(dest, src) __builtin_va_copy(dest, src)
#define va_end(ap)         __builtin_va_end(ap)

#endif /* __CCCC_STDARG_H */
