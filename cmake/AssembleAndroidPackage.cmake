# Assemble build-tree android-package/ from android/ + brand overlays.
# Invoked at configure time and from the stamped assemble custom command.
#
# Required -D vars:
#   SOURCE_ANDROID_DIR  – repo android/ directory
#   DEST_DIR            – build-tree android-package/
#   MANIFEST_FILE       – generated AndroidManifest.xml (configure_file output)
#   BRAND_DIR           – brand layer directory
#
# Optional -D KLAMSY_LANGUAGES: the languages with a translation file besides English, separated
# by commas. Each gets an Android resource and a place in res/xml/locale_config.xml.
#
# Pack decision is made here at build time from BRAND_DIR/packs/manifest.json.
# Exclusions match paths relative to android/, anchored and case-insensitive for
# the manifest name: ^assets/pack/ and ^AndroidManifest\.xml$ (so assets/packaged-extra
# is kept). The destination is updated in place; it is not deleted wholesale.

if(NOT DEFINED SOURCE_ANDROID_DIR OR NOT DEFINED DEST_DIR OR NOT DEFINED MANIFEST_FILE
        OR NOT DEFINED BRAND_DIR)
    message(FATAL_ERROR "AssembleAndroidPackage.cmake: missing required -D variables")
endif()

# Optional -D KLAMSY_BUILTIN_PACK (default ON): OFF skips the brand pack copy, same as
# the desktop side's KLAMSY_BUILTIN_PACK_DIR being empty.
if(NOT DEFINED KLAMSY_BUILTIN_PACK)
    set(KLAMSY_BUILTIN_PACK ON)
endif()

file(MAKE_DIRECTORY "${DEST_DIR}")

include("${CMAKE_CURRENT_LIST_DIR}/AndroidPackageExclusions.cmake")

# Relative path of src under root, with forward slashes.
function(klamsy_rel_path out_var src root)
    file(RELATIVE_PATH _rel "${root}" "${src}")
    string(REPLACE "\\" "/" _rel "${_rel}")
    set(${out_var} "${_rel}" PARENT_SCOPE)
endfunction()

function(klamsy_is_excluded out_var rel)
    klamsy_android_package_is_excluded(_skip "${rel}")
    set(${out_var} "${_skip}" PARENT_SCOPE)
endfunction()


# On case-insensitive filesystems, remove a destination path that matches only by case
# so the subsequent copy creates the exact new spelling.
function(klamsy_remove_case_collision dst)
    if(NOT APPLE AND NOT WIN32)
        return()
    endif()
    get_filename_component(_dir "${dst}" DIRECTORY)
    get_filename_component(_want "${dst}" NAME)
    if(NOT EXISTS "${_dir}")
        return()
    endif()
    # EXISTS is case-insensitive here; compare directory-entry names and remove a
    # different spelling so the following copy creates the exact destination path.
    string(TOLOWER "${_want}" _want_lc)
    file(GLOB _neighbors LIST_DIRECTORIES false "${_dir}/*")
    foreach(_n IN LISTS _neighbors)
        get_filename_component(_name "${_n}" NAME)
        string(TOLOWER "${_name}" _name_lc)
        if(_name_lc STREQUAL _want_lc AND NOT _name STREQUAL _want)
            file(REMOVE "${_n}")
        endif()
    endforeach()
endfunction()


set(_klamsy_expected_files "")

# Copy android/ files that are not excluded.
file(GLOB_RECURSE _klamsy_android_files LIST_DIRECTORIES false
    "${SOURCE_ANDROID_DIR}/*")
foreach(_src IN LISTS _klamsy_android_files)
    klamsy_rel_path(_rel "${_src}" "${SOURCE_ANDROID_DIR}")
    klamsy_is_excluded(_skip "${_rel}")
    if(_skip)
        continue()
    endif()
    set(_dst "${DEST_DIR}/${_rel}")
    get_filename_component(_dst_dir "${_dst}" DIRECTORY)
    file(MAKE_DIRECTORY "${_dst_dir}")
    klamsy_remove_case_collision("${_dst}")
    execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_src}" "${_dst}"
        RESULT_VARIABLE _copy_rc)
    if(_copy_rc)
        message(FATAL_ERROR "AssembleAndroidPackage: copy failed ${_src} -> ${_dst}")
    endif()
    list(APPEND _klamsy_expected_files "${_dst}")
endforeach()

# Generated manifest always wins.
configure_file("${MANIFEST_FILE}" "${DEST_DIR}/AndroidManifest.xml" COPYONLY)
list(APPEND _klamsy_expected_files "${DEST_DIR}/AndroidManifest.xml")

