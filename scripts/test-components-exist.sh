#!/usr/bin/env bash
# Fails unless every K* component from Main.dc.html exists under qml/components/
# and is listed in qml/qmldir and CMakeLists.txt.
set -euo pipefail
ROOT=$(cd "$(dirname "$0")/.." && pwd)
needed=(KButton KChip KSegmented KSwitch KTextField KProgress KToast KSheet KListRow)
fail=0
for name in "${needed[@]}"; do
    f=$ROOT/qml/components/$name.qml
    if [[ ! -f $f ]]; then
        echo "FAIL: missing $f"
        fail=$((fail + 1))
        continue
    fi
    if ! grep -q "^$name 1.0 components/$name.qml" "$ROOT/qml/qmldir"; then
        echo "FAIL: qmldir lacks $name"
        fail=$((fail + 1))
    fi
    if ! grep -q "qml/components/$name.qml" "$ROOT/CMakeLists.txt"; then
        echo "FAIL: CMakeLists.txt lacks $name"
        fail=$((fail + 1))
    fi
done
if ((fail > 0)); then
    echo "count=$fail"
    exit 1
fi
echo "PASS: all ${#needed[@]} components present in tree, qmldir, and CMake"
exit 0
