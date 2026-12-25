cmake_minimum_required(VERSION 3.19)

# The model that makes fingerprints: its description, the picture it gets and ONNX Runtime.
# Takes ONNX Runtime as the desktop app does: from ONNXRUNTIME_ROOT, else downloaded once.
project(fingerprint-model-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Concurrent Core Gui Sql Test Xml)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")
if(NOT ONNXRUNTIME_ROOT AND DEFINED ENV{ONNXRUNTIME_ROOT})
    set(ONNXRUNTIME_ROOT "$ENV{ONNXRUNTIME_ROOT}" CACHE PATH "Unpacked ONNX Runtime")
endif()
include("${APP_DIR}/cmake/OnnxRuntimeDesktop.cmake")

add_executable(tst_fingerprintmodel
    tst_fingerprintmodel.cpp
    tinymodel.h
    "${APP_DIR}/src/memory/examplestore.cpp"
    "${APP_DIR}/src/memory/fingerprintmodel.cpp"
    "${APP_DIR}/src/memory/onnxfingerprinter.cpp"
)
target_include_directories(tst_fingerprintmodel PRIVATE ${KLAMSY_SOURCE_DIRS})
target_link_libraries(tst_fingerprintmodel PRIVATE
    Qt6::Concurrent Qt6::Core Qt6::Gui Qt6::Sql Qt6::Test Qt6::Xml onnxruntime)
set_target_properties(tst_fingerprintmodel PROPERTIES BUILD_RPATH "${ONNXRUNTIME_LIB_DIR}")
if(WIN32)
    add_custom_command(TARGET tst_fingerprintmodel POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_FILE:onnxruntime> $<TARGET_FILE_DIR:tst_fingerprintmodel>)
endif()

enable_testing()
add_test(NAME tst_fingerprintmodel COMMAND tst_fingerprintmodel)
