#!/bin/sh
# Refreshes vendor/libffi (the pruned copy of upstream) and src/ffi/ffi.h.
#
#   tools/update_libffi.sh <upstream tag>      e.g. v3.8.2
#
# The files listed in FILES are copied unmodified. src/ffi/ffi.h is upstream's
# ffi.h.in with its autoconf placeholders replaced by preprocessor tests, so it
# needs no configure step. src/ffi/fficonfig.h is hand-written: after an update,
# run upstream's ./configure on each platform and compare its fficonfig.h.
set -eu

tag=${1:?usage: tools/update_libffi.sh <upstream tag>}
root=$(cd "$(dirname "$0")/.." && pwd)
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

git clone -q --depth 1 --branch "$tag" https://github.com/libffi/libffi "$tmp/libffi"
commit=$(git -C "$tmp/libffi" rev-parse HEAD)

FILES="
LICENSE
include/ffi.h.in
include/ffi_cfi.h
include/ffi_common.h
include/tramp.h
src/closures.c
src/debug.c
src/dlmalloc.c
src/java_raw_api.c
src/prep_cif.c
src/raw_api.c
src/tramp.c
src/types.c
src/aarch64/ffi.c
src/aarch64/ffitarget.h
src/aarch64/internal.h
src/aarch64/sysv.S
src/x86/asmnames.h
src/x86/ffi64.c
src/x86/ffitarget.h
src/x86/ffiw64.c
src/x86/internal64.h
src/x86/unix64.S
src/x86/win64.S
"

dest="$root/vendor/libffi"
rm -rf "$dest"
for f in $FILES; do
    mkdir -p "$dest/$(dirname "$f")"
    cp "$tmp/libffi/$f" "$dest/$f"
done
printf '%s %s\n' "$tag" "$commit" >"$dest/VERSION"

number=$(echo "${tag#v}" | awk -F. '{ printf "%d%02d%02d", $1, $2, $3 }')
mkdir -p "$root/src/ffi"
perl -pe '
    BEGIN { $tag = shift; $num = shift }
    s/\@VERSION\@/$tag/;
    s/\@FFI_VERSION_STRING\@/$tag/;
    s/\@FFI_VERSION_NUMBER\@/$num/;
    s/\@HAVE_LONG_DOUBLE\@/(__SIZEOF_LONG_DOUBLE__ != __SIZEOF_DOUBLE__)/;
    s/\@FFI_EXEC_TRAMPOLINE_TABLE\@/(defined(__APPLE__) && defined(__aarch64__))/;
    if (/^#ifndef \@TARGET\@$/) {
        $_ = "#if defined(__aarch64__)\n#define AARCH64\n#elif defined(__x86_64__)\n#define X86_64\n#else\n#error unsupported architecture\n#endif\n#ifndef FFI_TARGET_SELECTED\n";
    }
    s/^#define \@TARGET\@$/#define FFI_TARGET_SELECTED/;
' "${tag#v}" "$number" "$dest/include/ffi.h.in" >"$root/src/ffi/ffi.h"

if grep -q '@[A-Za-z_]*@' "$root/src/ffi/ffi.h"; then
    echo "update_libffi: unresolved placeholder in src/ffi/ffi.h" >&2
    exit 1
fi
echo "vendor/libffi: $tag ($commit)"
