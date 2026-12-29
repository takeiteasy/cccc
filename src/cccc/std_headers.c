// std_headers.c -- the tool's comptime headers, registered with core under
// their public `cccc/...` names (see core's std_table.c for the standard ones).

#include "embed.h"
#include "lang.h"

EMBED_DECL(std_building_h, "include/cccc/building.h");
EMBED_DECL(std_checked_h, "include/cccc/checked.h");
EMBED_DECL(std_checked_runtime_h, "include/cccc/checked/runtime.h");
EMBED_DECL(std_checked_declare_h, "include/cccc/checked/declare.h");
EMBED_DECL(std_checked_spelling_h, "include/cccc/checked/spelling.h");
EMBED_DECL(std_checked_arrays_h, "include/cccc/checked/arrays.h");
EMBED_DECL(std_checked_libc_h, "include/cccc/checked/libc.h");
EMBED_DECL(std_checked_ranges_h, "include/cccc/checked/ranges.h");
EMBED_DECL(std_checked_locals_h, "include/cccc/checked/locals.h");
EMBED_DECL(std_checked_stores_h, "include/cccc/checked/stores.h");
EMBED_DECL(std_checked_kept_h, "include/cccc/checked/kept.h");
EMBED_DECL(std_checked_scans_h, "include/cccc/checked/scans.h");
EMBED_DECL(std_checked_statics_h, "include/cccc/checked/statics.h");
EMBED_DECL(std_checked_pass_h, "include/cccc/checked/pass.h");
EMBED_DECL(std_checked_regions_h, "include/cccc/checked/regions.h");
EMBED_DECL(std_ownership_h, "include/cccc/ownership.h");
EMBED_DECL(std_borrow_h, "include/cccc/borrow.h");
EMBED_DECL(std_safec_h, "include/cccc/safec.h");
EMBED_DECL(std_borrow_flow_h, "include/cccc/borrow/flow.h");
EMBED_DECL(std_borrow_calls_h, "include/cccc/borrow/calls.h");
EMBED_DECL(std_borrow_build_h, "include/cccc/borrow/build.h");
EMBED_DECL(std_borrow_solve_h, "include/cccc/borrow/solve.h");
EMBED_DECL(std_borrow_pass_h, "include/cccc/borrow/pass.h");
EMBED_DECL(std_driver_h, "include/cccc/driver.h");
EMBED_DECL(std_operators_h, "include/cccc/operators.h");
EMBED_DECL(std_methods_h, "include/cccc/methods.h");
EMBED_DECL(std_arguments_h, "include/cccc/arguments.h");
EMBED_DECL(std_constructors_h, "include/cccc/constructors.h");
EMBED_DECL(std_new_h, "include/cccc/new.h");
EMBED_DECL(std_derive_h, "include/cccc/derive.h");
EMBED_DECL(std_derive_common_h, "include/cccc/derive/common.h");
EMBED_DECL(std_derive_equality_h, "include/cccc/derive/equality.h");
EMBED_DECL(std_derive_compare_h, "include/cccc/derive/compare.h");
EMBED_DECL(std_derive_write_h, "include/cccc/derive/write.h");
EMBED_DECL(std_derive_fill_h, "include/cccc/derive/fill.h");
EMBED_DECL(std_derive_binary_h, "include/cccc/derive/binary.h");
EMBED_DECL(std_derive_read_h, "include/cccc/derive/read.h");
EMBED_DECL(std_derive_accessors_h, "include/cccc/derive/accessors.h");
EMBED_DECL(std_derive_flags_h, "include/cccc/derive/flags.h");
EMBED_DECL(std_derive_range_h, "include/cccc/derive/range.h");
EMBED_DECL(std_derive_validate_h, "include/cccc/derive/validate.h");
EMBED_DECL(std_derive_text_h, "include/cccc/derive/text.h");
EMBED_DECL(std_derive_json_h, "include/cccc/derive/json.h");
EMBED_DECL(std_derive_dump_h, "include/cccc/derive/dump.h");
EMBED_DECL(std_derive_enum_h, "include/cccc/derive/enum.h");
EMBED_DECL(std_derive_lifecycle_h, "include/cccc/derive/lifecycle.h");
EMBED_DECL(std_reflection_h, "include/cccc/reflection.h");
EMBED_DECL(std_testing_h, "include/cccc/testing.h");
EMBED_DECL(std_comptime_handles_h, "include/cccc/comptime/handles.h");
EMBED_DECL(std_comptime_tokens_h, "include/cccc/comptime/tokens.h");
EMBED_DECL(std_comptime_diag_h, "include/cccc/comptime/diag.h");
EMBED_DECL(std_comptime_types_h, "include/cccc/comptime/types.h");
EMBED_DECL(std_comptime_ast_h, "include/cccc/comptime/ast.h");
EMBED_DECL(std_comptime_gen_h, "include/cccc/comptime/gen.h");
EMBED_DECL(std_comptime_macro_h, "include/cccc/comptime/macro.h");

