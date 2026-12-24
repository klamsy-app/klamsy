#!/usr/bin/env bash
# A change to the app must raise the version, so two builds can be told apart and Android
# accepts the newer one over the older.
#
# Usage: scripts/check-version-bump.sh <base commit> [<head commit>]   (head: HEAD)
#
# The changed files are those of head since it left base; the versions compared are the
# ones in base and in head.
set -euo pipefail

BASE=${1:?usage: scripts/check-version-bump.sh <base commit> [<head commit>]}
HEAD_REF=${2:-HEAD}
VERSION_FILE=CMakeLists.txt

# Paths that end up in the app. Markdown under them does not, apart from the notices file
# that is compiled in for the Licences sheet.
APP_PATHS='^(src|qml|android|resources|brand|cmake|db|translations|third_party|packs)/|^(Main\.qml|CMakeLists\.txt)$'
BUNDLED_MARKDOWN=THIRD_PARTY_NOTICES.md

version_at() {
    git show "$1:$VERSION_FILE" |
        sed -n 's/^project(.* VERSION \([0-9][0-9]*\.[0-9][0-9]*\.[0-9][0-9]*\).*/\1/p'
}

# True when version $1 is higher than version $2
is_higher() {
    local -a new old
    local i
    IFS=. read -r -a new <<<"$1"
    IFS=. read -r -a old <<<"$2"
    for i in 0 1 2; do
        if ((10#${new[i]} != 10#${old[i]})); then
            ((10#${new[i]} > 10#${old[i]}))
            return
        fi
    done
    return 1
}

# quotePath off: a quoted path (non-ASCII name) would not match APP_PATHS
changed=$(git -c core.quotePath=false diff --name-only --no-renames "$BASE...$HEAD_REF")
app_files=$({
    grep -E "$APP_PATHS" <<<"$changed" | grep -v '\.md$'
    grep -Fx "$BUNDLED_MARKDOWN" <<<"$changed"
} || true)
if [[ -z $app_files ]]; then
    echo "No app code changed: no version bump needed."
    exit 0
fi

base_version=$(version_at "$BASE")
head_version=$(version_at "$HEAD_REF")
if [[ -z $base_version || -z $head_version ]]; then
    echo "error: no 'project(... VERSION x.y.z' line in $VERSION_FILE" >&2
    exit 1
fi
if is_higher "$head_version" "$base_version"; then
    echo "Version raised: $base_version -> $head_version"
    exit 0
fi

cat >&2 <<MESSAGE
error: this change touches the app but the version is $head_version, not higher than $base_version.
Raise VERSION in the project() line of $VERSION_FILE (see CONTRIBUTING.md, "Version"),
or ask a maintainer for the no-version-bump label.

App files changed:
$app_files
MESSAGE
exit 1
