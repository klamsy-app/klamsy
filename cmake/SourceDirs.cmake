# App C++ sources live under src/<area>/ and include each other by file name, so every target
# that compiles app sources (the app, unit tests, tools) adds these directories.
# KLAMSY_SOURCE_ROOT must point at the repository root before this file is included.
set(KLAMSY_SOURCE_DIRS
    "${KLAMSY_SOURCE_ROOT}/src/app"
    "${KLAMSY_SOURCE_ROOT}/src/camera"
    "${KLAMSY_SOURCE_ROOT}/src/cloud"
    "${KLAMSY_SOURCE_ROOT}/src/data"
    "${KLAMSY_SOURCE_ROOT}/src/detection"
    "${KLAMSY_SOURCE_ROOT}/src/memory"
    "${KLAMSY_SOURCE_ROOT}/src/packs"
    "${KLAMSY_SOURCE_ROOT}/src/platform"
    "${KLAMSY_SOURCE_ROOT}/src/upload"
)
