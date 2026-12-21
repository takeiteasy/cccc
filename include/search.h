/* search.h - binary trees and linear search; calls reach host libc */

#ifndef __SEARCH_H
#define __SEARCH_H

#ifdef _WIN32
#error "<search.h> needs a POSIX host"
#endif

#include "stddef.h"

#pragma cccc link("c")

typedef enum { preorder, postorder, endorder, leaf } VISIT;

extern void *tsearch(const void *key, void **rootp,
                     int (*compar)(const void *, const void *));
extern void *tfind(const void *key, void *const *rootp,
                   int (*compar)(const void *, const void *));
extern void *tdelete(const void *key, void **rootp,
                     int (*compar)(const void *, const void *));
extern void  twalk(const void *root,
                   void (*action)(const void *, VISIT, int));
extern void *lfind(const void *key, const void *base, size_t *nelp,
                   size_t width, int (*compar)(const void *, const void *));
extern void *lsearch(const void *key, void *base, size_t *nelp, size_t width,
                     int (*compar)(const void *, const void *));

#endif /* __SEARCH_H */
