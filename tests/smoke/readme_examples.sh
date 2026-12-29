# The examples/readme_*.c programs shown in the README run in the VM and
# as a native build, and the comptime example's test and build recipe work.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"
EX=$ROOT/examples

expect_exit 0 "$CCCC" run "$EX/readme_comptime.c"
grep -q '^256 32$' out.txt || fail "readme_comptime.c output: $(cat out.txt)"

expect_exit 0 "$CCCC" --testing "$EX/readme_comptime.c"
grep -q '^ok 1 - dot_product$' out.txt || fail "readme_comptime.c test"

expect_exit 0 "$CCCC" -o comptime "$EX/readme_comptime.c"
expect_exit 0 ./comptime
grep -q '^256 32$' out.txt || fail "native comptime output"

cp "$EX/readme_comptime.c" .
expect_exit 0 "$CCCC" build readme_comptime.c
expect_exit 0 build/bin/demo
grep -q '^256 32$' out.txt || fail "built demo output"
