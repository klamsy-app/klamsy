cmake_minimum_required(VERSION 3.16)

# The memory of examples, with a fake model instead of a real one.
project(example-memory-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Sql Test Xml)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(tst_examplememory
    tst_examplememory.cpp
    fakefingerprinter.h
    "${APP_DIR}/src/data/projectstore.cpp"
    "${APP_DIR}/src/memory/examplematch.cpp"
    "${APP_DIR}/src/memory/examplestore.cpp"
    "${APP_DIR}/src/memory/objectlinks.cpp"
)
target_include_directories(tst_examplememory PRIVATE ${KLAMSY_SOURCE_DIRS})
target_link_libraries(tst_examplememory PRIVATE Qt6::Core Qt6::Gui Qt6::Sql Qt6::Test Qt6::Xml)

enable_testing()
add_test(NAME tst_examplememory COMMAND tst_examplememory)
