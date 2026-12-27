# Load and validate the brand layer (-DBRAND_DIR).
#
# Callers set BRAND_SOURCE_ROOT to the application source tree (repo root) before
# including this file; it defaults to CMAKE_SOURCE_DIR. Resolves BRAND_DIR against
# that root (CACHE STRING, not PATH), refuses switching brand in an existing build
# directory, includes brand.cmake, checks required variables, and sets the shared
# Java package (BRAND_JAVA_PACKAGE_PATH in brand.h for JNI).
#
# Optional brand QML: any ${BRAND_DIR}/qml/*.qml is collected into BRAND_QML_FILES
# (absolute paths) for the app module. CMakeLists aliases each file as
# qml/<basename> so Main can Loader a well-known name (e.g. ResultsPanel.qml)
# when the brand ships it. BRAND_RESULTS_PANEL_URL is "ResultsPanel.qml" when
# that file exists, otherwise empty.

if(NOT BRAND_SOURCE_ROOT)
    set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
endif()

# Default brand: Klamsy (public product). Other brands need an explicit -DBRAND_DIR
# (for example brand/example-cats). Existing build directories keep their cached
# BRAND_DIR (see refuse-switch below).
# An empty BRAND_DIR (-DBRAND_DIR= or a preset with BRAND_DIR unset in the environment)
# means "no choice": keep this build directory's brand, or use Klamsy in a fresh one.
# Read it into a normal variable first: an empty cache entry would otherwise win over
# the default and resolve to the repository root.
set(_klamsy_brand_dir_request "${BRAND_DIR}")
if(NOT _klamsy_brand_dir_request)
    if(BRAND_DIR_RESOLVED)
        set(_klamsy_brand_dir_request "${BRAND_DIR_RESOLVED}")
    else()
        set(_klamsy_brand_dir_request "brand/klamsy")
    endif()
endif()
if(IS_ABSOLUTE "${_klamsy_brand_dir_request}")
    get_filename_component(_klamsy_brand_dir_resolved "${_klamsy_brand_dir_request}" ABSOLUTE)
else()
    get_filename_component(_klamsy_brand_dir_resolved
        "${BRAND_SOURCE_ROOT}/${_klamsy_brand_dir_request}" ABSOLUTE)
endif()
unset(_klamsy_brand_dir_request)
if(BRAND_DIR_RESOLVED AND NOT BRAND_DIR_RESOLVED STREQUAL "${_klamsy_brand_dir_resolved}")
    # CMake already wrote the refused BRAND_DIR into the cache from the command line;
    # put the previous value back so a plain reconfigure in this directory still works.
    set(BRAND_DIR "${BRAND_DIR_RESOLVED}" CACHE STRING
        "Brand layer directory (brand.cmake, optional res/ packs/ cloud-config.json translations/ qml/)" FORCE)
    message(FATAL_ERROR
        "BRAND_DIR is already '${BRAND_DIR_RESOLVED}' in this build directory; "
        "refusing to switch to '${_klamsy_brand_dir_resolved}'. "
        "Use a fresh build directory to change brand.")
endif()
set(BRAND_DIR "${_klamsy_brand_dir_resolved}" CACHE STRING
    "Brand layer directory (brand.cmake, optional res/ packs/ cloud-config.json translations/ qml/)" FORCE)
set(BRAND_DIR_RESOLVED "${_klamsy_brand_dir_resolved}" CACHE INTERNAL
    "Resolved absolute BRAND_DIR for this build directory")
unset(_klamsy_brand_dir_resolved)

# Cache override for the feature profile. Empty means "use the brand default"
# (BRAND_DEFAULT_PROFILE from brand.cmake). Pass -DBRAND_PROFILE_OVERRIDE= to reset.
set(BRAND_PROFILE_OVERRIDE "" CACHE STRING
    "Feature profile override: full, simple, or empty for the brand default")
set_property(CACHE BRAND_PROFILE_OVERRIDE PROPERTY STRINGS "" full simple)

