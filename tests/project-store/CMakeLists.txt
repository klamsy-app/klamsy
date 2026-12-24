cmake_minimum_required(VERSION 3.16)

# Projects: the database migration.
project(project-store-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Sql Test Xml)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

set(BRAND_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/Brand.cmake")
configure_file(
    "${APP_DIR}/brand/brand.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/brand/brand.h"
    @ONLY
)

add_executable(tst_projectstore
    tst_projectstore.cpp
    "${APP_DIR}/src/data/projectstore.cpp"
)
target_include_directories(tst_projectstore PRIVATE
    "${APP_DIR}"
    ${KLAMSY_SOURCE_DIRS}
    "${CMAKE_CURRENT_BINARY_DIR}/brand")
target_link_libraries(tst_projectstore PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Sql Qt6::Test Qt6::Xml)

enable_testing()
add_test(NAME tst_projectstore COMMAND tst_projectstore)
