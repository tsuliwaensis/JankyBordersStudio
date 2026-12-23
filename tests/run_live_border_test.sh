#!/bin/bash
# Test only the fixture's windows, using private service names for every run.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/jb-live.XXXXXXXX")
cleanup() {
    if [[ -n ${daemon_pid:-} ]]; then
        kill "$daemon_pid" 2>/dev/null || true
        wait "$daemon_pid" || true
    fi
    rm -rf "$work"
}
trap cleanup EXIT
trap 'exit 130' INT TERM
namespace="-DJB_TEST_NAMESPACE=\"com.rhpt.jbtest.$(uuidgen)\""
clang -O2 -std=c99 "$namespace" src/*.c src/layer.m \
    -framework Foundation -framework CoreFoundation -framework CoreGraphics \
    -framework ApplicationServices -framework CoreVideo -framework QuartzCore \
    -F/System/Library/PrivateFrameworks -framework SkyLight -o "$work/test-engine"
clang -O2 -fobjc-arc "$namespace" tests/live_border_test.m src/mach.c \
    -framework AppKit -F/System/Library/PrivateFrameworks -framework SkyLight -o "$work/JBSLiveTest"
"$work/test-engine" --start-only width=8 inactive_color=0xff7aa2f7 ax_focus=off whitelist=JBSLiveTest &
daemon_pid=$!
"$work/JBSLiveTest" "$daemon_pid" "$work/test-engine" strips "$@"
