// VM safety: detector names, the -0..-3 levels and the `--safety=` list.
// One table serves the command line, `#pragma cccc config` and per-test flags.

#include "bytecode.h"
#include "vm_runtime.h"
#include "safety.h"

typedef struct {
    const char *name;
    uint32_t    on;    // set by the name
    uint32_t    off;   // cleared by `-name`
    int         level; // lowest level (-1..-3) that turns it on
} SafetyName;

#define D(name, bits, level) {name, bits, bits, level}
static const SafetyName safety_names[] = {
    D("bounds", CCCC_BOUNDS_CHECKS, 2),
    D("uaf", CCCC_UAF_DETECTION, 2),
    D("types", CCCC_TYPE_CHECKS, 2),
    D("uninit", CCCC_UNINIT_DETECTION, 2),
    D("overflow", CCCC_OVERFLOW_CHECKS, 1),
    D("float-cast", CCCC_FLOAT_CAST_CHECKS, 3),
    D("stack-canaries", CCCC_STACK_CANARIES, 1),
    D("heap-canaries", CCCC_HEAP_CANARIES, 1),
    D("leaks", CCCC_MEMORY_LEAK_DETECT, 1),
    D("dangling", CCCC_DANGLING_DETECT, 3),
    D("alignment", CCCC_ALIGNMENT_CHECKS, 3),
    D("arith", CCCC_INVALID_ARITH, 3),
    D("format", CCCC_FORMAT_STR_CHECKS, 1),
    D("poison", CCCC_MEMORY_POISONING, 2),
    // Modifies uaf, and does nothing without it.
    {"uaf-keep", CCCC_UAF_DETECTION | CCCC_UAF_KEEP, CCCC_UAF_KEEP, 3},
    // A group, not a detector: it has no level of its own.
    D("pointers", CCCC_POINTER_SANITIZER, 0),
};
#undef D

// `a-b` and `a_b` name the same detector; the pragma can only spell the latter.
static bool safety_name_equal(const char *want, const char *s, size_t len) {
    if (strlen(want) != len)
        return false;
    for (size_t i = 0; i < len; i++) {
        char a = want[i], b = s[i];
        if (a != b && !(a == '-' && b == '_'))
            return false;
    }
    return true;
}

bool cc_safety_name_bits(const char *name, size_t len, bool on,
                         uint32_t *bits) {
    for (size_t i = 0; i < sizeof safety_names / sizeof *safety_names; i++) {
        if (safety_name_equal(safety_names[i].name, name, len)) {
            *bits = on ? safety_names[i].on : safety_names[i].off;
            return true;
        }
    }
    return false;
}

uint32_t cc_safety_level_bits(int level) {
    if (level <= 0)
        return 0;
    uint32_t bits = CCCC_VM_HEAP;
    for (size_t i = 0; i < sizeof safety_names / sizeof *safety_names; i++)
        if (safety_names[i].level && safety_names[i].level <= level)
            bits |= safety_names[i].on;
    return bits;
}

bool cc_safety_apply_list(const char *list, uint32_t *flags, uint32_t *named,
                          char *bad, size_t bad_size) {
    const char *p = list;
    while (*p) {
        const char *end = strchr(p, ',');
        size_t      len = end ? (size_t)(end - p) : strlen(p);
        bool        remove = len && *p == '-';
        const char *name   = remove ? p + 1 : p;
        uint32_t    bits;
        if (!cc_safety_name_bits(name, len - remove, !remove, &bits)) {
            snprintf(bad, bad_size, "%.*s", (int)len, p);
            return false;
        }
        if (remove)
            *flags &= ~bits;
        else
            *flags |= bits;
        if (named)
            *named |= bits;
        p = end ? end + 1 : p + len;
    }
    return true;
}
