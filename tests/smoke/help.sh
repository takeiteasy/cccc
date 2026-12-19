# -h lists the options of the command it follows, aligned and wrapped.
. "$(dirname "$0")/lib.sh"

"$CCCC" -h >bare.txt || fail "cccc -h failed"
grep -q -- '--emit=KIND' bare.txt || fail "bare help lacks --emit"
grep -q -- 'Run .* COMMAND -h' bare.txt || fail "bare help does not point at COMMAND -h"

"$CCCC" run -h >run.txt || fail "cccc run -h failed"
grep -q -- '--vm-profile' run.txt || fail "run help lacks --vm-profile"
grep -q -- '--emit' run.txt && fail "run help lists --emit"

grep -q -- '--fail-fast' bare.txt || fail "bare help lacks --fail-fast"

"$CCCC" build -h >build.txt || fail "cccc build -h failed"
grep -q -- '--list' build.txt || fail "build help lacks the build words"
grep -q -- '-0 \.\. -3' build.txt && fail "build help lists safety levels"

"$CCCC" repl -h >repl.txt || fail "cccc repl -h failed"
grep -q -- '--watch' repl.txt || fail "repl help lacks --watch"
grep -q -- '--fail-fast' repl.txt && fail "repl help lists --fail-fast"

# --list-warnings: one -W name per line, groups marked.
"$CCCC" --list-warnings >warnings.txt || fail "cccc --list-warnings failed"
grep -qx 'unused' warnings.txt || fail "--list-warnings lacks unused"
grep -qx "all$(printf '\t')group" warnings.txt || fail "--list-warnings does not mark all as a group"
[ "$(sort warnings.txt | uniq -d | wc -l)" -eq 0 ] || fail "--list-warnings repeats a name"

# No option line is wider than the wrap column (the usage and example lines
# carry the path the script was run as).
for f in bare run build repl; do
    awk '/^  / && !/^  [^ ]*\/cccc/ && length($0) > 80 { bad = 1 } END { exit bad }' "$f.txt" ||
        fail "$f help has a line over 80 columns"
done

# An option error names the command's help instead of printing it.
expect_fail "$CCCC" run --nonsense prog.c
grep -q "Try '.* run -h'" err.txt || fail "no hint after an option error"
