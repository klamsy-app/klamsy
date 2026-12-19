#!/usr/bin/env bash
# Fails when Main.qml or qml/**/*.qml (except Theme.qml) still contain hex colour literals.
# Allow-list: one path-prefix or path:substring per line in scripts/qml-hex-allowlist.txt
# (blank lines and # comments ignored). Exit 0 only when every remaining hex is allow-listed.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
ALLOW_FILE=$ROOT/scripts/qml-hex-allowlist.txt

hex_re='#[0-9a-fA-F]{3,8}'

is_allowed() {
    local file=$1
    local line=$2
    [[ -f $ALLOW_FILE ]] || return 1
    local rel=${file#"$ROOT/"}
    while IFS= read -r rule || [[ -n $rule ]]; do
        [[ -z $rule || $rule == \#* ]] && continue
        if [[ $rule == *:* ]]; then
            local rule_path=${rule%%:*}
            local rule_sub=${rule#*:}
            if [[ $rel == "$rule_path" && $line == *"$rule_sub"* ]]; then
                return 0
            fi
        else
            if [[ $rel == "$rule"* ]]; then
                return 0
            fi
        fi
    done <"$ALLOW_FILE"
    return 1
}

offenders=()
while IFS= read -r hit; do
    [[ -z $hit ]] && continue
    local_file=${hit%%:*}
    rest=${hit#*:}
    line_no=${rest%%:*}
    text=${rest#*:}
    if is_allowed "$local_file" "$text"; then
        continue
    fi
    offenders+=("$hit")
done < <(grep -rnE --include='*.qml' --exclude='Theme.qml' -e "$hex_re" "$ROOT/Main.qml" "$ROOT/qml" || true)

if ((${#offenders[@]} > 0)); then
    echo "FAIL: hex colour literals outside Theme.qml (and allow-list):"
    printf '  %s\n' "${offenders[@]}"
    echo "count=${#offenders[@]}"
    exit 1
fi

echo "PASS: no hex colour literals outside Theme.qml (allow-list ok)"
exit 0