# Migrate a legacy BRAND_PROFILE cache / -D entry into BRAND_PROFILE_OVERRIDE when the
# override is still empty, then drop BRAND_PROFILE from the cache.
if(DEFINED CACHE{BRAND_PROFILE} OR (DEFINED BRAND_PROFILE AND NOT BRAND_PROFILE STREQUAL ""))
    if(BRAND_PROFILE_OVERRIDE STREQUAL "" AND NOT BRAND_PROFILE STREQUAL "")
        set(BRAND_PROFILE_OVERRIDE "${BRAND_PROFILE}" CACHE STRING
            "Feature profile override: full, simple, or empty for the brand default" FORCE)
        message(WARNING
            "BRAND_PROFILE='${BRAND_PROFILE}' was migrated to BRAND_PROFILE_OVERRIDE; "
            "pass -DBRAND_PROFILE_OVERRIDE=full|simple (or empty) instead")
    elseif(NOT BRAND_PROFILE STREQUAL "" AND NOT BRAND_PROFILE_OVERRIDE STREQUAL ""
            AND NOT BRAND_PROFILE STREQUAL "${BRAND_PROFILE_OVERRIDE}")
        message(WARNING
            "Ignoring BRAND_PROFILE='${BRAND_PROFILE}' because BRAND_PROFILE_OVERRIDE="
            "'${BRAND_PROFILE_OVERRIDE}' is set; remove the BRAND_PROFILE cache entry")
    endif()
    unset(BRAND_PROFILE CACHE)
endif()

if(NOT EXISTS "${BRAND_DIR}/brand.cmake")
    message(FATAL_ERROR "BRAND_DIR='${BRAND_DIR}' has no brand.cmake")
endif()
# set(BRAND_UPLOAD_TARGETS) without a value unsets the variable, which must not read as "all".
set(BRAND_UPLOAD_TARGETS all)
# set(BRAND_VERSION) without a value unsets the variable, which must not read as "no own version".
set(BRAND_VERSION project)
# The same for set(BRAND_CLOUD_PACKS), which must not read as "on".
set(BRAND_CLOUD_PACKS ON)
include("${BRAND_DIR}/brand.cmake")
if(NOT DEFINED BRAND_VERSION)
    set(BRAND_VERSION "")
elseif(BRAND_VERSION STREQUAL "project")
    unset(BRAND_VERSION)
endif()

# Neutral Java package for the public tree (not the install id). Shared here;
# javanativeutils.h builds JNI paths from BRAND_JAVA_PACKAGE_PATH in brand.h —
# brands must not override it.
set(BRAND_JAVA_PACKAGE "org.klamsy.app")
string(REPLACE "." "/" BRAND_JAVA_PACKAGE_PATH "${BRAND_JAVA_PACKAGE}")

if(NOT BRAND_DEFAULT_PROFILE)
    message(FATAL_ERROR
        "Brand '${BRAND_DIR}' did not set BRAND_DEFAULT_PROFILE in brand.cmake")
endif()
if(NOT BRAND_DEFAULT_PROFILE STREQUAL "full"
        AND NOT BRAND_DEFAULT_PROFILE STREQUAL "simple")
    message(FATAL_ERROR
        "BRAND_DEFAULT_PROFILE in brand.cmake must be 'full' or 'simple' "
        "(got '${BRAND_DEFAULT_PROFILE}')")
endif()

# Resolved profile (normal variable, not CACHE): non-empty override wins.
if(BRAND_PROFILE_OVERRIDE STREQUAL "")
    set(BRAND_PROFILE "${BRAND_DEFAULT_PROFILE}")
else()
    set(BRAND_PROFILE "${BRAND_PROFILE_OVERRIDE}")
endif()
if(NOT BRAND_PROFILE STREQUAL "full" AND NOT BRAND_PROFILE STREQUAL "simple")
    message(FATAL_ERROR
        "BRAND_PROFILE_OVERRIDE must be 'full', 'simple', or empty "
        "(got '${BRAND_PROFILE_OVERRIDE}' → resolved '${BRAND_PROFILE}')")
endif()

foreach(_klamsy_brand_var
        BRAND_APP_NAME
        BRAND_APPLICATION_ID
        BRAND_GALLERY_FOLDER
        BRAND_DATABASE_TAG
        BRAND_SETTINGS_GROUP
        BRAND_TARGET_NAME
        BRAND_TRANSLATIONS_BASENAME
        BRAND_ORGANIZATION_NAME)
    if(NOT ${_klamsy_brand_var})
        message(FATAL_ERROR
            "Brand '${BRAND_DIR}' did not set ${_klamsy_brand_var} in brand.cmake")
    endif()
endforeach()
unset(_klamsy_brand_var)

# An old name that ends in a language would load no file and show English without a word
if(BRAND_TRANSLATIONS_BASENAME MATCHES "_(en|pl|ua|uk)$")
    message(FATAL_ERROR
        "BRAND_TRANSLATIONS_BASENAME '${BRAND_TRANSLATIONS_BASENAME}' ends in a language. "
        "Leave it off and name the files <basename>_<language>.ts, with uk for Ukrainian.")
