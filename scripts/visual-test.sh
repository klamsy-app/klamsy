#!/usr/bin/env bash
# Build and run the Klamsy desktop offscreen golden-screenshot suite.
# Usage: scripts/visual-test.sh [build-dir] [--update <case|all>] [--only <glob>]
#        [--platform <name>] [--shard i/n] [--jobs N]
set -euo pipefail

ROOT=$(cd "$(dirname "$0")/.." && pwd)

BUILD_DIR=build-test-visual
if [[ $# -gt 0 && ${1:-} != --* ]]; then
  BUILD_DIR=$1
  shift
fi

UPDATE=""
ONLY=""
PLATFORM="${VISUAL_GOLDEN_PLATFORM:-offscreen}"
SHARD="${VISUAL_SHARD:-}"
JOBS="${VISUAL_JOBS:-0}"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --update)
      UPDATE=${2:?}
      shift 2
      ;;
    --update=*)
      UPDATE=${1#--update=}
      shift
      ;;
    --only)
      ONLY=${2:?}
      shift 2
      ;;
    --only=*)
      ONLY=${1#--only=}
      shift
      ;;
    --platform)
      PLATFORM=${2:?}
      shift 2
      ;;
    --platform=*)
      PLATFORM=${1#--platform=}
      shift
      ;;
    --shard)
      SHARD=${2:?}
      shift 2
      ;;
    --shard=*)
      SHARD=${1#--shard=}
      shift
      ;;
    --jobs)
      JOBS=${2:?}
      shift 2
      ;;
    --jobs=*)
      JOBS=${1#--jobs=}
      shift
      ;;
    *)
      echo "Unknown argument: $1" >&2
      exit 2
      ;;
  esac
done

QT_PREFIX=${CMAKE_PREFIX_PATH:-$HOME/Qt/6.12.1/macos}
SDK=${CMAKE_OSX_SYSROOT:-/Library/Developer/CommandLineTools/SDKs/MacOSX15.4.sdk}
REPORT_DIR="$ROOT/$BUILD_DIR/visual-report"

mkdir -p "$ROOT/$BUILD_DIR"
mkdir -p "$REPORT_DIR"

python3 "$ROOT/tests/visual/tools/generate_cases.py"

CMAKE_ARGS=(
  -S "$ROOT/tests/visual"
  -B "$ROOT/$BUILD_DIR"
  -DCMAKE_PREFIX_PATH="$QT_PREFIX"
)
if [[ -d $SDK ]]; then
  CMAKE_ARGS+=(
    -DCMAKE_OSX_SYSROOT="$SDK"
    -DCMAKE_CXX_FLAGS="-nostdinc++ -isystem $SDK/usr/include/c++/v1"
  )
fi

cmake "${CMAKE_ARGS[@]}"
cmake --build "$ROOT/$BUILD_DIR" --parallel

BIN="$ROOT/$BUILD_DIR/tst_visual"
[[ -x $BIN ]] || { echo "FAIL: missing $BIN" >&2; exit 1; }

export QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-offscreen}
export QT_QUICK_BACKEND=${QT_QUICK_BACKEND:-software}
export QT_SCALE_FACTOR=1
export QT_ENABLE_HIGHDPI_SCALING=0

# Auto-parallel when the case matrix is large and the caller did not pin a shard.
CASE_COUNT=$(python3 -c "import json; print(len(json.load(open('$ROOT/tests/visual/cases.json'))['cases']))")
if [[ -z $SHARD && -z $ONLY && -z $UPDATE && $JOBS -eq 0 && $CASE_COUNT -gt 400 ]]; then
  JOBS=4
fi

run_one() {
  local report="$1"
  shift
  mkdir -p "$report"
  "$BIN" --report-dir "$report" --platform "$PLATFORM" "$@"
}

merge_reports() {
  python3 - "$REPORT_DIR" "$@" <<'PY'
import json, sys
from pathlib import Path
root = Path(sys.argv[1])
parts = [Path(p) for p in sys.argv[2:]]
cases = []
det = True
cov = None
platform = "offscreen"
for p in parts:
    data = json.loads((p / "report.json").read_text(encoding="utf-8"))
    cases.extend(data.get("cases", []))
    det = det and bool(data.get("determinismPass", True))
    if data.get("coverage") is not None:
        cov = data["coverage"]
    platform = data.get("platform", platform)
    # Copy failure artifacts
    src_fail = p / "failures"
    if src_fail.is_dir():
        dst_fail = root / "failures"
        dst_fail.mkdir(parents=True, exist_ok=True)
        for child in src_fail.iterdir():
            target = dst_fail / child.name
            if child.is_dir():
                if target.exists():
                    continue
                import shutil
                shutil.copytree(child, target)
passed = sum(1 for c in cases if c.get("passed"))
failed = sum(1 for c in cases if not c.get("passed"))
out = {
    "platform": platform,
    "determinismPass": det,
    "cases": cases,
    "passed": passed,
    "failed": failed,
    "notCompared": sum(1 for c in cases if c.get("notCompared")),
    "total": len(cases),
    "totalTimeMs": None,
}
if cov is not None:
    out["coverage"] = cov
(root / "report.json").write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
print(f"Merged {len(parts)} shards → passed={passed} failed={failed} total={len(cases)} "
      f"notCompared={out['notCompared']}")
PY
}

echo "Running visual cases → $REPORT_DIR (platform=$PLATFORM cases~$CASE_COUNT)"
START=$(date +%s)
set +e
RC=0

