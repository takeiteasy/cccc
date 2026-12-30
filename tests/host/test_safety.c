/*
 CCCC: Comprehensive C Compiler Companion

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

// Detector names, the -0..-3 levels and `--safety=` lists (src/core/safety.c).

#include "bytecode.h"
#include "vm_runtime.h"
#include "safety.h"

#include <stdio.h>
#include <string.h>

static int failed = 0;

#define CHECK(cond, ...)                                                       \
    do {                                                                       \
        if (!(cond)) {                                                         \
            fprintf(stderr, "FAIL (%s:%d): ", __FILE__, __LINE__);             \
            fprintf(stderr, __VA_ARGS__);                                      \
            fprintf(stderr, "\n");                                             \
            failed = 1;                                                        \
        }                                                                      \
    } while (0)

static uint32_t named(const char *name) {
    uint32_t bits = 0;
    CHECK(cc_safety_name_bits(name, strlen(name), true, &bits), "'%s' unknown", name);
    return bits;
}

static void test_levels(void) {
    CHECK(cc_safety_level_bits(0) == 0, "level 0 sets nothing");
    uint32_t l1 = cc_safety_level_bits(1), l2 = cc_safety_level_bits(2),
             l3 = cc_safety_level_bits(3);
    CHECK((l1 & l2) == l1 && (l2 & l3) == l2, "levels nest");
    CHECK(l1 & CCCC_VM_HEAP, "level 1 uses the VM heap");
    CHECK((l1 & CCCC_OVERFLOW_CHECKS) && !(l1 & CCCC_BOUNDS_CHECKS),
          "level 1 has overflow checks but not bounds checks");
    CHECK((l2 & CCCC_POINTER_SANITIZER) == CCCC_POINTER_SANITIZER,
          "level 2 has the pointer detectors");
    CHECK(!(l2 & CCCC_UAF_KEEP) && (l3 & CCCC_UAF_KEEP), "uaf-keep is level 3");
    CHECK((l3 & CCCC_SAFETY_DETECTORS) == CCCC_SAFETY_DETECTORS,
          "level 3 has every detector");
}

static void test_names(void) {
    CHECK(named("pointers") == CCCC_POINTER_SANITIZER, "pointers group");
    CHECK(named("stack-canaries") == CCCC_STACK_CANARIES, "hyphen spelling");
    CHECK(named("stack_canaries") == CCCC_STACK_CANARIES, "underscore spelling");
    uint32_t bits = 0;
    CHECK(!cc_safety_name_bits("bound", 5, true, &bits), "prefix is not a name");
    CHECK(!cc_safety_name_bits("bounds ", 7, true, &bits), "length is checked");
    CHECK(named("uaf-keep") == (CCCC_UAF_DETECTION | CCCC_UAF_KEEP),
          "uaf-keep brings uaf");
    CHECK(cc_safety_name_bits("uaf-keep", 8, false, &bits) &&
              bits == CCCC_UAF_KEEP,
          "-uaf-keep leaves uaf on");
}

static void test_list(void) {
    char     bad[64];
    uint32_t flags = CCCC_VM_HEAP | CCCC_MEMORY_LEAK_DETECT, mask = 0;
    CHECK(cc_safety_apply_list("uaf,pointers,-types,-leaks", &flags, &mask, bad,
                               sizeof bad),
          "list applies");
    CHECK(flags == (CCCC_VM_HEAP | CCCC_UAF_DETECTION | CCCC_BOUNDS_CHECKS),
          "flags %#x", flags);
    CHECK(mask == (CCCC_POINTER_SANITIZER | CCCC_MEMORY_LEAK_DETECT), "named bits %#x", mask);

    flags = 0;
    CHECK(!cc_safety_apply_list("uaf,nope,leaks", &flags, NULL, bad,
                                sizeof bad) &&
              !strcmp(bad, "nope"),
          "unknown name reported: '%s'", bad);
    CHECK(!cc_safety_apply_list("uaf,,leaks", &flags, NULL, bad, sizeof bad),
          "an empty item is an error");
}

int main(void) {
    test_levels();
    test_names();
    test_list();
    if (!failed)
        printf("PASS: safety\n");
    return failed;
}
