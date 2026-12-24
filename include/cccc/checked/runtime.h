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

// The runtime helpers of checked pointers. Part of <cccc/checked.h>.

#ifndef __CCCC_CHECKED_RUNTIME_H
#define __CCCC_CHECKED_RUNTIME_H

// The runtime half, part of the checked program. Weak, so every input that
// includes this can define it.
#pragma cccc emit begin
extern int dprintf(int, const char *, ...);
extern void exit(int);

#pragma cccc emit end
// At a REPL prompt a failed check ends the line, not the session.
#ifdef __CCCC_REPL__
#pragma cccc emit begin
[[gnu::weak]]
void __cccc_bounds_stop(void) {
    __builtin_trap();
}
#pragma cccc emit end
#else
#pragma cccc emit begin
[[gnu::weak]]
void __cccc_bounds_stop(void) {
    exit(255);
}
#pragma cccc emit end
#endif
#pragma cccc emit begin
[[gnu::weak]]
void __cccc_bounds_fail(const char *what, const void *p,
                               unsigned long size, const void *lo,
                               const void *hi) {
    dprintf(2,
            "\n========== CHECKED BOUNDS VIOLATION ==========\n"
            "%s\n"
            "Address: %p\n"
            "Access size: %lu bytes\n"
            "Declared bounds: [%p, %p)\n"
            "==============================================\n",
            what, p, size, lo, hi);
    __cccc_bounds_stop();
}

[[gnu::weak]]
void *__cccc_check_bounds(const void *p, const void *lo,
                                 const void *hi, unsigned long size) {
    const char *at = (const char *)p, *first = (const char *)lo,
               *end = (const char *)hi;
    if (!at || at < first || at > end || (unsigned long)(end - at) < size)
        __cccc_bounds_fail("Checked-pointer access out of declared bounds", p,
                           size, lo, hi);
    return (void *)p;
}

// Where a row of a checked array ends: no later than the array [first, last)
// does, or at `lo`, leaving nothing to access, if it starts outside it.
// `first > last` is no array to ask.
[[gnu::weak]]
const void *__cccc_row_clip(const void *lo, const void *hi, const void *first,
                            const void *last) {
    const char *at = (const char *)lo;
    if (!at || !first) // a row of a null pointer
        return lo;
    if ((const char *)first <= (const char *)last) {
        if (at < (const char *)first || at >= (const char *)last)
            return lo;
        if ((const char *)hi > (const char *)last)
            return last;
    }
    return hi;
}

// Narrows the range a pointer to arrays was given to the row [row, past),
// whose last `slot` bytes are a terminator. No range stays no range.
[[gnu::weak]]
void __cccc_row_within(const char **lo, const char **hi, const char **end,
                       const void *row, const void *past, unsigned long slot) {
    if (*lo > *hi)
        return;
    const char *from = (const char *)row, *read = (const char *)past,
               *to = read - slot;
    if (from < *lo)
        from = *lo;
    if (to > *hi)
        to = *hi;
    if (read > *end)
        read = *end;
    if (!row || to < from)
        from = to = read = *lo;
    *lo  = from;
    *hi  = to;
    *end = read;
}

// `base + count * elem`, refusing a count that leaves the address space.
[[gnu::weak]]
const void *__cccc_bounds_end(const void *base, long long count,
                                     unsigned long elem) {
    // TODO(#402): -2 does not see the builtin write `bytes`, hence the zero.
    unsigned long bytes = 0;
    if (count < 0 || __builtin_mul_overflow(count, elem, &bytes) ||
        (unsigned long)base + bytes < (unsigned long)base)
        __cccc_bounds_fail("Checked-pointer bounds are not a valid range", base,
                           elem, base, base);
    return (const char *)base + bytes;
}

// An access at `p` through a pointer to `count` elements at `base`: one call
// unless it fails, when the two above say how.
[[gnu::weak]]
void *__cccc_check_count(const void *p, const void *base, long long count,
                         unsigned long elem, unsigned long size) {
    // TODO(#402): -2 does not see the builtin write `bytes`, hence the zero.
    unsigned long bytes = 0, from = (unsigned long)base,
                  past = (unsigned long)p - from;
    if (!p || count < 0 || __builtin_mul_overflow(count, elem, &bytes) ||
        from + bytes < from || (unsigned long)p < from || past > bytes ||
        bytes - past < size)
        return __cccc_check_bounds(p, base,
                                   __cccc_bounds_end(base, count, elem), size);
    return (void *)p;
}

