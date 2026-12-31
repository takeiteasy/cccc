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

// The builtin registry: every `__builtin_*`, `__atomic_*` and
// `__c11_atomic_*` name the parser accepts by itself, read by __has_builtin.
// The libm family is answered by its own table in parse_decl.c.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

// Sorted by strcmp; tests/host/test_builtin_list.c checks it against the
// parser.
static const BuiltinDef builtins[] = {
    {"__atomic_compare_exchange"},
    {"__atomic_compare_exchange_n"},
    {"__atomic_exchange"},
    {"__atomic_exchange_n"},
    {"__atomic_fetch_add"},
    {"__atomic_fetch_and"},
    {"__atomic_fetch_or"},
    {"__atomic_fetch_sub"},
    {"__atomic_fetch_xor"},
    {"__atomic_load"},
    {"__atomic_load_n"},
    {"__atomic_signal_fence"},
    {"__atomic_store"},
    {"__atomic_store_n"},
    {"__atomic_thread_fence"},
    {"__builtin_add_overflow"},
    {"__builtin_alloca"},
    {"__builtin_alloca_with_align"},
    {"__builtin_assume"},
    {"__builtin_atomic_load"},
    {"__builtin_atomic_signal_fence"},
    {"__builtin_atomic_store"},
    {"__builtin_atomic_thread_fence"},
    {"__builtin_bswap16"},
    {"__builtin_bswap32"},
    {"__builtin_bswap64"},
    {"__builtin_choose_expr"},
    {"__builtin_classify_type"},
    {"__builtin_clz"},
    {"__builtin_clzll"},
    {"__builtin_compare_and_swap"},
    {"__builtin_constant_p"},
    {"__builtin_convertvector", .native_only = true},
    {"__builtin_ctz"},
    {"__builtin_ctzll"},
    {"__builtin_dynamic_object_size"},
    {"__builtin_expect"},
    {"__builtin_ffs"},
    {"__builtin_ffsll"},
    {"__builtin_fpclassify"},
    {"__builtin_frame_address"},
    {"__builtin_free"},
    {"__builtin_huge_val"},
    {"__builtin_huge_valf"},
    {"__builtin_huge_vall"},
    {"__builtin_inf"},
    {"__builtin_inff"},
    {"__builtin_infl"},
    {"__builtin_iseqsig"},
    {"__builtin_isfinite"},
    {"__builtin_isinf"},
    {"__builtin_isnan"},
    {"__builtin_isnormal"},
    {"__builtin_issignaling"},
    {"__builtin_malloc"},
    {"__builtin_memcmp"},
    {"__builtin_memcpy"},
    {"__builtin_memmove"},
    {"__builtin_memset"},
    {"__builtin_mul_overflow"},
    {"__builtin_nan"},
    {"__builtin_nanf"},
    {"__builtin_nanl"},
    {"__builtin_nans"},
    {"__builtin_nansf"},
    {"__builtin_nansl"},
    {"__builtin_object_size"},
    {"__builtin_offsetof"},
    {"__builtin_parity"},
    {"__builtin_parityll"},
    {"__builtin_pc_function_name"},
    {"__builtin_pc_source_location"},
    {"__builtin_popcount"},
    {"__builtin_popcountll"},
    {"__builtin_prefetch"},
    {"__builtin_return_address"},
    {"__builtin_shufflevector", .native_only = true},
    {"__builtin_signbit"},
    {"__builtin_strcmp"},
    {"__builtin_strlen"},
    {"__builtin_sub_overflow"},
    {"__builtin_tgmath"},
    {"__builtin_trap"},
    {"__builtin_types_compatible_p"},
    {"__builtin_unreachable"},
    {"__builtin_va_arg"},
    {"__builtin_va_copy"},
    {"__builtin_va_end"},
    {"__builtin_va_start"},
    {"__c11_atomic_fetch_add"},
    {"__c11_atomic_fetch_and"},
    {"__c11_atomic_fetch_or"},
    {"__c11_atomic_fetch_sub"},
    {"__c11_atomic_fetch_xor"},
    {"__cccc_reflect"},
};

#define NBUILTINS (sizeof(builtins) / sizeof(*builtins))

const BuiltinDef *builtin_table(size_t *n) {
    *n = NBUILTINS;
    return builtins;
}

static const BuiltinDef *lookup_builtin(const char *name, size_t len) {
    size_t lo = 0, hi = NBUILTINS;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        int    c   = strncmp(builtins[mid].name, name, len);
        if (!c && builtins[mid].name[len])
            c = 1;
        if (!c)
            return &builtins[mid];
        if (c < 0)
            lo = mid + 1;
        else
            hi = mid;
    }
    return NULL;
}

bool cc_has_builtin(const char *name, size_t len) {
    const BuiltinDef *def = lookup_builtin(name, len);
    if (def)
        return !def->native_only;
    return
           libm_builtin_lookup(name, (int)len, &(int){0}, &(int){0});
}