if [[ -n $SHARD ]]; then
  run_one "$REPORT_DIR" --shard "$SHARD" \
    ${UPDATE:+--update "$UPDATE"} ${ONLY:+--only "$ONLY"}
  RC=$?
elif [[ $JOBS -gt 1 && -z $ONLY ]]; then
  SHARD_ROOT=$(mktemp -d)
  PIDS=()
  for ((i=1; i<=JOBS; i++)); do
    if [[ -n $UPDATE ]]; then
      run_one "$SHARD_ROOT/shard-$i" --shard "$i/$JOBS" --update "$UPDATE" &
    else
      run_one "$SHARD_ROOT/shard-$i" --shard "$i/$JOBS" &
    fi
    PIDS+=($!)
  done
  for pid in "${PIDS[@]}"; do
    wait "$pid" || RC=1
  done
  PARTS=()
  for ((i=1; i<=JOBS; i++)); do
    PARTS+=("$SHARD_ROOT/shard-$i")
  done
  merge_reports "${PARTS[@]}"
  # Re-run coverage alone so the gate is not skipped by sharding.
  COV_DIR="$SHARD_ROOT/coverage"
  mkdir -p "$COV_DIR"
  "$BIN" --report-dir "$COV_DIR" --platform "$PLATFORM" --only 'camera-r0-light' >/dev/null 2>&1 || true
  if [[ -f $COV_DIR/report.json ]]; then
    python3 - "$REPORT_DIR/report.json" "$COV_DIR/report.json" <<'PY'
import json, sys
root = json.load(open(sys.argv[1], encoding="utf-8"))
covrep = json.load(open(sys.argv[2], encoding="utf-8"))
if covrep.get("coverage") is not None:
    root["coverage"] = covrep["coverage"]
    open(sys.argv[1], "w", encoding="utf-8").write(json.dumps(root, indent=2) + "\n")
PY
  fi
  rm -rf "$SHARD_ROOT"
else
  ARGS=(--report-dir "$REPORT_DIR" --platform "$PLATFORM")
  if [[ -n $UPDATE ]]; then
    ARGS+=(--update "$UPDATE")
  fi
  if [[ -n $ONLY ]]; then
    ARGS+=(--only "$ONLY")
  fi
  "$BIN" "${ARGS[@]}"
  RC=$?
fi
set -e
END=$(date +%s)
ELAPSED=$((END - START))
echo "tst_visual finished in ${ELAPSED}s (exit $RC)"

# Stamp wall time into report.json
if [[ -f $REPORT_DIR/report.json ]]; then
  python3 - "$REPORT_DIR/report.json" "$ELAPSED" <<'PY'
import json, sys
path, sec = sys.argv[1], int(sys.argv[2])
data = json.load(open(path, encoding="utf-8"))
data["totalTimeMs"] = sec * 1000
data["totalTimeSec"] = sec
open(path, "w", encoding="utf-8").write(json.dumps(data, indent=2) + "\n")
PY
fi

python3 "$ROOT/tests/visual/tools/write_report_html.py" "$REPORT_DIR"

if [[ ! -f $REPORT_DIR/report.json ]]; then
  echo "FAIL: no report.json" >&2
  exit 1
fi

python3 - "$REPORT_DIR/report.json" <<'PY'
import json, sys
data = json.load(open(sys.argv[1], encoding="utf-8"))
cases = data.get("cases", [])
failed = int(data.get("failed", 0))
# One status per case: not-passed includes real misses and xpass-uncompared.
# Do not treat missingGolden on a passed row as a wrapper failure.
not_passed = sum(1 for c in cases if not c.get("passed"))
missing_real = sum(
    1
    for c in cases
    if c.get("missingGolden") and not c.get("passed")
)
det = data.get("determinismPass", True)
cov = data.get("coverage") or {}
not_compared = sum(1 for c in cases if c.get("notCompared"))
print(
    f"Report: passed={data.get('passed')} failed={failed} "
    f"notPassed={not_passed} notCompared={not_compared} missingGolden={missing_real} "
    f"determinism={det} timeSec={data.get('totalTimeSec')} "
    f"coverage={cov.get('passed')} platform={data.get('platform')}"
)
if failed or not_passed or not det:
    sys.exit(1)
if cov and cov.get("passed") is False:
    sys.exit(1)
PY

# Cross-process determinism: two fresh dumps of representative cases must match byte-for-byte.
if [[ -z $UPDATE && -z $ONLY && $RC -eq 0 ]]; then
  DET_CASES=(camera-r0-light menu-root-r0-dark settings-model-r0-light)
  DET_ROOT=$(mktemp -d)
  for pass in 1 2; do
    mkdir -p "$DET_ROOT/pass$pass" "$DET_ROOT/pass$pass/report"
    for cid in "${DET_CASES[@]}"; do
      [[ -f $ROOT/tests/visual/golden/$PLATFORM/$cid.png ]] || continue
      "$BIN" --report-dir "$DET_ROOT/pass$pass/report" --platform "$PLATFORM" --only "$cid" \
        --dump-dir "$DET_ROOT/pass$pass" >/dev/null
    done
  done
  for cid in "${DET_CASES[@]}"; do
    [[ -f $DET_ROOT/pass1/$cid.png ]] || continue
    cmp -s "$DET_ROOT/pass1/$cid.png" "$DET_ROOT/pass2/$cid.png" \
      || { echo "FAIL: determinism across processes for $cid" >&2; exit 1; }
  done
  rm -rf "$DET_ROOT"
  echo "Determinism (two processes): ok"
fi

exit "$RC"
