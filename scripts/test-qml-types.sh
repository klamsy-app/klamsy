#!/usr/bin/env bash
# Runs qmllint over the app's QML module in an existing build directory and fails when a QML
# type cannot be resolved the way the app resolves it at runtime (from qrc:/), or when a
# singleton is seen as a plain type. Those are load errors on a device: the window never opens.
#
# Usage: scripts/test-qml-types.sh <build-dir>   (a configured desktop or Android build of the app)
set -euo pipefail

build_dir=${1:?usage: $0 <build-dir>}
target=$(cmake --build "$build_dir" --target help | sed -n 's/^\.\.\. \(.*\)_qmllint$/\1/p' \
    | grep -vE '^all' | head -1)
[ -n "$target" ] || { echo "FAIL: no <app>_qmllint target in $build_dir"; exit 1; }

# Types the C++ side provides through context properties or registration that qmllint cannot see.
cpp_types='InternetConnectionChecker|ClassListModel'

log=$(mktemp)
trap 'rm -f "$log"' EXIT
cmake --build "$build_dir" --target "${target}_qmllint" >"$log" 2>&1 || true

problems=$(grep -E '\[unresolved-type\]|not declared as singleton' "$log" \
    | grep -vE "'?(Type )?($cpp_types)'? (is used|was not found)" \
    | sort -u || true)

if [ -n "$problems" ]; then
    echo "FAIL: QML types that do not resolve in the built module:"
    echo "$problems"
    exit 1
fi
echo "PASS: every QML type in ${target} resolves"
