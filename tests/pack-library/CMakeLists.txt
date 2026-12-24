cmake_minimum_required(VERSION 3.16)

# Desktop unit test for packlibrary.cpp (listing installed model packs, installing a .zip).
project(pack-library-test LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Test)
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

add_executable(tst_packlibrary
    tst_packlibrary.cpp
    "${APP_DIR}/src/packs/packlibrary.cpp"
    "${APP_DIR}/src/packs/zipextract.cpp"
    "${APP_DIR}/src/detection/modelpack.cpp"
    "${APP_DIR}/src/detection/detectorconfig.cpp"
    "${APP_DIR}/src/cloud/cloudmodel.cpp"
)
target_include_directories(tst_packlibrary PRIVATE
    "${APP_DIR}" ${KLAMSY_SOURCE_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/brand")
target_compile_definitions(tst_packlibrary PRIVATE
    PACK_FIXTURE_BUILTIN="${APP_DIR}/android/assets/pack"
    PACK_FIXTURE_COCO_DEMO="${APP_DIR}/packs/coco-demo"
)
target_link_libraries(tst_packlibrary PRIVATE Qt6::Core Qt6::Gui Qt6::CorePrivate Qt6::Test miniz)

enable_testing()
add_test(NAME tst_packlibrary COMMAND tst_packlibrary)
