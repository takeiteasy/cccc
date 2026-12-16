# -h lists the options of the command it follows, aligned and wrapped.
. "$(dirname "$0")/lib.sh"

"$CCCC" -h >bare.txt || fail "cccc -h failed"
grep -q -- '--emit=KIND' bare.txt || fail "bare help lacks --emit"
grep -q -- '--fail-fast' bare.txt && fail "bare help lists a test option"
grep -q -- 'Run .* COMMAND -h' bare.txt || fail "bare help does not point at COMMAND -h"

"$CCCC" run -h >run.txt || fail "cccc run -h failed"
grep -q -- '--vm-profile' run.txt || fail "run help lacks --vm-profile"
grep -q -- '--emit' run.txt && fail "run help lists --emit"

"$CCCC" test -h >test.txt || fail "cccc test -h failed"
grep -q -- '--fail-fast' test.txt || fail "test help lacks --fail-fast"
grep -q -- ' -c, --compile' test.txt && fail "test help lists -c"

"$CCCC" build -h >build.txt || fail "cccc build -h failed"
grep -q -- '--list' build.txt || fail "build help lacks the build words"
grep -q -- '-0 \.\. -3' build.txt && fail "build help lists safety levels"

"$CCCC" repl -h >repl.txt || fail "cccc repl -h failed"
grep -q -- '--watch' repl.txt || fail "repl help lacks --watch"

# No option line is wider than the wrap column (the usage and example lines
# carry the path the script was run as).
for f in bare run test build repl; do
    awk '/^  / && !/^  [^ ]*\/cccc/ && length($0) > 80 { bad = 1 } END { exit bad }' "$f.txt" ||
        fail "$f help has a line over 80 columns"
done

# An option error names the command's help instead of printing it.
expect_fail "$CCCC" run --nonsense prog.c
grep -q "Try '.* run -h'" err.txt || fail "no hint after an option error"
