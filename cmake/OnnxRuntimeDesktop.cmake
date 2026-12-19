# ONNX Runtime for desktop builds. Uses the unpacked ONNX Runtime in ONNXRUNTIME_ROOT (include/,
# lib/), or, when that is empty, downloads Microsoft's NuGet package Microsoft.ML.OnnxRuntime once
# into the build directory, checks its SHA-256 and unpacks the headers and the library for this
# platform into the same layout. Defines the imported target onnxruntime.

set(ONNXRUNTIME_VERSION 1.16.3)
set(ONNXRUNTIME_ROOT "" CACHE PATH
    "Unpacked ONNX Runtime ${ONNXRUNTIME_VERSION} (include/, lib/); downloaded when empty")

if(NOT ONNXRUNTIME_ROOT)
    string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _ort_arch)
    if(APPLE AND CMAKE_OSX_ARCHITECTURES)
        list(LENGTH CMAKE_OSX_ARCHITECTURES _ort_arch_count)
        if(_ort_arch_count GREATER 1)
            message(FATAL_ERROR "Several CMAKE_OSX_ARCHITECTURES: set -DONNXRUNTIME_ROOT to a matching ONNX Runtime.")
        endif()
        set(_ort_arch "${CMAKE_OSX_ARCHITECTURES}")
    endif()

    # NuGet runtime identifier of this platform, and the library file names: the one to link and
    # the one the executable loads (the library's install name / soname).
    if(APPLE AND _ort_arch MATCHES "^(arm64|aarch64)$")
        set(_ort_rid osx-arm64)
    elseif(APPLE AND _ort_arch MATCHES "^(x86_64|amd64)$")
        set(_ort_rid osx-x64)
    elseif(WIN32 AND _ort_arch MATCHES "^(arm64|aarch64)$")
        set(_ort_rid win-arm64)
    elseif(WIN32 AND _ort_arch MATCHES "^(x86_64|amd64)$")
        set(_ort_rid win-x64)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _ort_arch MATCHES "^(arm64|aarch64)$")
        set(_ort_rid linux-arm64)
    elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND _ort_arch MATCHES "^(x86_64|amd64)$")
        set(_ort_rid linux-x64)
    else()
        message(FATAL_ERROR
            "No ONNX Runtime build is known for ${CMAKE_SYSTEM_NAME}/${CMAKE_SYSTEM_PROCESSOR}. "
            "Pass -DONNXRUNTIME_ROOT=<folder with include/ and lib/>.")
    endif()
    if(APPLE)
        set(_ort_loaded_name libonnxruntime.${ONNXRUNTIME_VERSION}.dylib)
    elseif(NOT WIN32)
        set(_ort_loaded_name libonnxruntime.so.${ONNXRUNTIME_VERSION})
    endif()

    set(_ort_dir ${CMAKE_BINARY_DIR}/_deps)
    set(_ort_root ${_ort_dir}/onnxruntime-${_ort_rid}-${ONNXRUNTIME_VERSION})
    # The folder is filled under another name and renamed at the end, so an interrupted
    # configure leaves no half-filled folder behind that a later configure would accept.
    if(NOT EXISTS ${_ort_root})
        set(_ort_package ${_ort_dir}/microsoft.ml.onnxruntime.${ONNXRUNTIME_VERSION}.nupkg)
        set(_ort_unpacked ${_ort_dir}/microsoft.ml.onnxruntime.${ONNXRUNTIME_VERSION})
        set(_ort_staging ${_ort_root}.part)
        file(REMOVE_RECURSE ${_ort_unpacked} ${_ort_staging})
        message(STATUS "Downloading Microsoft.ML.OnnxRuntime ${ONNXRUNTIME_VERSION} from nuget.org")
        file(DOWNLOAD
            https://api.nuget.org/v3-flatcontainer/microsoft.ml.onnxruntime/${ONNXRUNTIME_VERSION}/microsoft.ml.onnxruntime.${ONNXRUNTIME_VERSION}.nupkg
            ${_ort_package}
            EXPECTED_HASH SHA256=84d247f3650fa15c00a4568a80f304050e1da4dca540bbe6d17493da8350242a
            TLS_VERIFY ON)
        file(ARCHIVE_EXTRACT INPUT ${_ort_package} DESTINATION ${_ort_unpacked}
            PATTERNS build/native/include runtimes/${_ort_rid}/native LICENSE ThirdPartyNotices.txt)
        file(MAKE_DIRECTORY ${_ort_staging})
        file(RENAME ${_ort_unpacked}/build/native/include ${_ort_staging}/include)
        file(RENAME ${_ort_unpacked}/runtimes/${_ort_rid}/native ${_ort_staging}/lib)
        file(RENAME ${_ort_unpacked}/LICENSE ${_ort_staging}/LICENSE)
        file(RENAME ${_ort_unpacked}/ThirdPartyNotices.txt ${_ort_staging}/ThirdPartyNotices.txt)
        if(_ort_loaded_name)
            file(GLOB _ort_lib ${_ort_staging}/lib/libonnxruntime.*)
            file(RENAME ${_ort_lib} ${_ort_staging}/lib/${_ort_loaded_name})
            file(CREATE_LINK ${_ort_loaded_name} ${_ort_lib} SYMBOLIC)
        endif()
        file(RENAME ${_ort_staging} ${_ort_root})
        file(REMOVE_RECURSE ${_ort_package} ${_ort_unpacked})
    endif()
else()
    set(_ort_root ${ONNXRUNTIME_ROOT})
endif()

if(NOT EXISTS ${_ort_root}/include/onnxruntime_cxx_api.h)
    message(FATAL_ERROR "${_ort_root} is not an unpacked ONNX Runtime release: include/onnxruntime_cxx_api.h is missing.")
endif()

add_library(onnxruntime SHARED IMPORTED)
set_target_properties(onnxruntime PROPERTIES INTERFACE_INCLUDE_DIRECTORIES ${_ort_root}/include)
if(WIN32)
    set_target_properties(onnxruntime PROPERTIES
        IMPORTED_LOCATION ${_ort_root}/lib/onnxruntime.dll
        IMPORTED_IMPLIB ${_ort_root}/lib/onnxruntime.lib)
elseif(APPLE)
    set_target_properties(onnxruntime PROPERTIES IMPORTED_LOCATION ${_ort_root}/lib/libonnxruntime.dylib)
else()
    set_target_properties(onnxruntime PROPERTIES IMPORTED_LOCATION ${_ort_root}/lib/libonnxruntime.so)
endif()
set(ONNXRUNTIME_LIB_DIR ${_ort_root}/lib)
