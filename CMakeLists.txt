cmake_minimum_required(VERSION 3.18)

# Brand layer: -DBRAND_DIR=<dir> (see cmake/Brand.cmake).
set(BRAND_SOURCE_ROOT "${CMAKE_SOURCE_DIR}")
include(cmake/Brand.cmake)

project(${BRAND_TARGET_NAME} VERSION 0.2.0 LANGUAGES C CXX)

# Bundle the brand's packs/ as the built-in model pack (assets/pack on Android, pack/
# next to the desktop executable). OFF ships the app without a model — smaller binary,
# the user installs a pack later.
option(KLAMSY_BUILTIN_PACK "Bundle the brand's packs/ as the built-in model pack" ON)

# App version for the splash and About sheet (QML via context properties). The build id, date
# and time come from cmake/BuildStamp.cmake, which runs at every build (see the app target).
# A brand with its own release numbers sets BRAND_VERSION in brand.cmake.
include(cmake/AppVersion.cmake)
klamsy_app_version(APP_VERSION APP_VERSION_CODE)
set(APP_VERSION "${APP_VERSION}" CACHE INTERNAL "App version people see")
set(APP_VERSION_CODE "${APP_VERSION_CODE}" CACHE INTERNAL "Integer build order of the app version")
find_package(Git QUIET)
# Matches LICENSE at the repo root (Apache License 2.0).
set(APP_LICENSE "Apache-2.0")
# Public project page; empty until the public repository exists (About hides the line).
set(APP_PROJECT_URL "")
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/app/appinfo.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/brand/appinfo.h
    @ONLY
)
message(STATUS "App version ${APP_VERSION}")

# ANDROID is only set once project() has loaded the toolchain.
klamsy_brand_require_android_icons()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.8 REQUIRED COMPONENTS Quick Xml Multimedia Sql Core Concurrent Network LinguistTools Svg)
# QtQuick.Shapes is a QML module; this Qt build ships only the private CMake target.
find_package(Qt6 6.8 REQUIRED COMPONENTS QuickShapesPrivate)
if(NOT TARGET Qt6::QuickShapes)
    add_library(Qt6::QuickShapes INTERFACE IMPORTED)
    set_target_properties(Qt6::QuickShapes PROPERTIES
        INTERFACE_LINK_LIBRARIES Qt6::QuickShapesPrivate)
endif()

set(MINIZ_DIR "${CMAKE_CURRENT_SOURCE_DIR}/third_party/miniz")
include(cmake/Miniz.cmake)

qt_standard_project_setup()

set(PROJECT_NAME ${BRAND_TARGET_NAME})

# brand.h is generated into the build tree. The lupdate marker is a tracked file under
# BRAND_DIR (lupdate_marker.cpp) so .ts location paths stay in the source tree.
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/brand/brand.h.in
    ${CMAKE_CURRENT_BINARY_DIR}/brand/brand.h
    @ONLY
)
set(KLAMSY_LUPDATE_MARKER "${BRAND_DIR}/lupdate_marker.cpp")
if(NOT EXISTS "${KLAMSY_LUPDATE_MARKER}")
    message(FATAL_ERROR
        "Brand '${BRAND_DIR}' is missing lupdate_marker.cpp "
        "(tracked QT_TRANSLATE_NOOP marker for Brand::appName)")
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KLAMSY_LUPDATE_MARKER}")
file(READ "${KLAMSY_LUPDATE_MARKER}" _klamsy_lupdate_marker_txt)
# Require QT_TRANSLATE_NOOP("Brand", "<BRAND_DISPLAY_NAME>") exactly (not a bare substring match).
set(_klamsy_lupdate_noop_re "QT_TRANSLATE_NOOP[ \t]*\\([ \t]*\"Brand\"[ \t]*,[ \t]*\"([^\"]*)\"[ \t]*\\)")
if(NOT _klamsy_lupdate_marker_txt MATCHES "${_klamsy_lupdate_noop_re}")
    message(FATAL_ERROR
        "Brand '${BRAND_DIR}' lupdate_marker.cpp must contain "
        "QT_TRANSLATE_NOOP(\"Brand\", \"${BRAND_DISPLAY_NAME}\")")
endif()
if(NOT CMAKE_MATCH_1 STREQUAL "${BRAND_DISPLAY_NAME}")
    message(FATAL_ERROR
        "Brand '${BRAND_DIR}' lupdate_marker.cpp QT_TRANSLATE_NOOP Brand string "
        "is '${CMAKE_MATCH_1}', expected BRAND_DISPLAY_NAME '${BRAND_DISPLAY_NAME}'")
endif()
unset(_klamsy_lupdate_marker_txt)
unset(_klamsy_lupdate_noop_re)

# Android package staging dir in the build tree. Manifest is generated into brand/ (never into
# the tracked android/ tree); android-package/ is assembled from android/ + brand overlays
# (see cmake/AssembleAndroidPackage.cmake). This directory is generated — edits there are
# overwritten on the next assemble.
set(KLAMSY_ANDROID_PACKAGE_DIR "${CMAKE_BINARY_DIR}/android-package")
set(KLAMSY_ANDROID_MANIFEST_GENERATED "${CMAKE_BINARY_DIR}/brand/AndroidManifest.xml")
file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/brand")
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/brand/AndroidManifest.xml.in
    ${KLAMSY_ANDROID_MANIFEST_GENERATED}
    @ONLY
)
# Keep a copy under android-package/ even on desktop configures (docs / inspection).
file(MAKE_DIRECTORY "${KLAMSY_ANDROID_PACKAGE_DIR}")
configure_file(
    "${KLAMSY_ANDROID_MANIFEST_GENERATED}"
    "${KLAMSY_ANDROID_PACKAGE_DIR}/AndroidManifest.xml"
    COPYONLY
)

# Built-in pack: only from the brand's packs/ (no fallback to a shared in-tree pack),
# and only when KLAMSY_BUILTIN_PACK is ON.
if(NOT KLAMSY_BUILTIN_PACK)
    set(KLAMSY_BUILTIN_PACK_DIR "")
    message(STATUS "Built-in pack disabled (KLAMSY_BUILTIN_PACK=OFF): the app builds without a model pack")
