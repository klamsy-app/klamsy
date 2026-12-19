#!/usr/bin/env bash
# Fail when a QML file declares a property whose name starts with "on" and a capital letter.
# QML reads such a name as a signal handler: "item.onFoo" reads undefined and "onFoo: value"
# in a declaration does not set the property, so the value silently never arrives.
#
# Usage: scripts/check-qml-names.sh
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
cd "$ROOT"

pattern='(^|[{;])\s*(readonly\s+|required\s+|default\s+)*property\s+[A-Za-z_][A-Za-z0-9_.<>]*\s+on[A-Z]'
if found=$(git ls-files '*.qml' | xargs grep -nE "$pattern"); then
    echo "error: QML property names that start with on + capital letter:" >&2
    echo "$found" >&2
    exit 1
fi
echo "QML property names: ok"
