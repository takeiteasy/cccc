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

// The builtin registry: every `__builtin_*`, `__atomic_*`, `__sync_*` and
// `__c11_atomic_*` name the parser accepts by itself, read by __has_builtin.
// The libm and `_chk` families are answered by their own tables in
// parse_decl.c.

#include "internal.h"

// Sorted by strcmp; tests/host/test_builtin_list.c checks it against the
// parser.
static const BuiltinDef builtins[] = {
    {"__atomic_add_fetch"},
    {"__atomic_always_lock_free"},
    {"__atomic_and_fetch"},
    {"__atomic_clear"},
    {"__atomic_compare_exchange"},
    {"__atomic_compare_exchange_n"},
    {"__atomic_exchange"},
    {"__atomic_exchange_n"},
    {"__atomic_fetch_add"},
    {"__atomic_fetch_and"},
    {"__atomic_fetch_nand"},
    {"__atomic_fetch_or"},
    {"__atomic_fetch_sub"},
    {"__atomic_fetch_xor"},
    {"__atomic_is_lock_free"},
    {"__atomic_load"},
    {"__atomic_load_n"},
    {"__atomic_nand_fetch"},
    {"__atomic_or_fetch"},
    {"__atomic_signal_fence"},
    {"__atomic_store"},
    {"__atomic_store_n"},
    {"__atomic_sub_fetch"},
    {"__atomic_test_and_set"},
    {"__atomic_thread_fence"},
    {"__atomic_xor_fetch"},
    {"__builtin_add_overflow"},
    {"__builtin_alloca"},
    {"__builtin_alloca_with_align"},
    {"__builtin_assume"},
    {"__builtin_atomic_exchange"},
    {"__builtin_atomic_load"},
    {"__builtin_atomic_signal_fence"},
    {"__builtin_atomic_store"},
    {"__builtin_atomic_thread_fence"},
    {"__builtin_bswap16"},
    {"__builtin_bswap32"},
    {"__builtin_bswap64"},
    {"__builtin_bzero"},
    {"__builtin_choose_expr"},
    {"__builtin_classify_type"},
    {"__builtin_clz"},
    {"__builtin_clzll"},
    {"__builtin_compare_and_swap"},
    {"__builtin_constant_p"},
    {"__builtin_ctz"},
    {"__builtin_ctzll"},
    {"__builtin_debugtrap"},
    {"__builtin_dynamic_object_size"},
    {"__builtin_expect"},
    {"__builtin_expect_with_probability"},
    {"__builtin_ffs"},
    {"__builtin_ffsll"},
    {"__builtin_frame_address"},
    {"__builtin_free"},
    {"__builtin_huge_val"},
    {"__builtin_huge_valf"},
    {"__builtin_huge_vall"},
    {"__builtin_inf"},
    {"__builtin_inff"},
    {"__builtin_infl"},
    {"__builtin_isfinite"},
    {"__builtin_isinf"},
    {"__builtin_isnan"},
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
    {"__builtin_os_log_format"},
    {"__builtin_os_log_format_buffer_size"},
    {"__builtin_parity"},
    {"__builtin_parityll"},
    {"__builtin_pc_function_name"},
    {"__builtin_pc_source_location"},
    {"__builtin_popcount"},
    {"__builtin_popcountll"},
    {"__builtin_prefetch"},
    {"__builtin_reg_class"},
    {"__builtin_return_address"},
    {"__builtin_signbit"},
    {"__builtin_strcmp"},
    {"__builtin_strlen"},
    {"__builtin_sub_overflow"},
    {"__builtin_trap"},
    {"__builtin_types_compatible_p"},
    {"__builtin_unreachable"},
    {"__c11_atomic_fetch_add"},
    {"__c11_atomic_fetch_and"},
    {"__c11_atomic_fetch_or"},
    {"__c11_atomic_fetch_sub"},
    {"__c11_atomic_fetch_xor"},
    {"__cccc_reflect"},
    {"__sync_add_and_fetch"},
    {"__sync_and_and_fetch"},
    {"__sync_bool_compare_and_swap"},
    {"__sync_fetch_and_add"},
    {"__sync_fetch_and_and"},
    {"__sync_fetch_and_nand"},
    {"__sync_fetch_and_or"},
    {"__sync_fetch_and_sub"},
    {"__sync_fetch_and_xor"},
    {"__sync_lock_release"},
    {"__sync_lock_test_and_set"},
    {"__sync_nand_and_fetch"},
    {"__sync_or_and_fetch"},
    {"__sync_sub_and_fetch"},
    {"__sync_synchronize"},
    {"__sync_val_compare_and_swap"},
    {"__sync_xor_and_fetch"},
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
    return lookup_builtin(name, len) ||
           libm_builtin_lookup(name, (int)len, &(int){0}, &(int){0}) ||
           chk_builtin_known(name, (int)len);
}
