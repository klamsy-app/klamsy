#!/usr/bin/env bash
# Checks the bundled Nunito font: OFL.txt, variable TTF, THIRD_PARTY_NOTICES entry,
# and that the TTF cmap covers Cyrillic (U+0410). Exit 0 only when every check passes.
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)
pass=0
fail=0

check() {
    local name=$1
    shift
    if "$@"; then
        echo "PASS: $name"
        pass=$((pass + 1))
    else
        echo "FAIL: $name"
        fail=$((fail + 1))
    fi
}

has_ofl() { [[ -f $ROOT/resources/fonts/nunito/OFL.txt ]] && grep -q 'SIL Open Font License' "$ROOT/resources/fonts/nunito/OFL.txt"; }
has_ttf() { [[ -f $ROOT/resources/fonts/nunito/Nunito-Variable.ttf ]] && [[ $(wc -c <"$ROOT/resources/fonts/nunito/Nunito-Variable.ttf") -gt 100000 ]]; }
has_notice() { grep -q 'Nunito' "$ROOT/THIRD_PARTY_NOTICES.md" && grep -q 'fonts/nunito' "$ROOT/THIRD_PARTY_NOTICES.md"; }
# The build bundles the fonts the brand's theme.json lists
has_cmake() {
    grep -q 'fonts/nunito/Nunito-Variable.ttf' "$ROOT/brand/klamsy/theme.json" \
        && grep -q 'KLAMSY_BRAND_FONT_RESOURCES' "$ROOT/CMakeLists.txt"
}
has_load() { grep -q 'Nunito-Variable.ttf' "$ROOT/src/app/main.cpp" && grep -q 'QFontDatabase' "$ROOT/src/app/main.cpp"; }

cyrillic_in_ttf() {
    python3 - "$ROOT/resources/fonts/nunito/Nunito-Variable.ttf" <<'PY'
import struct, sys
path = sys.argv[1]
data = open(path, "rb").read()
if data[:4] not in (b"\x00\x01\x00\x00", b"OTTO", b"true"):
    raise SystemExit("not a sfnt font")
num_tables = struct.unpack(">H", data[4:6])[0]
cmap_offset = None
for i in range(num_tables):
    ent = 12 + i * 16
    tag = data[ent:ent+4]
    off = struct.unpack(">I", data[ent+8:ent+12])[0]
    if tag == b"cmap":
        cmap_offset = off
        break
if cmap_offset is None:
    raise SystemExit("no cmap")
# Walk cmap subtables for a format that maps U+0410
cmap = cmap_offset
num = struct.unpack(">H", data[cmap+2:cmap+4])[0]
found = False
for i in range(num):
    plat, enc, sub_off = struct.unpack(">HHI", data[cmap+4+i*8:cmap+4+i*8+8])
    sub = cmap + sub_off
    fmt = struct.unpack(">H", data[sub:sub+2])[0]
    code = 0x0410  # Cyrillic capital A
    if fmt == 4:
        # segment mapping
        length, language, segCountX2 = struct.unpack(">HHH", data[sub+2:sub+8])
        segCount = segCountX2 // 2
        end_off = sub + 14
        start_off = end_off + segCountX2 + 2
        for s in range(segCount):
            end = struct.unpack(">H", data[end_off+2*s:end_off+2*s+2])[0]
            start = struct.unpack(">H", data[start_off+2*s:start_off+2*s+2])[0]
            if start <= code <= end:
                found = True
                break
    elif fmt == 12:
        # trimmed for brevity: presence of format 12 usually means full Unicode
        nGroups = struct.unpack(">I", data[sub+12:sub+16])[0]
        groups = sub + 16
        for g in range(nGroups):
            start, end, _glyph = struct.unpack(">III", data[groups+g*12:groups+g*12+12])
            if start <= code <= end:
                found = True
                break
    if found:
        break
if not found:
    raise SystemExit("U+0410 not in cmap")
print("cmap covers U+0410")
PY
}

check "OFL.txt present" has_ofl
check "Nunito-Variable.ttf present" has_ttf
check "THIRD_PARTY_NOTICES mentions Nunito" has_notice
check "CMake bundles the TTF" has_cmake
check "main.cpp loads Nunito via QFontDatabase" has_load
check "TTF cmap covers Cyrillic U+0410" cyrillic_in_ttf

echo "pass=$pass fail=$fail"
exit $((fail > 0 ? 1 : 0))
