# Vendored miniz (zip reader + inflate + CRC-32). No find_package(ZLIB); Qt and
# Windows desktop builds do not ship a ZLIB CMake package. Archive writing stays
# off via MINIZ_NO_DEFLATE_APIS. MINIZ_DIR must be set to third_party/miniz before
# including this file.
if(NOT DEFINED MINIZ_DIR)
    message(FATAL_ERROR "MINIZ_DIR must be set before including Miniz.cmake")
endif()
if(NOT TARGET miniz)
    add_library(miniz STATIC "${MINIZ_DIR}/miniz.c")
    target_include_directories(miniz PUBLIC "${MINIZ_DIR}")
    target_compile_definitions(miniz PUBLIC
        MINIZ_NO_STDIO
        MINIZ_NO_TIME
        MINIZ_NO_DEFLATE_APIS)
endif()
