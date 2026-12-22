/*
 CCCC: Comprehensiev C Compensation Compiler

 Copyright (C) 2025 George Watson

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <https://www.gnu.org/licenses/>.
*/

// Bounds for libc functions. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_LIBC_H
#define __CCCC_CHECKED_LIBC_H

// The pass looks a call up here by name, and takes the bounds where the program
// declares none of its own. Pointer parameters are named `__cccc_*`, which
// keeps the attribute handlers off them; wide strings are spelled `int`, which
// is as wide as wchar_t. A function that may stop early has no row.
#pragma cccc emit begin
// Stands in for va_list, which is as large.
struct __cccc_libc_va {
    long long words[8];
};

// ---- Raw memory ------------------------------------------------------------
void *__cccc_libc_memcpy(void * @array @byte_count(n) __cccc_d,
                         const void * @array @byte_count(n) __cccc_s,
                         unsigned long n);
void *__cccc_libc_memmove(void * @array @byte_count(n) __cccc_d,
                          const void * @array @byte_count(n) __cccc_s,
                          unsigned long n);
void *__cccc_libc_memset(void * @array @byte_count(n) __cccc_d, int c,
                         unsigned long n);
void *__cccc_libc_memset_explicit(void * @array @byte_count(n) __cccc_d, int c,
                                  unsigned long n);
int *__cccc_libc_wmemcpy(int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
                         const int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_s,
                         unsigned long n);
int *__cccc_libc_wmemmove(int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
                          const int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_s,
                          unsigned long n);
int *__cccc_libc_wmemset(int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
                         int c, unsigned long n);
unsigned long __cccc_libc_fread(
    void * @array @byte_count(__cccc_libc_mul(size, nmemb)) __cccc_p,
    unsigned long size, unsigned long nmemb, void *__cccc_f);
unsigned long __cccc_libc_fwrite(
    const void * @array @byte_count(__cccc_libc_mul(size, nmemb)) __cccc_p,
    unsigned long size, unsigned long nmemb, void *__cccc_f);
long __cccc_libc_read(int fd, void * @array @byte_count(n) __cccc_p,
                      unsigned long n);
long __cccc_libc_write(int fd, const void * @array @byte_count(n) __cccc_p,
                       unsigned long n);
long __cccc_libc_pread(int fd, void * @array @byte_count(n) __cccc_p,
                       unsigned long n, long offset);
long __cccc_libc_pwrite(int fd, const void * @array @byte_count(n) __cccc_p,
                        unsigned long n, long offset);
void __cccc_libc_qsort(
    void * @array @byte_count(__cccc_libc_mul(nmemb, size)) __cccc_p,
    unsigned long nmemb, unsigned long size,
    int (*__cccc_compare)(const void *, const void *));

// ---- Strings, as long as the length given -----------------------------------
char *__cccc_libc_strncpy(char * @array @byte_count(n) __cccc_d,
                          const char *__cccc_s, unsigned long n);
int *__cccc_libc_wcsncpy(int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
                         const int *__cccc_s, unsigned long n);
unsigned long __cccc_libc_strxfrm(char * @array @byte_count(n) __cccc_d,
                                  const char *__cccc_s, unsigned long n);
int __cccc_libc_snprintf(char * @array @byte_count(n) __cccc_d, unsigned long n,
                         const char *__cccc_f, ...);
int __cccc_libc_vsnprintf(char * @array @byte_count(n) __cccc_d, unsigned long n,
                          const char *__cccc_f, struct __cccc_libc_va args);
int __cccc_libc_swprintf(int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
                         unsigned long n, const int *__cccc_f, ...);
int __cccc_libc_vswprintf(int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
                          unsigned long n, const int *__cccc_f,
                          struct __cccc_libc_va args);
char *__cccc_libc_fgets(char * @array @byte_count(n) __cccc_d, int n,
                        void *__cccc_f);
int *__cccc_libc_fgetws(int * @array @byte_count(n * 4L) __cccc_d, int n,
                        void *__cccc_f);
unsigned long __cccc_libc_strftime(char * @array @byte_count(n) __cccc_d,
                                   unsigned long n, const char *__cccc_f,
                                   const void *__cccc_t);
unsigned long __cccc_libc_mbstowcs(
    int * @array @byte_count(__cccc_libc_mul(n, 4)) __cccc_d,
    const char *__cccc_s, unsigned long n);
unsigned long __cccc_libc_wcstombs(char * @array @byte_count(n) __cccc_d,
                                   const int *__cccc_s, unsigned long n);
char *__cccc_libc_getcwd(char * @array @byte_count(n) __cccc_d, unsigned long n);
long __cccc_libc_readlink(const char *__cccc_path,
                          char * @array @byte_count(n) __cccc_d, unsigned long n);
int __cccc_libc_gethostname(char * @array @byte_count(n) __cccc_d,
                            unsigned long n);

// ---- Strings, with the length worked out ------------------------------------
char *__cccc_libc_strcpy(
    char * @array @byte_count(__builtin_strlen(__cccc_s) + 1) __cccc_d,
    const char *__cccc_s);
char *__cccc_libc_strcat(
    char * @array @byte_count(__builtin_strlen(__cccc_d) +
                              __builtin_strlen(__cccc_s) + 1) __cccc_d,
    const char *__cccc_s);
char *__cccc_libc_strncat(
    char * @array @byte_count(__builtin_strlen(__cccc_d) +
                              __cccc_libc_strnlen(__cccc_s, n) + 1) __cccc_d,
    const char *__cccc_s, unsigned long n);
int *__cccc_libc_wcscpy(
    int * @array @byte_count((__cccc_libc_wcslen(__cccc_s) + 1) * 4) __cccc_d,
    const int *__cccc_s);
int *__cccc_libc_wcscat(
    int * @array @byte_count((__cccc_libc_wcslen(__cccc_d) +
                              __cccc_libc_wcslen(__cccc_s) + 1) * 4) __cccc_d,
    const int *__cccc_s);
#pragma cccc emit end

#endif // __CCCC_CHECKED_LIBC_H
