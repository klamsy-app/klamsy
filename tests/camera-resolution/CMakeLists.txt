cmake_minimum_required(VERSION 3.16)

# Desktop unit test for cameraresolution.h (still picker + crop maths).
project(camera-resolution-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Test)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(tst_cameraresolution
    tst_cameraresolution.cpp
)
target_include_directories(tst_cameraresolution PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS})
target_link_libraries(tst_cameraresolution PRIVATE Qt6::Core Qt6::Gui Qt6::Test)

enable_testing()
add_test(NAME tst_cameraresolution COMMAND tst_cameraresolution)
