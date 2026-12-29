# sh tests/cbmc/prove.sh <harness> [-Dname=value ...] [cbmc option ...]
#
# Proves one harness of tests/cbmc/ with CBMC, or skips it when cbmc is not
# installed. Run from the repository root.
harness=$1
shift
command -v cbmc >/dev/null && command -v goto-cc >/dev/null || {
    echo "skipped: cbmc is not installed"
    exit 0
}
defines= options= sources=
for word in "$@"; do
    case $word in
        -D*) defines="$defines $word" ;;
        --z3)
            command -v z3 >/dev/null || { echo "skipped: z3 is not installed"; exit 0; }
            options="$options --z3" ;;
        *) options="$options $word" ;;
    esac
done
case $harness in
    codegen_folding | parse_folding) sources=src/core/type.c ;;
esac
case $(uname -m) in
    arm64 | aarch64) arch=aarch64 ;;
    *) arch=x86 ;;
esac
tmp=$(mktemp -d) || exit 2
trap 'rm -rf "$tmp"' EXIT
goto-cc $defines -std=gnu23 -Itests/cbmc -Isrc/core -Ivendor -Isrc/ffi \
    -Ivendor/libffi/include -Ivendor/libffi/src/$arch \
    -o "$tmp/proof.gb" "tests/cbmc/$harness.c" $sources >"$tmp/log" 2>&1 || {
    cat "$tmp/log"
    exit 1
}
cbmc "$tmp/proof.gb" --no-standard-checks --signed-overflow-check \
    --undefined-shift-check --bounds-check --div-by-zero-check \
    --unwinding-assertions --object-bits 12 --drop-unused-functions \
    --slice-formula $options >"$tmp/log" 2>&1
status=$?
[ $status -eq 0 ] || grep -E 'FAILURE|FAILED|rror' "$tmp/log" | head -20
exit $status
