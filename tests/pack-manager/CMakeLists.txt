cmake_minimum_required(VERSION 3.16)

# PackManager cloud API-key storage (per pack, migration from per-host keys).
project(pack-manager-test LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Concurrent Test)
# Qt 6.9 and newer declare the private headers only on request; older Qt has them with Core.
find_package(Qt6 OPTIONAL_COMPONENTS CorePrivate)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
get_filename_component(APP_DIR "${APP_DIR}" ABSOLUTE)
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

# brand.h: these suites use cloud packs, whatever the brand.
set(BRAND_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/Brand.cmake")
set(BRAND_CLOUD_PACKS_VALUE true)
configure_file("${APP_DIR}/brand/brand.h.in" "${CMAKE_CURRENT_BINARY_DIR}/brand/brand.h" @ONLY)

set(MINIZ_DIR "${APP_DIR}/third_party/miniz")
include("${APP_DIR}/cmake/Miniz.cmake")

add_executable(tst_packmanager
    tst_packmanager.cpp
    stub_deps.cpp
    "${APP_DIR}/src/packs/packmanager.cpp"
    "${APP_DIR}/src/packs/packlibrary.cpp"
    "${APP_DIR}/src/packs/zipextract.cpp"
    "${APP_DIR}/src/detection/modelpack.cpp"
    "${APP_DIR}/src/detection/detectorconfig.cpp"
    "${APP_DIR}/src/cloud/cloudmodel.cpp"
    "${APP_DIR}/src/cloud/cloudwizard.cpp"
)
target_include_directories(tst_packmanager PRIVATE
    "${APP_DIR}" ${KLAMSY_SOURCE_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/brand")
target_link_libraries(tst_packmanager PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Concurrent Qt6::CorePrivate Qt6::Test miniz)

# The same sources in a brand that recognises only on the device.
set(BRAND_CLOUD_PACKS_VALUE false)
configure_file("${APP_DIR}/brand/brand.h.in" "${CMAKE_CURRENT_BINARY_DIR}/brand-device-only/brand.h" @ONLY)
get_target_property(_test_sources tst_packmanager SOURCES)
list(REMOVE_ITEM _test_sources tst_packmanager.cpp stub_deps.cpp)
add_executable(tst_deviceonly tst_deviceonly.cpp ${_test_sources})
target_include_directories(tst_deviceonly PRIVATE
    "${APP_DIR}" ${KLAMSY_SOURCE_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/brand-device-only")
target_link_libraries(tst_deviceonly PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Concurrent Qt6::CorePrivate Qt6::Test miniz)

enable_testing()
add_test(NAME tst_deviceonly COMMAND tst_deviceonly)
add_test(NAME tst_packmanager COMMAND tst_packmanager)