endif()

# Product name people see (launcher label, window title, texts). Optional in brand.cmake;
# defaults to BRAND_APP_NAME. BRAND_APP_NAME stays the QCoreApplication name, which the
# settings and app-data paths depend on.
if(NOT BRAND_DISPLAY_NAME)
    set(BRAND_DISPLAY_NAME "${BRAND_APP_NAME}")
endif()

# SQLite file name (optional in brand.cmake; default <settings-group-lower>.db).
if(NOT BRAND_DATABASE_FILE)
    string(TOLOWER "${BRAND_SETTINGS_GROUP}" _klamsy_db_stem)
    set(BRAND_DATABASE_FILE "${_klamsy_db_stem}.db")
    unset(_klamsy_db_stem)
endif()

# Where this brand may send annotated photos (optional; not set: everywhere). The ids are those
# in src/upload/uploaddestination.h; "Nowhere" is always there.
set(KLAMSY_UPLOAD_TARGETS gcp http roboflow-dataset huggingface-dataset)
if(BRAND_UPLOAD_TARGETS STREQUAL "all")
    set(BRAND_UPLOAD_TARGETS "")
else()
    if(NOT BRAND_UPLOAD_TARGETS)
        message(FATAL_ERROR
            "BRAND_UPLOAD_TARGETS in brand.cmake is empty: name the allowed targets, "
            "or remove the line to allow all")
    endif()
    foreach(_klamsy_target IN LISTS BRAND_UPLOAD_TARGETS)
        if(NOT _klamsy_target IN_LIST KLAMSY_UPLOAD_TARGETS)
            message(FATAL_ERROR
                "BRAND_UPLOAD_TARGETS in brand.cmake has the unknown target '${_klamsy_target}' "
                "(known: ${KLAMSY_UPLOAD_TARGETS})")
        endif()
    endforeach()
    unset(_klamsy_target)
    message(STATUS "Upload targets: ${BRAND_UPLOAD_TARGETS}")
endif()

# Recognition on a server (cloud packs), on unless the brand turns it off.
if(BRAND_CLOUD_PACKS STREQUAL "ON")
    set(BRAND_CLOUD_PACKS_VALUE true)
elseif(BRAND_CLOUD_PACKS STREQUAL "OFF")
    set(BRAND_CLOUD_PACKS_VALUE false)
    message(STATUS "Cloud packs: off")
else()
    message(FATAL_ERROR
        "BRAND_CLOUD_PACKS in brand.cmake must be ON or OFF (got '${BRAND_CLOUD_PACKS}')")
endif()

# Optional brand QML files (${BRAND_DIR}/qml/*.qml) for the app module.
file(GLOB BRAND_QML_FILES CONFIGURE_DEPENDS "${BRAND_DIR}/qml/*.qml")
set(BRAND_RESULTS_PANEL_URL "")
if(EXISTS "${BRAND_DIR}/qml/ResultsPanel.qml")
    # Module resource path (QT_RESOURCE_ALIAS qml/ResultsPanel.qml in CMakeLists).
    set(BRAND_RESULTS_PANEL_URL "qml/ResultsPanel.qml")
endif()
if(BRAND_QML_FILES)
    message(STATUS "Brand QML: ${BRAND_QML_FILES}")
endif()

# Launcher icons are required for an Android package build. Brand.cmake is included
# before project(), so ANDROID / CMAKE_SYSTEM_NAME are still unset; call this after
# project() (see CMakeLists.txt).
function(klamsy_brand_require_android_icons)
    if(NOT ANDROID AND NOT CMAKE_SYSTEM_NAME STREQUAL "Android")
        return()
    endif()
    set(_klamsy_mipmap_densities mdpi hdpi xhdpi xxhdpi xxxhdpi)
    foreach(_klamsy_density IN LISTS _klamsy_mipmap_densities)
        set(_klamsy_icon "${BRAND_DIR}/res/mipmap-${_klamsy_density}/ic_launcher.png")
        if(NOT EXISTS "${_klamsy_icon}")
            message(FATAL_ERROR
                "Brand '${BRAND_DIR}' is missing ${_klamsy_icon} "
                "(required for Android builds)")
        endif()
    endforeach()
endfunction()

message(STATUS "Brand: ${BRAND_APP_NAME} (BRAND_DIR=${BRAND_DIR}, profile=${BRAND_PROFILE})")
