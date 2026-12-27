cmake_minimum_required(VERSION 3.16)

# The app's DataController, as it is, switching between projects: what is done to a photo's
# boxes in one project leaves the other projects' boxes as they were.
project(project-switch-test LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Qml Sql Test Xml Concurrent)
# Qt 6.9 and newer declare the private headers only on request; older Qt has them with Core.
find_package(Qt6 OPTIONAL_COMPONENTS CorePrivate)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
get_filename_component(APP_DIR "${APP_DIR}" ABSOLUTE)
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

# brand.h: the packs of this test are cloud packs, whatever the brand.
set(BRAND_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/Brand.cmake")
set(BRAND_CLOUD_PACKS_VALUE true)
configure_file("${APP_DIR}/brand/brand.h.in" "${CMAKE_CURRENT_BINARY_DIR}/brand/brand.h" @ONLY)

set(MINIZ_DIR "${APP_DIR}/third_party/miniz")
include("${APP_DIR}/cmake/Miniz.cmake")

add_executable(tst_projectswitch
    tst_projectswitch.cpp
    stub_deps.cpp
    "${APP_DIR}/src/data/dataobject.cpp"
    "${APP_DIR}/src/data/dataobject.h"
    "${APP_DIR}/src/data/sqldatamanager.cpp"
    "${APP_DIR}/src/data/projectstore.cpp"
    "${APP_DIR}/src/data/annotationexport.cpp"
    "${APP_DIR}/src/data/imagedata.cpp"
    "${APP_DIR}/src/data/imagedata.h"
    "${APP_DIR}/src/upload/uploaddestination.cpp"
    "${APP_DIR}/src/upload/huggingfaceupload.cpp"
    "${APP_DIR}/src/upload/huggingfaceupload.h"
    "${APP_DIR}/src/cloud/cloudapi.h"
    "${APP_DIR}/src/packs/packmanager.cpp"
    "${APP_DIR}/src/packs/packlibrary.cpp"
    "${APP_DIR}/src/packs/zipextract.cpp"
    "${APP_DIR}/src/detection/modelpack.cpp"
    "${APP_DIR}/src/detection/detectorconfig.cpp"
    "${APP_DIR}/src/cloud/cloudmodel.cpp"
    "${APP_DIR}/src/cloud/cloudwizard.cpp"
    "${APP_DIR}/src/cloud/googlecloud.cpp"
    "${APP_DIR}/src/cloud/cloudconfig.cpp"
    "${APP_DIR}/src/upload/aimodelcontroller.cpp"
    "${APP_DIR}/src/upload/aimodelcontroller.h"
    "${APP_DIR}/src/upload/uploadmanager.cpp"
    ../upload-destination/test_aimodelcontroller.h
)
target_include_directories(tst_projectswitch PRIVATE
    "${APP_DIR}" ${KLAMSY_SOURCE_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/brand"
    "${CMAKE_CURRENT_SOURCE_DIR}/../upload-destination")
target_link_libraries(tst_projectswitch PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Sql Qt6::Test Qt6::Xml Qt6::Concurrent
    Qt6::CorePrivate miniz)

enable_testing()
add_test(NAME tst_projectswitch COMMAND tst_projectswitch)
