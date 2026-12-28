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

// The attribute registry: one table of every attribute cccc knows by name,
// read by the attribute parser, the preprocessor's structural markers,
// __has_attribute, __has_c_attribute and the preprocessed-output re-spelling.

#include "bytecode.h"
#include "lang.h"
#include "vm_runtime.h"

// `apply` is the parse-time handler; `marker` names the preprocessor's
// structural use. A row with neither is recognized and ignored. `out_ns` is
// the `[[ ]]` namespace a warning suggests.
#define CCCC_NS          (ATTR_NS_NONE | ATTR_NS_CCCC)
#define CCCC_ROW(n, ...) {n, ATTR_CCCC, true, 1, CCCC_NS, NULL, __VA_ARGS__}
// The standard attributes, which also have a `gnu::` twin when `has`.
#define STD_GNU_NS (ATTR_NS_NONE | ATTR_NS_GNU)
#define STD_ROW(n, has, ...)                                                   \
    {n,                                                                        \
     ATTR_STD,                                                                 \
     has,                                                                      \
     202311L,                                                                  \
     (has) ? STD_GNU_NS : ATTR_NS_NONE,                                        \
     (has) ? "gnu::" : NULL,                                                   \
     __VA_ARGS__}
#define GNU_ROW(n, ...)                                                        \
    {n, ATTR_GNU, true, 0, ATTR_NS_GNU, "gnu::", __VA_ARGS__}

static const AttrDef attr_table[] = {
    // CCCC-specific (cccc:: scoped); vendor attributes report 1, not a date
    CCCC_ROW("comptime", ATTR_KEYWORD_ALIAS, NULL, ATTR_MARK_COMPTIME),
    CCCC_ROW("operator", ATTR_OUT_KEEP, attr_operator),
    CCCC_ROW("build", 0, NULL, ATTR_MARK_BUILD),
    {"optimize", ATTR_CCCC, true, 1, CCCC_NS | ATTR_NS_GNU,
     "gnu::", ATTR_OUT_GNU, attr_optimize},
    CCCC_ROW("test", ATTR_KEYWORD_ALIAS, NULL, ATTR_MARK_TEST),
    CCCC_ROW("test_setup", ATTR_KEYWORD_ALIAS, NULL, ATTR_MARK_TEST_SETUP),
    CCCC_ROW("test_teardown", ATTR_KEYWORD_ALIAS, NULL,
             ATTR_MARK_TEST_TEARDOWN),
    // gcc's and clang's statement assumption
    {"assume", ATTR_CCCC, true, 1, ATTR_NS_GNU | ATTR_NS_CLANG,
     "clang::", ATTR_OUT_GNU_VENDOR, attr_assume},
    // Standard C23 ([[name]]); the date is N3220 section 6.10.10.2's
    STD_ROW("maybe_unused", false, 0, attr_unused, .gnu_name = "unused"),
    STD_ROW("deprecated", true, 0, attr_deprecated),
    STD_ROW("noreturn", true, 0, attr_noreturn),
    STD_ROW("nodiscard", false, 0, attr_nodiscard,
            .gnu_name = "warn_unused_result"),
    // fallthrough also has a GNU `__attribute__` form, so __has_attribute
    // reports it
    STD_ROW("fallthrough", true, 0, attr_fallthrough),
    // function-type properties
    STD_ROW("unsequenced", true, 0, attr_function_property),
    STD_ROW("reproducible", true, 0, attr_function_property),
    // Neither gcc nor clang has it in C.
    {"no_unique_address", ATTR_STD, false, 202311L, ATTR_NS_NONE, NULL,
     ATTR_OUT_NO_GNU, attr_no_unique_address},
    // GNU (`__attribute__((name))`)
    GNU_ROW("aligned", 0, attr_aligned),
    // Layout only, so __has_attribute stays 0 and SIMD code takes its scalar path.
    {"vector_size", ATTR_GNU, false, 0, ATTR_NS_GNU, "gnu::", 0, attr_vector_size},
    GNU_ROW("packed", 0, attr_packed),
    GNU_ROW("mode", 0, attr_mode),
    GNU_ROW("may_alias", 0, attr_may_alias),
    GNU_ROW("transparent_union", 0, attr_transparent_union),
    GNU_ROW("unused", 0, attr_unused),
    GNU_ROW("format", 0, attr_format),
    GNU_ROW("cleanup", 0, attr_cleanup),
    GNU_ROW("error", 0, attr_error),
    GNU_ROW("warning", 0, attr_warning),
    GNU_ROW("nonnull", 0, attr_nonnull),
    GNU_ROW("returns_nonnull", 0, attr_returns_nonnull),
    GNU_ROW("pure", 0, attr_pure),
    GNU_ROW("const", 0, attr_const),
    GNU_ROW("warn_unused_result", 0, attr_warn_unused_result),
    GNU_ROW("sentinel", 0, attr_sentinel),
    GNU_ROW("alloc_size", 0, attr_alloc_size),
    GNU_ROW("malloc", 0, attr_malloc),
    GNU_ROW("designated_init", 0, attr_designated_init),
    GNU_ROW("gnu_inline", 0, attr_gnu_inline),
    GNU_ROW("constructor", 0, attr_constructor),
    GNU_ROW("destructor", 0, attr_destructor),
    // Clang's: `[[clang::x]]` or `__attribute__((x))`.
    // gcc has it too, as `__attribute__` and `[[gnu::unavailable]]`.
    {"unavailable", ATTR_GNU, true, 0, ATTR_NS_GNU | ATTR_NS_CLANG,
     "clang::", 0, attr_unavailable},
    // An unregistered vendor attribute may change layout or representation, so
    // it is an error. The VM has no per-function ISA, inliner, branch layout or
    // symbol-level DCE for these; a native build passes them on.
    GNU_ROW("visibility", 0, attr_opaque),
    GNU_ROW("section", 0, attr_opaque),
    GNU_ROW("weak", 0, attr_weak),
    GNU_ROW("alias", 0, attr_alias),
    GNU_ROW("target", 0, attr_opaque),
    // clang spells these `[[clang::x]]` too, not only `[[gnu::x]]`
    {"always_inline", ATTR_GNU, true, 0, ATTR_NS_GNU | ATTR_NS_CLANG,
     "gnu::", 0, attr_opaque},
    {"noinline", ATTR_GNU, true, 0, ATTR_NS_GNU | ATTR_NS_CLANG, "gnu::", 0,
     attr_opaque},
    GNU_ROW("flatten", 0, attr_opaque),
    GNU_ROW("cold", 0, attr_opaque),
    GNU_ROW("hot", 0, attr_opaque),
    GNU_ROW("used", 0, attr_opaque),
    // A row with no handler or marker is safe to ignore; __has_attribute
    // reports 0 for these.
    {"nothrow", ATTR_GNU, false, 0, ATTR_NS_GNU, "gnu::", 0},
    {"no_sanitize", ATTR_GNU, false, 0, ATTR_NS_GNU | ATTR_NS_CLANG, "gnu::",
     0},
    {"no_sanitize_address", ATTR_GNU, false, 0, ATTR_NS_GNU | ATTR_NS_CLANG,
     "gnu::", 0},
    {"no_address_safety_analysis", ATTR_GNU, false, 0,
     ATTR_NS_GNU | ATTR_NS_CLANG, "gnu::", 0},
    {"availability", ATTR_GNU, false, 0, ATTR_NS_CLANG, "clang::", 0},
    {"format_arg", ATTR_GNU, false, 0, ATTR_NS_GNU | ATTR_NS_CLANG, "gnu::", 0},
    {NULL},
};

