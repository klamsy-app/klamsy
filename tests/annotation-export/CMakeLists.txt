cmake_minimum_required(VERSION 3.16)

# Desktop unit test for annotationexport.cpp (YOLO + COCO zip export).
project(annotation-export-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Xml Test)
# Qt 6.9 and newer declare the private headers only on request; older Qt has them with Core.
find_package(Qt6 OPTIONAL_COMPONENTS CorePrivate)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(tst_annotationexport
    tst_annotationexport.cpp
    "${APP_DIR}/src/data/annotationexport.cpp"
)
target_include_directories(tst_annotationexport PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS})
target_link_libraries(tst_annotationexport PRIVATE Qt6::Core Qt6::Gui Qt6::CorePrivate Qt6::Xml Qt6::Test)

enable_testing()
add_test(NAME tst_annotationexport COMMAND tst_annotationexport)
