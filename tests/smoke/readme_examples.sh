# The examples/readme/*.c programs shown in the README run in the VM and
# under -c=native, and the comptime example's test and build recipe work.
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
. "$(dirname "$0")/lib.sh"
EX=$ROOT/examples/readme

expect_exit 0 "$CCCC" run "$EX/comptime.c"
grep -q '^256 32$' out.txt || fail "comptime.c output: $(cat out.txt)"

expect_exit 0 "$CCCC" --testing "$EX/comptime.c"
grep -q '^ok 1 - dot_product$' out.txt || fail "comptime.c test"

expect_exit 0 "$CCCC" -c=native -o comptime "$EX/comptime.c"
expect_exit 0 ./comptime
grep -q '^256 32$' out.txt || fail "native comptime output"

cp "$EX/comptime.c" .
expect_exit 0 "$CCCC" --build comptime.c
expect_exit 0 build/bin/demo
grep -q '^256 32$' out.txt || fail "built demo output"