elseif(EXISTS "${BRAND_DIR}/packs/manifest.json")
    set(KLAMSY_BUILTIN_PACK_DIR "${BRAND_DIR}/packs")
else()
    set(KLAMSY_BUILTIN_PACK_DIR "")
    message(WARNING "No model pack in ${BRAND_DIR}/packs (manifest.json not found): the app builds, "
        "but recognition finds nothing. Build the COCO demo pack with "
        "packs/coco-demo/make_pack.py (see BUILDING.md, Model pack) or scripts/build.sh --with-pack.")
endif()

# Cloud config: only from the brand dir (no fallback to config/cloud-config.json).
if(EXISTS "${BRAND_DIR}/cloud-config.json")
    set(KLAMSY_CLOUD_CONFIG_FILE "${BRAND_DIR}/cloud-config.json")
else()
    set(KLAMSY_CLOUD_CONFIG_FILE "")
endif()

# Brand theme tokens: brand theme.json, or Klamsy's when the brand has none.
set(KLAMSY_KLAMSY_THEME_JSON "${CMAKE_CURRENT_SOURCE_DIR}/brand/klamsy/theme.json")
if(EXISTS "${BRAND_DIR}/theme.json")
    set(KLAMSY_THEME_JSON "${BRAND_DIR}/theme.json")
else()
    set(KLAMSY_THEME_JSON "${KLAMSY_KLAMSY_THEME_JSON}")
    message(STATUS "Brand theme: no theme.json in BRAND_DIR, using Klamsy tokens")
endif()
if(NOT EXISTS "${KLAMSY_THEME_JSON}")
    message(FATAL_ERROR "Brand theme file missing: ${KLAMSY_THEME_JSON}")
endif()

# Translations: every ${BRAND_DIR}/translations/*.ts, plus optional BRAND_TRANSLATIONS_TS
# (path relative to the source tree). A set but missing BRAND_TRANSLATIONS_TS fails configure.
file(GLOB KLAMSY_TRANSLATIONS_TS CONFIGURE_DEPENDS "${BRAND_DIR}/translations/*.ts")
if(BRAND_TRANSLATIONS_TS)
    if(IS_ABSOLUTE "${BRAND_TRANSLATIONS_TS}")
        set(_klamsy_ts "${BRAND_TRANSLATIONS_TS}")
    else()
        set(_klamsy_ts "${CMAKE_CURRENT_SOURCE_DIR}/${BRAND_TRANSLATIONS_TS}")
    endif()
    if(NOT EXISTS "${_klamsy_ts}")
        message(FATAL_ERROR
            "BRAND_TRANSLATIONS_TS='${BRAND_TRANSLATIONS_TS}' does not exist "
            "(resolved '${_klamsy_ts}')")
    endif()
    list(FIND KLAMSY_TRANSLATIONS_TS "${_klamsy_ts}" _klamsy_ts_idx)
    if(_klamsy_ts_idx EQUAL -1)
        list(APPEND KLAMSY_TRANSLATIONS_TS "${_klamsy_ts}")
    endif()
    unset(_klamsy_ts)
    unset(_klamsy_ts_idx)
endif()

# A file named <BRAND_TRANSLATIONS_BASENAME>_<language>.ts is a language: the app's list of
# languages and its Android resources follow from the names, so adding one changes no code
set(KLAMSY_LANGUAGES "")
foreach(_ts IN LISTS KLAMSY_TRANSLATIONS_TS)
    get_filename_component(_name "${_ts}" NAME_WE)
    if(_name MATCHES "^${BRAND_TRANSLATIONS_BASENAME}_([a-z][a-z][a-z]?)$")
        list(APPEND KLAMSY_LANGUAGES "${CMAKE_MATCH_1}")
    else()
        message(WARNING "${_ts} is not loaded: its name is not "
            "${BRAND_TRANSLATIONS_BASENAME}_<language code>.ts")
    endif()
endforeach()
list(REMOVE_ITEM KLAMSY_LANGUAGES en)
list(REMOVE_DUPLICATES KLAMSY_LANGUAGES)
# A comma keeps the list one argument on the way to the assemble script
string(REPLACE ";" "," KLAMSY_LANGUAGES_ARG "${KLAMSY_LANGUAGES}")

qt_add_executable(${BRAND_TARGET_NAME}
    src/app/main.cpp
    src/app/applanguage.cpp
    src/app/applanguage.h
    src/data/classlistmodel.h
    src/data/classlistmodel.cpp
    src/data/dataobject.cpp
    src/data/dataobject.h
    src/upload/aimodelcontroller.cpp
    src/upload/huggingfaceupload.cpp
    src/upload/huggingfaceupload.h
    src/upload/aimodelcontroller.h
    src/data/settingsmanager.h
    src/data/settingsmanager.cpp
)
target_include_directories(${BRAND_TARGET_NAME} PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/brand)
set(KLAMSY_SOURCE_ROOT "${CMAKE_CURRENT_SOURCE_DIR}")
include(cmake/SourceDirs.cmake)
target_include_directories(${BRAND_TARGET_NAME} PRIVATE ${KLAMSY_SOURCE_DIRS})

# Commit and time of this build (About sheet), written on every build rather than at configure.
set(APP_BUILD_STAMP_HEADER "${CMAKE_CURRENT_BINARY_DIR}/brand/buildstamp.h")
add_custom_target(${BRAND_TARGET_NAME}_buildstamp
    COMMAND "${CMAKE_COMMAND}"
            "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}"
            "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
            "-DOUT=${APP_BUILD_STAMP_HEADER}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/BuildStamp.cmake"
    BYPRODUCTS "${APP_BUILD_STAMP_HEADER}"
    COMMENT "Build stamp: commit and time"
    VERBATIM)
add_dependencies(${BRAND_TARGET_NAME} ${BRAND_TARGET_NAME}_buildstamp)

