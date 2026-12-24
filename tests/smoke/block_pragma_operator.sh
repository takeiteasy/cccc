# `_Pragma` cannot open or close a `#pragma cccc` block, in a build or a REPL.
. "$(dirname "$0")/lib.sh"

says() {
    grep -qF -- "$1' is a block and needs the directive form" err.txt || {
        cat err.txt >&2
        fail "$2"
    }
}

for block in comptime emit shared suite; do
    name=
    [ $block = suite ] && name=' \"s\"'
    printf 'int a;\n_Pragma("cccc %s begin%s")\nint b;\n_Pragma("cccc %s end")\n' \
        $block "$name" $block >begin.c
    printf 'int a;\n#pragma cccc %s begin%s\nint b;\n_Pragma("cccc %s end")\n' \
        $block "$(echo "$name" | tr -d '\\')" $block >end.c
    printf '#define BEGIN _Pragma("cccc %s begin%s")\nBEGIN\nint b;\n' \
        $block "$name" >macro.c
    for file in begin end macro; do
        expect_fail "$CCCC" run $file.c
        says "'#pragma cccc $block" "$block: $file.c was not refused"
    done
    printf ':load begin.c\na\n' >session
    "$CCCC" repl <session >out.txt 2>err.txt || fail "$block: the REPL exited $?"
    says "'#pragma cccc $block" "$block: :load did not refuse it"
    grep -qxF '(int) 0' out.txt || fail "$block: the rest of the file is lost"
done

printf '_Pragma("cccc comptime")\nint a;\n' >bare.c
expect_fail "$CCCC" run bare.c
says "'#pragma cccc comptime" "the bare form was not refused"
exit 0
