cmake_minimum_required(VERSION 3.16)

# Desktop unit test for cloudmodel.cpp (cloud packs: the request sent and the answer read).
project(cloud-model-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Test)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(tst_cloudmodel
    tst_cloudmodel.cpp
    "${APP_DIR}/src/cloud/cloudmodel.cpp"
)
target_include_directories(tst_cloudmodel PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS})
target_link_libraries(tst_cloudmodel PRIVATE Qt6::Core Qt6::Test)

enable_testing()
add_test(NAME tst_cloudmodel COMMAND tst_cloudmodel)