void cccc_register_private_headers(void) {
    cc_register_private_header("cccc/building.h", std_building_h);
    cc_register_library_header("cccc/ownership.h", std_ownership_h);
    cc_register_library_header("cccc/borrow.h", std_borrow_h);
    cc_register_library_header("cccc/safec.h", std_safec_h);
    cc_register_library_header("cccc/borrow/flow.h", std_borrow_flow_h);
    cc_register_library_header("cccc/borrow/calls.h", std_borrow_calls_h);
    cc_register_library_header("cccc/borrow/build.h", std_borrow_build_h);
    cc_register_library_header("cccc/borrow/solve.h", std_borrow_solve_h);
    cc_register_library_header("cccc/borrow/pass.h", std_borrow_pass_h);
    cc_register_library_header("cccc/checked.h", std_checked_h);
    cc_register_library_header("cccc/checked/runtime.h",
                               std_checked_runtime_h);
    cc_register_library_header("cccc/checked/declare.h",
                               std_checked_declare_h);
    cc_register_library_header("cccc/checked/spelling.h",
                               std_checked_spelling_h);
    cc_register_library_header("cccc/checked/arrays.h",
                               std_checked_arrays_h);
    cc_register_library_header("cccc/checked/libc.h",
                               std_checked_libc_h);
    cc_register_library_header("cccc/checked/ranges.h",
                               std_checked_ranges_h);
    cc_register_library_header("cccc/checked/locals.h",
                               std_checked_locals_h);
    cc_register_library_header("cccc/checked/stores.h",
                               std_checked_stores_h);
    cc_register_library_header("cccc/checked/kept.h",
                               std_checked_kept_h);
    cc_register_library_header("cccc/checked/scans.h",
                               std_checked_scans_h);
    cc_register_library_header("cccc/checked/statics.h",
                               std_checked_statics_h);
    cc_register_library_header("cccc/checked/regions.h",
                               std_checked_regions_h);
    cc_register_library_header("cccc/checked/pass.h",
                               std_checked_pass_h);
    cc_register_private_header("cccc/driver.h", std_driver_h);
    cc_register_library_header("cccc/operators.h", std_operators_h);
    cc_register_library_header("cccc/methods.h", std_methods_h);
    cc_register_library_header("cccc/arguments.h", std_arguments_h);
    cc_register_library_header("cccc/constructors.h", std_constructors_h);
    cc_register_library_header("cccc/new.h", std_new_h);
    cc_register_library_header("cccc/derive.h", std_derive_h);
    cc_register_library_header("cccc/derive/common.h", std_derive_common_h);
    cc_register_library_header("cccc/derive/equality.h",
                               std_derive_equality_h);
    cc_register_library_header("cccc/derive/compare.h",
                               std_derive_compare_h);
    cc_register_library_header("cccc/derive/write.h", std_derive_write_h);
    cc_register_library_header("cccc/derive/fill.h", std_derive_fill_h);
    cc_register_library_header("cccc/derive/binary.h", std_derive_binary_h);
    cc_register_library_header("cccc/derive/read.h", std_derive_read_h);
    cc_register_library_header("cccc/derive/accessors.h",
                               std_derive_accessors_h);
    cc_register_library_header("cccc/derive/flags.h", std_derive_flags_h);
    cc_register_library_header("cccc/derive/range.h", std_derive_range_h);
    cc_register_library_header("cccc/derive/validate.h",
                               std_derive_validate_h);
    cc_register_library_header("cccc/derive/text.h", std_derive_text_h);
    cc_register_library_header("cccc/derive/json.h", std_derive_json_h);
    cc_register_library_header("cccc/derive/dump.h", std_derive_dump_h);
    cc_register_library_header("cccc/derive/enum.h", std_derive_enum_h);
    cc_register_library_header("cccc/derive/lifecycle.h",
                               std_derive_lifecycle_h);
    cc_register_private_header("cccc/reflection.h", std_reflection_h);
    cc_register_private_header("cccc/testing.h", std_testing_h);
    cc_register_private_header("cccc/comptime/handles.h", std_comptime_handles_h);
    cc_register_private_header("cccc/comptime/tokens.h", std_comptime_tokens_h);
    cc_register_private_header("cccc/comptime/diag.h", std_comptime_diag_h);
    cc_register_private_header("cccc/comptime/types.h", std_comptime_types_h);
    cc_register_private_header("cccc/comptime/ast.h", std_comptime_ast_h);
    cc_register_private_header("cccc/comptime/gen.h", std_comptime_gen_h);
    cc_register_private_header("cccc/comptime/macro.h", std_comptime_macro_h);
    cc_register_private_tag("<quote>", false);
}