// The range a plain local took from a checked pointer. `lo > hi` means it
// holds some other pointer, which is not checked.
[[gnu::weak]]
void *__cccc_check_copy(const void *p, const void *lo, const void *hi,
                        unsigned long size) {
    if ((const char *)lo > (const char *)hi)
        return (void *)p;
    return __cccc_check_bounds(p, lo, hi, size);
}

// Copying a pointer is not an access, so a range that is not one does not trap
// here: its end is NULL, and __cccc_copy_hi keeps it empty.
[[gnu::weak]]
const void *__cccc_copy_end(const void *base, long long count,
                            unsigned long elem) {
    unsigned long bytes = 0;
    if (count < 0 || __builtin_mul_overflow(count, elem, &bytes) ||
        (unsigned long)base + bytes < (unsigned long)base)
        return 0;
    return (const char *)base + bytes;
}

// `past` bytes beyond `hi`, or `lo` itself when [lo, hi) is not a range.
[[gnu::weak]]
const void *__cccc_copy_hi(const void *lo, const void *hi,
                           unsigned long past) {
    if (!hi || (const char *)hi < (const char *)lo)
        return lo;
    return (const char *)hi + past;
}

// Whether there is anything to compare: a null pointer claims nothing, and
// `slo > shi` is a source of unknown range, which `required` refuses.
[[gnu::weak]]
int __cccc_check_wanted(const void *slo, const void *shi, const void *value,
                        int required) {
    if (!value)
        return 0;
    if ((const char *)slo <= (const char *)shi)
        return 1;
    if (required)
        __cccc_bounds_fail("Checked-pointer source has no bounds", value, 0,
                           value, value);
    return 0;
}

// The range [tlo, thi), readable to `tend`, lies inside the source's.
[[gnu::weak]]
void __cccc_check_range(const void *slo, const void *shi, const void *send,
                        const void *tlo, const void *thi, const void *tend) {
    if ((const char *)tend <= (const char *)tlo)
        return;
    if ((const char *)tlo < (const char *)slo ||
        (const char *)thi > (const char *)shi ||
        (const char *)tend > (const char *)send)
        __cccc_bounds_fail("Checked-pointer bounds exceed the source's", tlo,
                           (const char *)tend - (const char *)tlo, slo, send);
}

[[gnu::weak]]
int __cccc_is_null(const char *element, unsigned long size) {
    for (unsigned long i = 0; i < size; i++)
        if (element[i])
            return 0;
    return 1;
}

// How far an unbounded string has been read: [from, to) holds no null element.
// None if `from` is NULL.
struct __cccc_scan {
    const char   *from, *to;
    unsigned long elem;
};

// An ntarray with no bounds is readable up to its first null element. Scans
// from `p`, or from where `scan` left off, to the element the access at `at`
// ends in. `own` asks that element not to be null either, as an update in place
// needs.
[[gnu::weak]]
void *__cccc_check_string(const void *at, const void *p, unsigned long size,
                          unsigned long elem, struct __cccc_scan *scan,
                          int own) {
    const char *first = (const char *)p, *a = (const char *)at;
    if (!first || a < first)
        __cccc_bounds_fail("Checked-pointer access out of declared bounds", at,
                           size, p, p);
    const char *base = first, *seen = first;
    if (scan && scan->from && scan->from <= first && first <= scan->to) {
        base = scan->from;
        seen = scan->to;
    }
    const char *stop = own ? a + size : a + size - elem + 1;
    while (seen < stop) {
        if (__cccc_is_null(seen, elem)) {
            // The terminator may be read, but not passed.
            if (!own && seen >= first && a + size <= seen + elem)
                break;
            __cccc_bounds_fail("Checked-pointer access out of declared bounds",
                               at, size, p, seen + elem);
        }
        seen += elem;
    }
    if (own && __cccc_is_null(first + (a - first) / elem * elem, elem))
        __cccc_bounds_fail("Checked-pointer access out of declared bounds", at,
                           size, p, a);
    if (scan)
        *scan = (struct __cccc_scan){base, seen, elem};
    return (void *)at;
}

// The range of such a string as the source of a comparison: up to its null,
// which `end` is past, as is `hi` where the target may take it. Scans no
// further than `need`, where the comparison stops. An `elem` of 0 is no string,
// which leaves the range as it was.
[[gnu::weak]]
void __cccc_string_range(const char *s, long elem, const char *need,
                         struct __cccc_scan *scan, const char **lo,
                         const char **hi, const char **end, int ends) {
    if (!elem || !s)
        return;
    const char *base = s, *at = s;
    if (scan && scan->from && scan->from <= s && s <= scan->to) {
        base = scan->from;
        at   = scan->to;
    }
    const char *past = at;
    while (at < need) {
        if (__cccc_is_null(at, elem)) {
            past = at + elem;
            break;
        }
        at += elem;
        past = at;
    }
    *lo  = s;
    *hi  = ends ? past : at;
    *end = past;
    if (scan)
        *scan = (struct __cccc_scan){base, at, elem};
}

