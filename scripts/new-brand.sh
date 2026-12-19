#!/usr/bin/env bash
# Start a brand of your own from brand/example-cats: copies it to brand/<folder> and fills in the
# names and the application id. Then build it with BRAND_DIR=brand/<folder> scripts/build.sh desktop.
#
# Usage: scripts/new-brand.sh <folder> "<App name>" <application.id>
#   e.g. scripts/new-brand.sh birdspot "Bird Spot" org.example.birdspot
# Step by step, with what to change next: docs/own-build.md.
set -euo pipefail

folder=${1:?usage: scripts/new-brand.sh <folder> "<App name>" <application.id>}
name=${2:?usage: scripts/new-brand.sh <folder> "<App name>" <application.id>}
appid=${3:?usage: scripts/new-brand.sh <folder> "<App name>" <application.id>}

root=$(cd "$(dirname "$0")/.." && pwd)
src="$root/brand/example-cats"
dst="$root/brand/$folder"

if ! [[ "$folder" =~ ^[a-z][a-z0-9-]*$ ]]; then
    echo "error: the folder is lower-case letters, digits and '-', starting with a letter" >&2
    exit 2
fi
if ! [[ "$appid" =~ ^[a-z][a-z0-9_]*(\.[a-z][a-z0-9_]*)+$ ]]; then
    echo "error: the application id looks like org.example.myapp (lower case, at least one dot)" >&2
    exit 2
fi
if [[ "$name" == *'"'* || "$name" == *'\'* ]]; then
    echo "error: the app name cannot contain \" or \\" >&2
    exit 2
fi
if [ -e "$dst" ]; then
    echo "error: brand/$folder already exists" >&2
    exit 2
fi

target=${folder//-/}                     # the executable: birdspot
plain=$(printf '%s' "$name" | tr -cd 'A-Za-z0-9')   # folders and settings: BirdSpot
[ -n "$plain" ] || plain=$target

cp -R "$src" "$dst"
rm -f "$dst/README.md"

cat > "$dst/brand.cmake" <<EOF
# Brand "$name", made by scripts/new-brand.sh from brand/example-cats.
# Every variable is described in docs/reference/brand.md.

set(BRAND_APP_NAME "$name")
set(BRAND_APPLICATION_ID "$appid")
set(BRAND_GALLERY_FOLDER "$plain")
set(BRAND_DATABASE_TAG "$plain")
set(BRAND_DATABASE_FILE "$target.db")
set(BRAND_SETTINGS_GROUP "$plain")
set(BRAND_TARGET_NAME "$target")
set(BRAND_TRANSLATIONS_BASENAME "${target}_translation")
set(BRAND_TRANSLATIONS_TS "")
set(BRAND_ORGANIZATION_NAME "$name")
set(BRAND_DEFAULT_PROFILE "full")
EOF

cat > "$dst/lupdate_marker.cpp" <<EOF
// Keeps the app name in the translation files. Keep the string equal to BRAND_APP_NAME in
// brand.cmake.

#include <QtGlobal>

static const char *const brandAppNameForLupdate = QT_TRANSLATE_NOOP("Brand", "$name");

const char *brandTranslationMarker()
{
    return brandAppNameForLupdate;
}
EOF

echo "brand/$folder is ready."
echo "Next: BRAND_DIR=brand/$folder scripts/build.sh desktop"
echo "Then change the icons in brand/$folder/res/ and the colours in brand/$folder/theme.json."