# Brand launcher icons and other res/ overlays.
if(EXISTS "${BRAND_DIR}/res")
    file(GLOB_RECURSE _klamsy_brand_res LIST_DIRECTORIES false "${BRAND_DIR}/res/*")
    foreach(_src IN LISTS _klamsy_brand_res)
        klamsy_rel_path(_rel "${_src}" "${BRAND_DIR}/res")
        set(_dst "${DEST_DIR}/res/${_rel}")
        get_filename_component(_dst_dir "${_dst}" DIRECTORY)
        file(MAKE_DIRECTORY "${_dst_dir}")
        klamsy_remove_case_collision("${_dst}")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_src}" "${_dst}"
            RESULT_VARIABLE _copy_rc)
        if(_copy_rc)
            message(FATAL_ERROR "AssembleAndroidPackage: copy failed ${_src} -> ${_dst}")
        endif()
        list(APPEND _klamsy_expected_files "${_dst}")
    endforeach()
endif()

# Android picks the app's language from the phone's list only among the languages the APK has a
# resource for, and offers those of locale_config.xml in its per-app language setting
string(REPLACE "," ";" _klamsy_languages "${KLAMSY_LANGUAGES}")
set(_klamsy_xml_head "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n")
set(_klamsy_locales "    <locale android:name=\"en\"/>\n")
foreach(_language IN LISTS _klamsy_languages)
    string(APPEND _klamsy_locales "    <locale android:name=\"${_language}\"/>\n")
    set(_dst "${DEST_DIR}/res/values-${_language}/klamsy_language.xml")
    # file(CONFIGURE) leaves an unchanged file alone, so nothing is rebuilt for it
    file(CONFIGURE OUTPUT "${_dst}" CONTENT
        "${_klamsy_xml_head}<resources>\n    <string name=\"klamsy_language\">${_language}</string>\n</resources>\n"
        @ONLY)
    list(APPEND _klamsy_expected_files "${_dst}")
endforeach()
set(_dst "${DEST_DIR}/res/xml/locale_config.xml")
file(CONFIGURE OUTPUT "${_dst}" CONTENT
    "${_klamsy_xml_head}<!-- Languages offered under Settings > Apps > Language (Android 13 and later). -->\n<locale-config xmlns:android=\"http://schemas.android.com/apk/res/android\">\n${_klamsy_locales}</locale-config>\n"
    @ONLY)
list(APPEND _klamsy_expected_files "${_dst}")

# Built-in pack: only when KLAMSY_BUILTIN_PACK is ON and the brand ships
# packs/manifest.json (same rule as desktop).
if(KLAMSY_BUILTIN_PACK AND EXISTS "${BRAND_DIR}/packs/manifest.json")
    file(GLOB_RECURSE _klamsy_brand_packs LIST_DIRECTORIES false "${BRAND_DIR}/packs/*")
    foreach(_src IN LISTS _klamsy_brand_packs)
        klamsy_rel_path(_rel "${_src}" "${BRAND_DIR}/packs")
        set(_dst "${DEST_DIR}/assets/pack/${_rel}")
        get_filename_component(_dst_dir "${_dst}" DIRECTORY)
        file(MAKE_DIRECTORY "${_dst_dir}")
        klamsy_remove_case_collision("${_dst}")
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_src}" "${_dst}"
            RESULT_VARIABLE _copy_rc)
        if(_copy_rc)
            message(FATAL_ERROR "AssembleAndroidPackage: copy failed ${_src} -> ${_dst}")
        endif()
        list(APPEND _klamsy_expected_files "${_dst}")
    endforeach()
else()
    # Brand has no pack: drop any leftover assets/pack from a previous brand assemble.
    if(EXISTS "${DEST_DIR}/assets/pack")
        file(REMOVE_RECURSE "${DEST_DIR}/assets/pack")
    endif()
endif()

# Remove destination files that are no longer expected (edits/deletes under android/).
# Case-only renames are handled before copy (klamsy_remove_case_collision); cleanup requires
# an exact path match so a wrong-cased leftover cannot linger.
file(GLOB_RECURSE _klamsy_dest_files LIST_DIRECTORIES false "${DEST_DIR}/*")
foreach(_dst IN LISTS _klamsy_dest_files)
    klamsy_rel_path(_rel "${_dst}" "${DEST_DIR}")
    if(_rel STREQUAL ".assembled")
        continue()
    endif()
    list(FIND _klamsy_expected_files "${_dst}" _idx)
    if(_idx EQUAL -1)
        file(REMOVE "${_dst}")
    endif()
endforeach()

file(TOUCH "${DEST_DIR}/.assembled")
