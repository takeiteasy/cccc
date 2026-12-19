// Fixture for tests/test_serialize_macro_declared_fn.c
// bodyless_decl_from_input_or_bundled counterpart to function
// fix). A captured header whose macro only *declares* (never defines) a
// function when invoked -- its declarator name is produced by a `##` paste
// of a macro-body literal and the invocation's own argument, mirroring
// own vendored_single_header_lib.h DECORATE idiom. The resulting name's
// spelling location (this header, where "ab" is written) must not be
// confused with its expansion location (the invoking file), or the
// declaration is wrongly read as "already supplied by this header's own
// replayed #include" and dropped.
#ifndef MACRO_DECLARED_FN_1303_SHARED_H
#define MACRO_DECLARED_FN_1303_SHARED_H

#define V1303_MK_NAME(x) ab##x

#endif // MACRO_DECLARED_FN_1303_SHARED_H
