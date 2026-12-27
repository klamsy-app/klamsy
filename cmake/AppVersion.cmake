# The version of the app: BRAND_VERSION from brand.cmake, or the project() version.
# Android and macOS order builds by an integer: major * 10000 + minor * 100 + patch.
function(klamsy_app_version version_out code_out)
    if(DEFINED BRAND_VERSION)
        set(version "${BRAND_VERSION}")
    else()
        set(version "${PROJECT_VERSION}")
    endif()
    # No leading zeros: math() rejects some of them, and 1.04.0 would read as another version.
    if(NOT version MATCHES "^(0|[1-9][0-9]*)\\.(0|[1-9][0-9]?)\\.(0|[1-9][0-9]?)$")
        message(FATAL_ERROR
            "The app version '${version}' must be major.minor.patch, with minor and patch below 100")
    endif()
    math(EXPR code "(${CMAKE_MATCH_1} * 100 + ${CMAKE_MATCH_2}) * 100 + ${CMAKE_MATCH_3}")
    set(${version_out} "${version}" PARENT_SCOPE)
    set(${code_out} "${code}" PARENT_SCOPE)
endfunction()
