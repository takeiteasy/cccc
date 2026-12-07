# A bad option is reported as unknown or as missing its argument, as typed.
. "$(dirname "$0")/lib.sh"

# reports MESSAGE ARGS...
reports() {
    want=$1
    shift
    expect_fail "$CCCC" "$@"
    grep -qxF "error: $want" err.txt || {
        cat err.txt >&2
        fail "$*: missing '$want'"
    }
}

reports 'unknown option -i' -i x.c
reports 'unknown option -:' -:
reports 'unknown option --nope' --nope
reports 'option -I requires an argument' -I
reports 'option --include requires an argument' --include
reports 'option --prelude requires an argument' --prelude
reports 'option --verbose takes no argument' --verbose=1