# Include the Android OpenSSL library
if(ANDROID)

    # Supply the android_openssl checkout location via -DANDROID_OPENSSL_DIR=/path/to/android_openssl.
    # Get it from: https://github.com/KDAB/android_openssl
    if(NOT DEFINED ANDROID_OPENSSL_DIR)
        message(FATAL_ERROR
            "ANDROID_OPENSSL_DIR is not set. Pass it on the cmake command line:\n"
            "  -DANDROID_OPENSSL_DIR=/absolute/path/to/android_openssl\n"
            "Clone from https://github.com/KDAB/android_openssl if you don't have it.")
    endif()
    if(NOT EXISTS "${ANDROID_OPENSSL_DIR}/CMakeLists.txt")
        message(FATAL_ERROR
            "ANDROID_OPENSSL_DIR='${ANDROID_OPENSSL_DIR}' does not contain a CMakeLists.txt.")
    endif()
    include(${ANDROID_OPENSSL_DIR}/CMakeLists.txt)

    # ONNX Runtime C/C++ API: headers and libonnxruntime.so come from the AAR in android/libs,
    # which Gradle also packages, so the library ends up in the APK exactly once.
    set(ONNXRUNTIME_AAR ${CMAKE_CURRENT_SOURCE_DIR}/android/libs/onnxruntime-android-1.16.3.aar)
    set(ONNXRUNTIME_DIR ${CMAKE_CURRENT_BINARY_DIR}/onnxruntime-android)
    if(NOT EXISTS ${ONNXRUNTIME_DIR}/headers/onnxruntime_cxx_api.h)
        file(ARCHIVE_EXTRACT INPUT ${ONNXRUNTIME_AAR} DESTINATION ${ONNXRUNTIME_DIR})
    endif()
    add_library(onnxruntime SHARED IMPORTED)
    set_target_properties(onnxruntime PROPERTIES
        IMPORTED_LOCATION ${ONNXRUNTIME_DIR}/jni/${ANDROID_ABI}/libonnxruntime.so
        INTERFACE_INCLUDE_DIRECTORIES ${ONNXRUNTIME_DIR}/headers)

    #set(ONNX_RUNTIME_AAR ${CMAKE_CURRENT_SOURCE_DIR}/libs/onnxruntime-mobile-1.18.0.aar)
    #set(ONNX_RUNTIME_AAR ${CMAKE_CURRENT_SOURCE_DIR}/onnx/aar/output/aar_out/Release/com/microsoft/onnxruntime/onnxruntime-mobile/1.18.0/onnxruntime-extensions-android-0.6.0.aar)
    #set(ONNX_RUNTIME_AAR ${CMAKE_CURRENT_SOURCE_DIR}/onnx/aar/output/aar_out/Release/com/microsoft/onnxruntime/onnxruntime-mobile/1.18.0/onnxruntime-mobile-1.18.0.aar)
    # Ensure the AAR file is found and included in the APK
    #set(ANDROID_EXTRA_LIBS
    #    ${ANDROID_EXTRA_LIBS}
    #    ${ONNX_RUNTIME_AAR}
    #)

    set(
        ANDROID_SOURCE_FILES
            "android/src/${BRAND_JAVA_PACKAGE_PATH}/ImageSaver.java"
            "android/src/${BRAND_JAVA_PACKAGE_PATH}/FileUtils.java"
     )

    set(
        ANDROID_CPP_FILES src/platform/javanativeutils.h
    )
    # Assemble android-package/ once at configure and again when inputs change (stamped
    # custom command). Pack decision is inside AssembleAndroidPackage.cmake from
    # BRAND_DIR/packs/manifest.json at build time (same rule as desktop).
    if(NOT KLAMSY_BUILTIN_PACK)
        message(STATUS "Brand pack: disabled (KLAMSY_BUILTIN_PACK=OFF)")
    elseif(EXISTS "${BRAND_DIR}/packs/manifest.json")
        message(STATUS "Brand pack: ${BRAND_DIR}/packs → android-package/assets/pack")
    else()
        message(STATUS "Brand pack: none (BRAND_DIR has no packs/manifest.json)")
    endif()
    if(EXISTS "${BRAND_DIR}/res")
        message(STATUS "Brand icons: ${BRAND_DIR}/res → android-package/res")
    endif()

    set(KLAMSY_ASSEMBLE_ANDROID_PACKAGE_SCRIPT
        "${CMAKE_CURRENT_SOURCE_DIR}/cmake/AssembleAndroidPackage.cmake")
    set(KLAMSY_ASSEMBLE_ANDROID_PACKAGE_CMD
        ${CMAKE_COMMAND}
        -DSOURCE_ANDROID_DIR=${CMAKE_CURRENT_SOURCE_DIR}/android
        -DDEST_DIR=${KLAMSY_ANDROID_PACKAGE_DIR}
        -DMANIFEST_FILE=${KLAMSY_ANDROID_MANIFEST_GENERATED}
        -DBRAND_DIR=${BRAND_DIR}
        -DKLAMSY_BUILTIN_PACK=${KLAMSY_BUILTIN_PACK}
        -DKLAMSY_LANGUAGES=${KLAMSY_LANGUAGES_ARG}
        -P ${KLAMSY_ASSEMBLE_ANDROID_PACKAGE_SCRIPT}
    )
    execute_process(COMMAND ${KLAMSY_ASSEMBLE_ANDROID_PACKAGE_CMD} RESULT_VARIABLE _assemble_rc)
    if(_assemble_rc)
        message(FATAL_ERROR "AssembleAndroidPackage.cmake failed (exit ${_assemble_rc})")
    endif()

    # Inputs (CONFIGURE_DEPENDS) and matching destination BYPRODUCTS so Ninja restats the
    # copied files after the assemble command runs. Exclusion rules live in one file used
    # by both this list and AssembleAndroidPackage.cmake.
    include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/AndroidPackageExclusions.cmake")
    set(KLAMSY_ANDROID_SRC_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android")
    file(GLOB_RECURSE KLAMSY_ANDROID_PACKAGE_INPUTS CONFIGURE_DEPENDS
        "${KLAMSY_ANDROID_SRC_DIR}/*")
    set(KLAMSY_ANDROID_PACKAGE_OUTPUTS "")
    foreach(_src IN LISTS KLAMSY_ANDROID_PACKAGE_INPUTS)
        file(RELATIVE_PATH _rel "${KLAMSY_ANDROID_SRC_DIR}" "${_src}")
        string(REPLACE "\\" "/" _rel "${_rel}")
        klamsy_android_package_is_excluded(_skip "${_rel}")
        if(_skip)
            continue()
        endif()
        list(APPEND KLAMSY_ANDROID_PACKAGE_OUTPUTS "${KLAMSY_ANDROID_PACKAGE_DIR}/${_rel}")
    endforeach()
    list(APPEND KLAMSY_ANDROID_PACKAGE_OUTPUTS
        "${KLAMSY_ANDROID_PACKAGE_DIR}/AndroidManifest.xml"
        "${KLAMSY_ANDROID_PACKAGE_DIR}/res/xml/locale_config.xml")
    foreach(_language IN LISTS KLAMSY_LANGUAGES)
        list(APPEND KLAMSY_ANDROID_PACKAGE_OUTPUTS
            "${KLAMSY_ANDROID_PACKAGE_DIR}/res/values-${_language}/klamsy_language.xml")
    endforeach()

    file(GLOB_RECURSE KLAMSY_BRAND_RES_INPUTS CONFIGURE_DEPENDS "${BRAND_DIR}/res/*")
    foreach(_src IN LISTS KLAMSY_BRAND_RES_INPUTS)
        file(RELATIVE_PATH _rel "${BRAND_DIR}/res" "${_src}")
        string(REPLACE "\\" "/" _rel "${_rel}")
        list(APPEND KLAMSY_ANDROID_PACKAGE_INPUTS "${_src}")
        list(APPEND KLAMSY_ANDROID_PACKAGE_OUTPUTS "${KLAMSY_ANDROID_PACKAGE_DIR}/res/${_rel}")
    endforeach()

    # Watch brand packs/ so adding a pack later triggers reconfigure. BYPRODUCTS
    # (destination assets/pack/…) only when the brand ships packs/manifest.json and
    # KLAMSY_BUILTIN_PACK is ON.
    if(KLAMSY_BUILTIN_PACK)
        file(GLOB_RECURSE KLAMSY_BRAND_PACK_INPUTS CONFIGURE_DEPENDS "${BRAND_DIR}/packs/*")
    endif()
    if(KLAMSY_BUILTIN_PACK AND EXISTS "${BRAND_DIR}/packs/manifest.json")
        foreach(_src IN LISTS KLAMSY_BRAND_PACK_INPUTS)
            file(RELATIVE_PATH _rel "${BRAND_DIR}/packs" "${_src}")
            string(REPLACE "\\" "/" _rel "${_rel}")
            list(APPEND KLAMSY_ANDROID_PACKAGE_INPUTS "${_src}")
            list(APPEND KLAMSY_ANDROID_PACKAGE_OUTPUTS
                "${KLAMSY_ANDROID_PACKAGE_DIR}/assets/pack/${_rel}")
        endforeach()
    endif()

    # Brand res/ overlays can share relative paths with android/res/; Ninja rejects
    # duplicate BYPRODUCTS on one custom command.
    list(REMOVE_DUPLICATES KLAMSY_ANDROID_PACKAGE_OUTPUTS)

    add_custom_command(
        OUTPUT "${KLAMSY_ANDROID_PACKAGE_DIR}/.assembled"
        COMMAND ${KLAMSY_ASSEMBLE_ANDROID_PACKAGE_CMD}
        BYPRODUCTS ${KLAMSY_ANDROID_PACKAGE_OUTPUTS}
        DEPENDS
            ${KLAMSY_ANDROID_PACKAGE_INPUTS}
            ${KLAMSY_ANDROID_MANIFEST_GENERATED}
            ${KLAMSY_ASSEMBLE_ANDROID_PACKAGE_SCRIPT}
            ${CMAKE_CURRENT_SOURCE_DIR}/brand/AndroidManifest.xml.in
        COMMENT "Assembling android-package/ from android/ + brand overlays"
        VERBATIM
    )
    add_custom_target(assemble_android_package
        DEPENDS "${KLAMSY_ANDROID_PACKAGE_DIR}/.assembled")
    add_dependencies(${BRAND_TARGET_NAME} assemble_android_package)

    # Generated package dir: IDE edits under android-package/ are overwritten on assemble.
    set_property(TARGET ${BRAND_TARGET_NAME} APPEND PROPERTY
        QT_ANDROID_PACKAGE_SOURCE_DIR "${KLAMSY_ANDROID_PACKAGE_DIR}")
    # Match BUILDING.md: min API 28 (Android 9, the oldest Qt 6.12 supports), target API 36
    # (Android 16). Must be target
    # properties (androiddeployqt reads them into gradle.properties). Google Play
    # requires API 36 for new apps and updates as of 2026-08-31
    # (https://developer.android.com/google/play/requirements/target-sdk).
    set(androidMinSdkVersion 28)
    set(androidTargetSdkVersion 36)
    set_target_properties(${BRAND_TARGET_NAME} PROPERTIES
        QT_ANDROID_MIN_SDK_VERSION ${androidMinSdkVersion}
        QT_ANDROID_TARGET_SDK_VERSION ${androidTargetSdkVersion}
        QT_ANDROID_SDK_BUILD_TOOLS_REVISION "36.0.0")
    target_compile_definitions(${BRAND_TARGET_NAME} PRIVATE Q_OS_ANDROID)

    # Release / RelWithDebInfo field APKs must not be debuggable (Debug keeps debuggable).
    if(CMAKE_BUILD_TYPE STREQUAL "Release" OR CMAKE_BUILD_TYPE STREQUAL "RelWithDebInfo")
        # Part of the default build and run after the APK is packaged, so a debuggable release APK
        # fails the build instead of waiting for someone to run the script
        add_custom_target(check_android_release_not_debuggable ALL
            COMMAND "${CMAKE_CURRENT_SOURCE_DIR}/scripts/check-android-release-not-debuggable.sh"
                    "${CMAKE_BINARY_DIR}/android-build/build/outputs/apk/release/android-build-release-unsigned.apk"
            COMMENT "Reject release APK marked debuggable"
            VERBATIM)
        add_dependencies(check_android_release_not_debuggable apk)
    endif()
endif()
    message("${ANDROID_EXTRA_LIBS} !!!!!!!!!!")
    message ("QT_ANDROID_PACKAGE_SOURCE_DIR. ${QT_ANDROID_PACKAGE_SOURCE_DIR}")

    set(KLAMSY_CPP_SOURCES
        src/app/appfeatures.cpp
        src/app/brandtheme.cpp
        src/data/sqldatamanager.cpp
        src/data/projectstore.cpp
        src/data/imagedata.cpp
        src/cloud/cloudapi.cpp
        src/cloud/cloudconfig.cpp
        src/cloud/cloudmodel.cpp
        src/cloud/cloudrecognizer.cpp
        src/cloud/cloudwizard.cpp
        src/detection/detectorconfig.cpp
        src/detection/detectionselect.cpp
        src/detection/modelpack.cpp
        src/packs/packlibrary.cpp
        src/packs/zipextract.cpp
        src/packs/packmanager.cpp
        src/upload/uploaddestination.cpp
        src/upload/huggingfaceupload.cpp
        src/upload/uploadmanager.cpp
        src/detection/onnxdetector.cpp
        src/data/annotationexport.cpp
        src/cloud/googlecloud.cpp
        src/camera/cameracontroller.cpp
        src/cloud/internetconnectivitychecker.cpp
        src/platform/permissionsmanager.cpp
        src/platform/devicefiledeleter.cpp
        src/platform/systembarsinsets.cpp
        src/camera/deviceorientation.cpp
        src/app/startupsplash.cpp
    )

    set(KLAMSY_H_SOURCES
        src/app/appfeatures.h
        src/app/brandtheme.h
        src/data/filehandler.h
        src/app/sharedstructs.h
        src/data/sqldatamanager.h
        src/data/classname.h
        src/detection/tightbox.h
        src/detection/detectionmerge.h
        src/data/projectstore.h
        src/data/imagedata.h
        src/app/version.h
        src/app/common.h
        src/data/fileutils.h
        src/cloud/cloudapi.h
        src/cloud/cloudconfig.h
        src/cloud/cloudmodel.h
        src/cloud/cloudrecognizer.h
        src/detection/detectorconfig.h
        src/detection/detectionselect.h
        src/detection/modelpack.h
        src/packs/packlibrary.h
        src/packs/packmanager.h
        src/upload/uploaddestination.h
        src/upload/uploadmanager.h
        src/detection/onnxdetector.h
        src/data/annotationexport.h
        src/cloud/googlecloud.h
        src/camera/cameracontroller.h
        src/camera/cameraresolution.h
        src/cloud/internetconnectivitychecker.h
        src/platform/permissionsmanager.h
        src/platform/devicefiledeleter.h
        src/platform/licensetexts.h
        src/platform/systembarsinsets.h
        src/camera/deviceorientation.h
        src/app/startupsplash.h
        src/platform/clipboardproxy.h
    )

    set(KLAMSY_PROGRAM_RESOURCES
        "resources/icons/material/NO.svg"
        "resources/icons/material/OK.svg"
        "resources/icons/material/OK2.svg"
        "resources/icons/material/add.svg"
        "resources/icons/material/add_box.svg"
        "resources/icons/material/arrow_back.svg"
        "resources/icons/material/backup.svg"
        "resources/icons/material/build.svg"
        "resources/icons/material/capture.svg"
        "resources/icons/material/change_cam.svg"
        "resources/icons/material/cleaning_services.svg"
        "resources/icons/material/close.svg"
        "resources/icons/material/cloud_sync.svg"
        "resources/icons/material/cloud_upload.svg"
        "resources/icons/material/delete.svg"
        "resources/icons/material/description.svg"
        "resources/icons/material/expand_more.svg"
        "resources/icons/material/more_horiz.svg"
        "resources/icons/material/file_export.svg"
        "resources/icons/material/finger.svg"
        "resources/icons/material/finger_checked.svg"
        "resources/icons/custom/four_dots.svg"
        "resources/icons/material/flash_auto.svg"
        "resources/icons/material/flash_off.svg"
        "resources/icons/material/flash_on.svg"
        "resources/icons/material/flashlight_on.svg"
        "resources/icons/material/grid_off.svg"
        "resources/icons/material/grid_on.svg"
        "resources/icons/material/hand.svg"
        "resources/icons/material/hand_checked.svg"
        "resources/icons/material/info.svg"
        "resources/icons/material/ink_eraser.svg"
        "resources/icons/material/folder.svg"
        "resources/icons/material/label.svg"
        "resources/icons/material/left.svg"
        "resources/icons/material/light.svg"
        "resources/icons/material/list.svg"
        "resources/icons/material/manage_accounts.svg"
        "resources/icons/material/message.svg"
        "resources/icons/material/more_vert.svg"
        "resources/icons/material/navi.svg"
        "resources/icons/material/open.svg"
        "resources/icons/material/pen.svg"
        "resources/icons/material/percent.svg"
        "resources/icons/material/photo.svg"
        "resources/icons/material/photo_camera.svg"
        "resources/icons/material/photo_library.svg"
        "resources/icons/material/preview.svg"
        "resources/icons/material/question.svg"
        "resources/icons/material/remove.svg"
        "resources/icons/material/retake.svg"
        "resources/icons/material/right.svg"
        "resources/icons/material/send-annotations.svg"
        "resources/icons/material/send.svg"
        "resources/icons/material/settings.svg"
        "resources/icons/material/square.svg"
        "resources/icons/material/square_checked.svg"
        "resources/icons/material/statistics.svg"
        "resources/icons/material/sync.svg"
        "resources/icons/material/timer_10_alt_1.svg"
        "resources/icons/material/timer_3_alt_1.svg"
        "resources/icons/material/timer_off.svg"
        "resources/icons/material/tool.svg"
        "resources/icons/material/toolbutton.svg"
        "resources/icons/material/wifi.svg"
        "resources/images/start/placeholder.svg"
        "qml/mascot/hello.svg"
        "qml/mascot/camera.svg"
        "qml/mascot/drawing.svg"
        "qml/mascot/oops.svg"
        "qml/mascot/backpack.svg"
        "qml/mascot/parcel.svg"
        "qml/mascot/searching.svg"
        "qml/mascot/yay.svg"
        android/src/${BRAND_JAVA_PACKAGE_PATH}/CameraHelper.java
        android/src/${BRAND_JAVA_PACKAGE_PATH}/InternetConnectionChecker.java
        android/src/${BRAND_JAVA_PACKAGE_PATH}/DeviceOrientation.java
        android/src/${BRAND_JAVA_PACKAGE_PATH}/SystemBars.java
        android/src/${BRAND_JAVA_PACKAGE_PATH}/SplashHold.java
        ${ANDROID_SOURCE_FILES} # Assuming this is defined elsewhere
    )

    # Fonts listed in the brand theme.json (paths relative to the source root).
    # Brands list font files in theme.json (e.g. resources/fonts/nunito/… or a brand fonts/ tree).
    # The interpreter is looked for: on Windows it is often "python", with no "python3" at all
    find_package(Python3 COMPONENTS Interpreter)
    if(NOT Python3_Interpreter_FOUND)
        message(FATAL_ERROR "Python 3 was not found; configuring needs it. ${Python3_NOT_FOUND_MESSAGE}")
    endif()
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" -c
            "import json,sys; d=json.load(open(sys.argv[1],encoding='utf-8')); print('\\n'.join(d.get('font',{}).get('files',[])))"
            "${KLAMSY_THEME_JSON}"
        OUTPUT_VARIABLE _klamsy_theme_font_files
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_VARIABLE _klamsy_theme_font_error
        RESULT_VARIABLE _klamsy_theme_font_rc
    )
    if(NOT _klamsy_theme_font_rc EQUAL 0)
        message(FATAL_ERROR "Could not read font.files from ${KLAMSY_THEME_JSON} with "
                            "${Python3_EXECUTABLE}:\n${_klamsy_theme_font_error}")
    endif()
    set(KLAMSY_BRAND_FONT_RESOURCES "")
    if(_klamsy_theme_font_files)
        string(REPLACE "\n" ";" _klamsy_theme_font_list "${_klamsy_theme_font_files}")
        foreach(_klamsy_font_rel ${_klamsy_theme_font_list})
            # The brand's own file first: its folder may be outside the source tree.
            set(_klamsy_font_abs "${BRAND_DIR}/${_klamsy_font_rel}")
            if(NOT EXISTS "${_klamsy_font_abs}")
                set(_klamsy_font_abs "${CMAKE_CURRENT_SOURCE_DIR}/${_klamsy_font_rel}")
            endif()
            if(NOT EXISTS "${_klamsy_font_abs}")
                message(FATAL_ERROR
                    "Brand theme font missing: ${_klamsy_font_rel} (from ${KLAMSY_THEME_JSON})")
            endif()
            # The alias keeps the resource path theme.json names, wherever the file is.
            set_source_files_properties("${_klamsy_font_abs}" PROPERTIES
                QT_RESOURCE_ALIAS "${_klamsy_font_rel}")
            list(APPEND KLAMSY_BRAND_FONT_RESOURCES "${_klamsy_font_abs}")
            get_filename_component(_klamsy_font_dir "${_klamsy_font_abs}" DIRECTORY)
            if(EXISTS "${_klamsy_font_dir}/OFL.txt")
                get_filename_component(_klamsy_ofl_dir "${_klamsy_font_rel}" DIRECTORY)
                set_source_files_properties("${_klamsy_font_dir}/OFL.txt" PROPERTIES
                    QT_RESOURCE_ALIAS "${_klamsy_ofl_dir}/OFL.txt")
                list(APPEND KLAMSY_BRAND_FONT_RESOURCES "${_klamsy_font_dir}/OFL.txt")
            endif()
        endforeach()
    endif()
    list(REMOVE_DUPLICATES KLAMSY_BRAND_FONT_RESOURCES)
    list(APPEND KLAMSY_PROGRAM_RESOURCES ${KLAMSY_BRAND_FONT_RESOURCES})
    message(STATUS "Brand fonts: ${KLAMSY_BRAND_FONT_RESOURCES}")
    unset(_klamsy_theme_font_files)
    unset(_klamsy_theme_font_rc)
    unset(_klamsy_theme_font_list)
    unset(_klamsy_font_rel)
    unset(_klamsy_font_abs)
    unset(_klamsy_font_dir)
    unset(_klamsy_ofl_rel)

    set(KLAMSY_QML_SOURCES
        "Main.qml"
        "qml/style/Theme.qml"
        "qml/mascot/Mascot.qml"
        "qml/mascot/MascotTour.qml"
        "qml/style/Motion.qml"
        "qml/components/KButton.qml"
        "qml/components/KChip.qml"
        "qml/components/KCardRow.qml"
        "qml/components/KListRow.qml"
        "qml/components/MarkIcon.qml"
        "qml/components/KProgress.qml"
        "qml/components/KRadio.qml"
        "qml/components/KSegmented.qml"
        "qml/components/KSheet.qml"
        "qml/components/RotatedAnchor.js"
        "qml/components/LetterIndex.js"
        "qml/components/KSwitch.qml"
        "qml/components/KTextField.qml"
        "qml/components/KToast.qml"
        "qml/settings/FeatureButton.qml"
        "qml/photo/ClassList.qml"
        "qml/camera/CameraScreen.qml"

        "qml/settings/SettingsPage.qml"
        "qml/settings/DestinationSettings.qml"
        "qml/settings/PhotoSettings.qml"
        "qml/settings/ModelDetails.qml"
        "qml/settings/ModelClasses.qml"
        "qml/settings/ProjectPage.qml"
        "qml/components/KKeyboardRoom.qml"
        "qml/components/KLineField.qml"
        "qml/components/KTextBox.qml"
        "qml/components/KScrollBar.qml"
        "qml/packs/CloudPackWizard.qml"
        "qml/photo/ClassPropertiesDialog.qml"
        "qml/packs/PackEditDialog.qml"
        "qml/settings/WrappedCheckBox.qml"
        "qml/StorageProblem.qml"
        "qml/sheets/SendingProgressPopup.qml"
        "qml/sheets/SendingPopup.qml"
        "qml/sheets/SendSheet.qml"
        "qml/sheets/AllPhotosPage.qml"
        "qml/camera/FlashControl.qml"
        "qml/camera/CameraListPopup.qml"
        "qml/sheets/FadePopup.qml"
        "qml/camera/SwitchCameraButton.qml"
        "qml/camera/CameraButton.qml"
        "qml/camera/CameraListButton.qml"
        "qml/photo/PhotoPreview.qml"
        "qml/camera/PhotoCaptureControls.qml"
        "qml/camera/CameraQuickStrip.qml"
        "qml/photo/AnnotateToolbar.qml"
        "qml/sheets/PackPickerSheet.qml"
        "qml/sheets/ProjectClassesSheet.qml"
        "qml/sheets/ProjectsSheet.qml"
        "qml/sheets/CopyPhotoSheet.qml"
        "qml/sheets/PhotoMenuSheet.qml"
        "qml/sheets/ProjectModelSheet.qml"
        "qml/sheets/NoDestinationSheet.qml"
        "qml/sheets/PhotoInfoSheet.qml"
        "qml/sheets/AboutSheet.qml"
        "qml/sheets/LicensesSheet.qml"
        "qml/photo/PhotoPreviewControls.qml"
        "qml/photo/StripSelection.qml"
        "qml/settings/CustomFileDialog.qml"
        "qml/settings/RegistrationDialog.qml"
        "qml/sheets/PopupMessage.qml"
        "qml/photo/PredictionRectangle.qml"
        "qml/photo/AnnotationEditorDialog.qml"
        "qml/sheets/ActionsMenu.qml"
        "qml/photo/ResizableRectangle.qml"
        "qml/photo/SnapOffer.qml"
        "qml/settings/OpenFileButton.qml"
        "qml/photo/lasso.js"
        "qml/camera/cameraframe.js"
        "qml/photo/annotationEdit.js"
        "qml/photo/boxGesture.js"
    )

    # Optional brand QML (${BRAND_DIR}/qml/*.qml): alias each as qml/<basename> in the
    # app module so Main can Loader ResultsPanel.qml when the brand ships one.
    foreach(_klamsy_brand_qml IN LISTS BRAND_QML_FILES)
        get_filename_component(_klamsy_brand_qml_name "${_klamsy_brand_qml}" NAME)
        set_source_files_properties("${_klamsy_brand_qml}" PROPERTIES
            QT_RESOURCE_ALIAS "qml/${_klamsy_brand_qml_name}")
        list(APPEND KLAMSY_QML_SOURCES "${_klamsy_brand_qml}")
    endforeach()
    unset(_klamsy_brand_qml)
    unset(_klamsy_brand_qml_name)

    # If ANDROID_CPP_FILES is a list of source files specific to Android, include it in KLAMSY_CPP_SOURCES
    list(APPEND KLAMSY_CPP_SOURCES ${ANDROID_CPP_FILES})
    list(APPEND KLAMSY_CPP_SOURCES ${KLAMSY_LUPDATE_MARKER})

    # Add the translation command when the brand (or BRAND_TRANSLATIONS_TS) provides .ts files
    if(KLAMSY_TRANSLATIONS_TS)
        qt_add_translations(${BRAND_TARGET_NAME}
            TS_FILES ${KLAMSY_TRANSLATIONS_TS}
            SOURCES ${KLAMSY_CPP_SOURCES} ${KLAMSY_H_SOURCES} ${KLAMSY_QML_SOURCES}
            RESOURCE_PREFIX "/translations" # main.cpp loads :/translations/<BRAND_TRANSLATIONS_BASENAME>_<language>
        )
        message(STATUS "Brand translations: ${KLAMSY_TRANSLATIONS_TS}")
    else()
        message(STATUS "Brand translations: none")
    endif()


    set_source_files_properties(qml/style/Theme.qml PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE)
    set_source_files_properties(qml/style/Motion.qml PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE)
    set_source_files_properties(qml/style/Motion.qml PROPERTIES
        QT_QML_SINGLETON_TYPE TRUE)

    # Icons and images live under resources/; the alias keeps their resource paths
    # (qrc:/icons/…, images/…) as QML uses them.
    foreach(_klamsy_res IN LISTS KLAMSY_PROGRAM_RESOURCES)
        if(_klamsy_res MATCHES "^resources/(icons|images)/")
            string(REGEX REPLACE "^resources/" "" _klamsy_res_alias "${_klamsy_res}")
            set_source_files_properties("${_klamsy_res}" PROPERTIES
                QT_RESOURCE_ALIAS "${_klamsy_res_alias}")
        endif()
    endforeach()
    unset(_klamsy_res)
    unset(_klamsy_res_alias)

    qt_add_qml_module(${BRAND_TARGET_NAME}
        URI ${BRAND_TARGET_NAME}
        NO_RESOURCE_TARGET_PATH
        VERSION 1.0
        QML_FILES ${KLAMSY_QML_SOURCES}
        SOURCES ${KLAMSY_CPP_SOURCES} ${KLAMSY_H_SOURCES}
        RESOURCES ${KLAMSY_PROGRAM_RESOURCES}
    )

    # The optional cloud backend is configured by BRAND_DIR/cloud-config.json
    # (see config/cloud-config.example.json). Without that file the app runs offline.
    # QT_RESOURCE_ALIAS keeps the runtime path :/config/cloud-config.json while rcc
    # tracks the brand file directly (no configure-time copy).
    if(KLAMSY_CLOUD_CONFIG_FILE)
        set_source_files_properties("${KLAMSY_CLOUD_CONFIG_FILE}" PROPERTIES
            QT_RESOURCE_ALIAS "config/cloud-config.json")
        qt_add_resources(${BRAND_TARGET_NAME} "cloud_config"
            PREFIX "/"
            FILES "${KLAMSY_CLOUD_CONFIG_FILE}"
        )
        message(STATUS "Cloud backend: ${KLAMSY_CLOUD_CONFIG_FILE} is bundled")
    else()
        message(STATUS "Cloud backend: no cloud-config.json, the app runs offline")
    endif()

    # Licence texts shown in About -> Open-source licences (:/licenses/<file>).
    set_source_files_properties("THIRD_PARTY_NOTICES.md" PROPERTIES
        QT_RESOURCE_ALIAS "licenses/THIRD_PARTY_NOTICES.md")
    foreach(_klamsy_licence "LGPL-3.0.txt" "GPL-3.0.txt")
        set_source_files_properties("resources/licenses/${_klamsy_licence}" PROPERTIES
            QT_RESOURCE_ALIAS "licenses/${_klamsy_licence}")
    endforeach()
    unset(_klamsy_licence)
    qt_add_resources(${BRAND_TARGET_NAME} "licenses"
        PREFIX "/"
        FILES
            "THIRD_PARTY_NOTICES.md"
            "resources/licenses/LGPL-3.0.txt"
            "resources/licenses/GPL-3.0.txt"
    )

    # Brand theme tokens (colours, radii, mascot, font). Alias keeps :/brand/theme.json stable.
    set_source_files_properties("${KLAMSY_THEME_JSON}" PROPERTIES
        QT_RESOURCE_ALIAS "brand/theme.json")
    qt_add_resources(${BRAND_TARGET_NAME} "brand_theme"
        PREFIX "/"
        FILES "${KLAMSY_THEME_JSON}"
    )
    message(STATUS "Brand theme: ${KLAMSY_THEME_JSON}")

