cmake_minimum_required(VERSION 3.16)

# Desktop unit test for detectorconfig.cpp (how a model pack's manifest configures the detector).
project(detector-config-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Test)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(tst_detectorconfig
    tst_detectorconfig.cpp
    "${APP_DIR}/src/detection/detectorconfig.cpp"
    "${APP_DIR}/src/detection/detectionselect.cpp"
)
target_include_directories(tst_detectorconfig PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS})
target_link_libraries(tst_detectorconfig PRIVATE Qt6::Core Qt6::Test)

enable_testing()
add_test(NAME tst_detectorconfig COMMAND tst_detectorconfig)