static const AttrDef *lookup_exact(const char *name, size_t len) {
    for (int i = 0; attr_table[i].name; i++)
        if (attr_table[i].name[0] == name[0] &&
            strlen(attr_table[i].name) == len &&
            !strncmp(attr_table[i].name, name, len))
            return &attr_table[i];

    return NULL;
}

const AttrDef *lookup_attr(const char *name, size_t len) {
    const AttrDef *exact = lookup_exact(name, len);
    if (exact)
        return exact;
    // What <stdnoreturn.h> makes of [[noreturn]].
    if (len == 9 && !strncmp(name, "_Noreturn", 9))
        return lookup_exact("noreturn", 8);

    // GNU `__x__` spelling: the explicit `__unused__`/`__deprecated__` rows
    // above still win via the exact match.
    if (len >= 5 && name[0] == '_' && name[1] == '_' && name[len - 1] == '_' &&
        name[len - 2] == '_')
        return lookup_exact(name + 2, len - 4);
    return NULL;
}

static bool ns_is(const char *ns, size_t len, const char *want) {
    size_t n = strlen(want);
    return (len == n && !strncmp(ns, want, n)) ||
           (len == n + 4 && !strncmp(ns, "__", 2) &&
            !strncmp(ns + 2, want, n) && !strncmp(ns + n + 2, "__", 2));
}

static unsigned ns_bit(const char *ns, size_t len) {
    return !ns                                   ? ATTR_NS_NONE
           : ns_is(ns, len, "gnu")               ? ATTR_NS_GNU
           : ns_is(ns, len, "clang")             ? ATTR_NS_CLANG
           : len == 4 && !strncmp(ns, "cccc", 4) ? ATTR_NS_CCCC
                                                 : 0;
}

bool attr_in_ns(const AttrDef *a, const char *ns, size_t len) {
    return (a->ns | ATTR_NS_CCCC) & ns_bit(ns, len);
}

bool attr_is_ccccs_own(const AttrDef *a) {
    return a->ns & ATTR_NS_CCCC;
}

bool attr_is_vendor_spelling(bool bracketed, const char *ns, size_t len) {
    return !bracketed || (ns_bit(ns, len) & ~ATTR_NS_NONE);
}

bool attr_has_c23_spelling(const AttrDef *a) {
    return a->ns != 0;
}

const char *attr_spelling_ns(const AttrDef *a) {
    if (a->ns & ATTR_NS_CCCC)
        return "cccc::";
    if (a->ns & ATTR_NS_NONE)
        return "";
    return a->out_ns;
}

bool cc_has_attribute(const char *name, int len) {
    const AttrDef *a = len > 0 ? lookup_attr(name, (size_t)len) : NULL;
    return a && a->has_attr;
}

// The category whose spelling preprocessed output uses for `name`, or -1 when
// the name is unknown.
int attr_output_home(const char *name, size_t len) {
    if (len == 5 && !strncmp(name, "macro", 5))
        return ATTR_CCCC;
    const AttrDef *a = lookup_attr(name, len);
    if (!a)
        return -1;
    return (a->flags & ATTR_OUT_GNU) ? ATTR_GNU : (int)a->cat;
}
