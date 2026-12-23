#!/bin/bash
# Run deterministic daemon checks without registering an engine or reading bordersrc.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d "${TMPDIR:-/tmp}/jb-regression.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
flags=(-std=c99 -O1 -g -fno-omit-frame-pointer)
if [[ ${1:-} == --sanitize ]]; then
    flags+=(-fsanitize=address,undefined)
    export ASAN_OPTIONS=detect_leaks=0 UBSAN_OPTIONS=halt_on_error=1
fi
frameworks=(-framework Foundation -framework ApplicationServices -framework CoreVideo
            -framework QuartzCore -F/System/Library/PrivateFrameworks -framework SkyLight)
run_test() {
    local name=$1
    shift
    clang "${flags[@]}" "tests/$name.c" "$@" -o "$work/$name"
    "$work/$name"
    echo "$name passed"
}
run_test mission_control_test
run_test animation_lifecycle_test -framework CoreVideo
run_test placement_experiment -framework CoreGraphics
run_test daemon_regression_test src/{animation,events,hashtable,mach,parse}.c src/layer.m "${frameworks[@]}"
if [[ ${1:-} == --sanitize ]]; then
    flags=(-std=c99 -O1 -g -fsanitize=thread -fno-omit-frame-pointer)
    export TSAN_OPTIONS=halt_on_error=1
    run_test animation_lifecycle_test -framework CoreVideo
fi
