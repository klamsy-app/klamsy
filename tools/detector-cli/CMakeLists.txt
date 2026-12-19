cmake_minimum_required(VERSION 3.16)

# Desktop command-line runner for OnnxDetector: runs the app's detector code on photos and
# prints the detections as JSON, so a change to the detector can be compared with a baseline.
project(detector-cli LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui)

# Path to ONNX Runtime for this desktop (contains include/ and lib/), e.g. the
# _deps/onnxruntime-osx-arm64-1.16.3 folder that the app's desktop build downloads
set(ONNXRUNTIME_ROOT "" CACHE PATH "ONNX Runtime folder with include/ and lib/")
if(NOT ONNXRUNTIME_ROOT)
    message(FATAL_ERROR "Set -DONNXRUNTIME_ROOT=<unpacked onnxruntime release>")
endif()
find_library(ONNXRUNTIME_LIB onnxruntime PATHS "${ONNXRUNTIME_ROOT}/lib" NO_DEFAULT_PATH REQUIRED)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(detector-cli
    main.cpp
    "${APP_DIR}/src/detection/onnxdetector.cpp"
    "${APP_DIR}/src/detection/detectionselect.cpp"
    "${APP_DIR}/src/detection/modelpack.cpp"
    "${APP_DIR}/src/detection/detectorconfig.cpp"
    "${APP_DIR}/src/cloud/cloudmodel.cpp"
)
target_include_directories(detector-cli PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS} "${ONNXRUNTIME_ROOT}/include")
target_link_libraries(detector-cli PRIVATE Qt6::Core Qt6::Gui "${ONNXRUNTIME_LIB}")
set_target_properties(detector-cli PROPERTIES BUILD_RPATH "${ONNXRUNTIME_ROOT}/lib")
