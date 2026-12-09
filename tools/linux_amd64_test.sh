#!/bin/sh
# linux_amd64_test.sh [colima-profile] [image] [jobs]
#
# Run the host tests and both suite passes inside the Linux amd64 Colima
# container, one `timeout` each: under Rosetta the three together outlast a
# single limit, and host_tests alone takes about 10.5 minutes. One container,
# so the stages share the cccc build.
set -e

PROFILE="${1:-cccc-linux-amd64}"
IMAGE="${2:-cccc-linux-amd64}"
JOBS="${3:-8}"

colima -p "$PROFILE" nerdctl -- run --rm --platform linux/amd64 "$IMAGE" \
    sh -c '
rc=0
for stage in host_tests:1200 test_vm:600 test_native:600; do
    target=${stage%:*}
    echo "== $target"
    timeout ${stage#*:} ./cccc --build build.c --build-target=$target \
        --build-jobs='"$JOBS"' --build-keep-going || rc=1
done
exit $rc'
