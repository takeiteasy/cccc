// VM safety: detector names, the -0..-3 levels and the `--safety=` list.
// One table serves the command line, `#pragma cccc config` and per-test flags.

#include "bytecode.h"
#include "vm_runtime.h"
#include "safety.h"
#include <time.h>

typedef struct {
    const char *name;
    uint32_t    bits;
    int         level; // lowest level (-1..-3) that turns it on
} SafetyName;

static const SafetyName safety_names[] = {
    {"bounds", CCCC_BOUNDS_CHECKS, 2},
    {"uaf", CCCC_UAF_DETECTION, 2},
    {"types", CCCC_TYPE_CHECKS, 2},
    {"uninit", CCCC_UNINIT_DETECTION, 2},
    {"overflow", CCCC_OVERFLOW_CHECKS, 1},
    {"stack-canaries", CCCC_STACK_CANARIES, 1},
    {"heap-canaries", CCCC_HEAP_CANARIES, 1},
    {"leaks", CCCC_MEMORY_LEAK_DETECT, 1},
    {"stack", CCCC_STACK_INSTR, 3},
    {"stack-errors", CCCC_STACK_INSTR_ERRORS, 3},
    {"dangling", CCCC_DANGLING_DETECT, 3},
    {"alignment", CCCC_ALIGNMENT_CHECKS, 3},
    {"provenance", CCCC_PROVENANCE_TRACK, 3},
    {"arith", CCCC_INVALID_ARITH, 3},
    {"format", CCCC_FORMAT_STR_CHECKS, 1},
    {"random-canaries", CCCC_RANDOM_CANARIES, 3},
    {"poison", CCCC_MEMORY_POISONING, 2},
    {"tagging", CCCC_MEMORY_TAGGING, 3},
    {"cfi", CCCC_CFI, 3},
    // A group, not a detector: it has no level of its own.
    {"pointers", CCCC_POINTER_SANITIZER, 0},
};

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

bool cc_safety_name_bits(const char *name, size_t len, uint32_t *bits) {
    for (size_t i = 0; i < sizeof safety_names / sizeof *safety_names; i++) {
        if (safety_name_equal(safety_names[i].name, name, len)) {
            *bits = safety_names[i].bits;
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
            bits |= safety_names[i].bits;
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
        if (!cc_safety_name_bits(name, len - remove, &bits)) {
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

const char *cc_safety_bit_name(uint32_t bit) {
    for (size_t i = 0; i < sizeof safety_names / sizeof *safety_names; i++)
        if (safety_names[i].bits == bit)
            return safety_names[i].name;
    return NULL;
}

// With random-canaries, a canary drawn from the OS once per VM replaces the
// fixed one. Called whenever the flag may have just come on; a canary already
// replaced stays, so blocks armed earlier keep matching.
void cc_safety_seed_canary(VirtualMachine *vm) {
    if (!(vm->flags & CCCC_RANDOM_CANARIES) || vm->stack_canary != STACK_CANARY)
        return;
    long long canary = 0;
    FILE     *f      = fopen("/dev/urandom", "rb");
    if (!f || fread(&canary, sizeof canary, 1, f) != 1)
        canary = STACK_CANARY ^ (long long)time(NULL);
    if (f)
        fclose(f);
    // A zero byte and an 0xFF byte keep a string overflow from forging it.
    canary &= ~0xFF00000000000000LL;
    canary |= 0x00FF000000000000LL;
    vm->stack_canary = canary;
}