// Where a store through such a pointer may reach: not into its terminator.
[[gnu::weak]]
const void *__cccc_string_end(const void *at, const void *p,
                              unsigned long size, unsigned long elem) {
    const char *first = (const char *)p, *a = (const char *)at;
    const char *last  = first + (a - first + size - 1) / elem * elem;
    return __cccc_is_null(last, elem) ? a : a + size;
}

// A null among the `size` bytes just stored at `at` ends the scans it is in.
[[gnu::weak]]
void __cccc_scans_cut(struct __cccc_scan *scan, int count, const void *at,
                      unsigned long size) {
    const char *a = (const char *)at;
    for (int i = 0; i < count; i++, scan++) {
        if (!scan->from || a >= scan->to || a + size <= scan->from)
            continue;
        const char *next = scan->from;
        if (a > next)
            next += (a - next) / scan->elem * scan->elem;
        for (; next < scan->to && next < a + size; next += scan->elem)
            if (__cccc_is_null(next, scan->elem)) {
                scan->to = next;
                break;
            }
    }
}

// [lo, hi) is about to be written, so nothing is known from there on.
[[gnu::weak]]
void __cccc_scans_write(struct __cccc_scan *scan, int count, const void *lo,
                        const void *hi) {
    const char *a = (const char *)lo;
    for (int i = 0; i < count; i++, scan++) {
        if (!scan->from || a >= scan->to || (const char *)hi <= scan->from)
            continue;
        if (a <= scan->from)
            scan->from = 0;
        else
            scan->to = scan->from + (a - scan->from) / scan->elem * scan->elem;
    }
}

[[gnu::weak]]
void __cccc_scans_forget(struct __cccc_scan *scan, int count) {
    for (int i = 0; i < count; i++)
        scan[i].from = 0;
}

[[gnu::weak]]
void __cccc_dynamic_fail(void) {
    dprintf(2, "\n========== CHECKED DYNAMIC_CHECK FAILED ==========\n");
    __cccc_bounds_stop();
}

// The bounds casts: the attributes on the result are the range claimed. The
// pass checks a `dyn` one against the range of what it is given.
[[gnu::weak]]
void * @array @byte_count(n) __cccc_assume_bytes(const void *p, long long n) {
    return (void *)p;
}

[[gnu::weak]]
void * @array @bounds(lo, hi)
__cccc_assume_range(const void *p, const void *lo, const void *hi) {
    return (void *)p;
}

[[gnu::weak]]
void * @array @byte_count(n) __cccc_dyn_bytes(const void *p, long long n) {
    return (void *)p;
}

[[gnu::weak]]
void * @array @bounds(lo, hi)
__cccc_dyn_range(const void *p, const void *lo, const void *hi) {
    return (void *)p;
}

[[gnu::weak]]
void __cccc_check_terminator(const void *p, unsigned long size,
                                    const void *terminator, int nonzero) {
    if (nonzero && (const char *)p + size > (const char *)terminator) {
        dprintf(2,
                "\n========== CHECKED TERMINATOR VIOLATION ==========\n"
                "Non-null store into a [[cccc::ntarray]] terminator slot\n"
                "Address: %p\n"
                "==================================================\n",
                p);
        __cccc_bounds_stop();
    }
}

// Lengths for the libc bounds. A product too large to be a length is -1, which
// is no range.
[[gnu::weak]]
long long __cccc_libc_mul(unsigned long a, unsigned long b) {
    unsigned long bytes = 0;
    if (__builtin_mul_overflow(a, b, &bytes) || bytes > 0x7fffffffffffffffUL)
        return -1;
    return (long long)bytes;
}

[[gnu::weak]]
unsigned long __cccc_libc_strnlen(const char *s, unsigned long n) {
    unsigned long len = 0;
    while (len < n && s[len])
        len++;
    return len;
}

[[gnu::weak]]
unsigned long __cccc_libc_wcslen(const int *s) {
    unsigned long len = 0;
    while (s[len])
        len++;
    return len;
}
#pragma cccc emit end

#endif // __CCCC_CHECKED_RUNTIME_H
