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

// Host-side check of the comptime host-range table: how much of a registered
// data object is left from an address, and that host data is never writable.
// The addresses are never dereferenced.

#include "bytecode.h"
#include "vm_runtime.h"
#include "comptime_policy.h"

#include <stdio.h>

static int failed;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

int main(void) {
    const void *a = (void *)0x100000, *b = (void *)0x200000;
    cccc_comptime_host_range_add(a, 8);
    cccc_comptime_host_range_add(b, 16);

    CHECK(cccc_comptime_host_range_left(a, false) == 8, "start of a");
    CHECK(cccc_comptime_host_range_left((char *)a + 5, false) == 3, "inside a");
    CHECK(cccc_comptime_host_range_left((char *)a + 8, false) == 0, "past a");
    CHECK(cccc_comptime_host_range_left((char *)a - 1, false) == 0, "before a");
    CHECK(cccc_comptime_host_range_left(b, false) == 16, "start of b");
    CHECK(cccc_comptime_host_range_left(a, true) == 0, "a writable");

    cccc_comptime_host_range_add(a, 4);
    CHECK(cccc_comptime_host_range_left(a, false) == 4, "re-add replaces");
    cccc_comptime_host_range_add(NULL, 8);
    cccc_comptime_host_range_add(a, 0);
    CHECK(cccc_comptime_host_range_left(a, false) == 4, "empty add ignored");

    if (failed)
        return 1;
    printf("PASS: comptime host ranges\n");
    return 0;
}