set_target_properties(${BRAND_TARGET_NAME} PROPERTIES
    #MACOSX_BUNDLE_GUI_IDENTIFIER my.example.com
    #MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    #MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    #MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    QT_ANDROID_EXTRA_LIBS "${ANDROID_EXTRA_LIBS}"
)

target_link_libraries(${BRAND_TARGET_NAME}
    PRIVATE Qt6::Quick
    PRIVATE Qt6::Svg # SVG icons (deploys the qsvg image-format plugin on Android)
    #PRIVATE Qt6::QuickDialogs
    PRIVATE Qt6::Xml
    PRIVATE Qt6::Multimedia
    PRIVATE Qt6::Sql
    PRIVATE Qt6::Core
    PRIVATE Qt6::Concurrent
    PRIVATE Qt6::Network
    PRIVATE Qt6::CorePrivate
    PRIVATE miniz
    ${ANDROID_EXTRA_LIBS}
)

if(NOT ANDROID)
    include(cmake/OnnxRuntimeDesktop.cmake)
    # bin/: the build directory already has a module folder; keep the executable out of it
    set_target_properties(${BRAND_TARGET_NAME} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
        BUILD_RPATH ${ONNXRUNTIME_LIB_DIR})
    if(WIN32)
        add_custom_command(TARGET ${BRAND_TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:onnxruntime> $<TARGET_FILE_DIR:${BRAND_TARGET_NAME}>)
    endif()
    # On desktop ModelPack::defaultDir() is the pack folder next to the executable
    if(KLAMSY_BUILTIN_PACK_DIR)
        add_custom_command(TARGET ${BRAND_TARGET_NAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${KLAMSY_BUILTIN_PACK_DIR}" $<TARGET_FILE_DIR:${BRAND_TARGET_NAME}>/pack)
    endif()
endif()
target_link_libraries(${BRAND_TARGET_NAME} PRIVATE onnxruntime)

# The app checking itself (scripts/test-app-start.sh); never for a build that is shipped
option(KLAMSY_APP_CHECK "Build the app to run the checks of tests/app and quit" OFF)
if(KLAMSY_APP_CHECK)
    target_sources(${BRAND_TARGET_NAME} PRIVATE tests/app/appcheck.cpp tests/app/appcheck.h)
    target_include_directories(${BRAND_TARGET_NAME} PRIVATE tests/app)
    target_compile_definitions(${BRAND_TARGET_NAME} PRIVATE KLAMSY_APP_CHECK
        KLAMSY_APP_CHECK_PLURALS="${BRAND_DIR}/translations/${BRAND_TRANSLATIONS_BASENAME}_en.ts")
endif()


#set_property(TARGET ${BRAND_TARGET_NAME} APPEND PROPERTY ANDROID_PACKAGE_SOURCE_DIR
             #${CMAKE_CURRENT_SOURCE_DIR}/android)



install(TARGETS ${BRAND_TARGET_NAME}
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

message(${CMAKE_INSTALL_LIBDIR})
#message(${QT_ANDROID_PACKAGE_SOURCE_DIR})

# TODO list
# + full file send
# + full annotation send
# minimalistic interface
## settings to actions
## image to fullscreen
# Internet check
# Wifi check
# add new classes via the database and the GCP function
# states of the app and main state is ImageCapture
# register window
# sync settings
# sync models, choos model tha is used
# update app
# scheduler of sending
# database table for sending from it by scheduler
# async open files - the opening process itself async or multithread - just for while opening files QUI would be not blocked - the first image should appear
# async sending files - probably another process to send, the sending process (save, prepare) blocks GUI
# open file async
# error while saving User : Error inserting user:  "UNIQUE constraint failed: Users.UserID Unable to fetch row"
# automatic send on background
# make a photo - where to save? internal or Media store (ue existing Java stuff)?
# photo saved to internal storage, remove internal copy after successful sending
# add service job to remove all imnternal data
# turn off camera when phone is went screen off and vice versa

#######
# DB send
# offline inference
