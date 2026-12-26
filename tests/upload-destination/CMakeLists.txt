cmake_minimum_required(VERSION 3.16)

# Desktop unit test for uploaddestination.cpp (none + gcp request builders),
# selectUnsentFullImages SQL, and AiModelController fatal-stop wait.
project(upload-destination-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Qml Sql Test Xml Concurrent)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

# brand.h is generated at configure time (same values as the app); javanativeutils.h needs it.
set(BRAND_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/Brand.cmake")
# These suites use every target, whatever the brand; upload-targets below tests a limited brand.
set(BRAND_UPLOAD_TARGETS "")
configure_file(
    "${APP_DIR}/brand/brand.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/brand/brand.h"
    @ONLY
)

add_executable(tst_uploaddestination
    tst_uploaddestination.cpp
    test_aimodelcontroller.h
    stub_datacontroller.cpp
    "${APP_DIR}/src/upload/uploaddestination.cpp"
    "${APP_DIR}/src/upload/huggingfaceupload.cpp"
    "${APP_DIR}/src/upload/huggingfaceupload.h"
    "${APP_DIR}/src/cloud/cloudconfig.cpp"
    "${APP_DIR}/src/data/sqldatamanager.cpp"
    "${APP_DIR}/src/data/projectstore.cpp"
    "${APP_DIR}/src/upload/aimodelcontroller.cpp"
    "${APP_DIR}/src/upload/uploadmanager.cpp"
    "${APP_DIR}/src/upload/aimodelcontroller.h"
    "${APP_DIR}/src/cloud/cloudapi.h"
    "${APP_DIR}/src/data/dataobject.h"
)
target_include_directories(tst_uploaddestination PRIVATE
    "${APP_DIR}"
    ${KLAMSY_SOURCE_DIRS}
    "${CMAKE_CURRENT_BINARY_DIR}/brand")
target_link_libraries(tst_uploaddestination PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Sql Qt6::Test Qt6::Xml Qt6::Concurrent)

# The same test for a brand that allows every target and for one that allows only its own cloud.
set(BRAND_UPLOAD_TARGETS "gcp")
configure_file("${APP_DIR}/brand/brand.h.in" "${CMAKE_CURRENT_BINARY_DIR}/brand-limited/brand.h" @ONLY)
get_target_property(_test_sources tst_uploaddestination SOURCES)
list(REMOVE_ITEM _test_sources tst_uploaddestination.cpp)
enable_testing()
foreach(_brand brand brand-limited)
    set(_test tst_uploadtargets_${_brand})
    add_executable(${_test} tst_uploadtargets.cpp ${_test_sources})
    qt_add_resources(${_test} cloud_config PREFIX /config BASE "${CMAKE_CURRENT_SOURCE_DIR}"
        FILES cloud-config.json)
    target_include_directories(${_test} PRIVATE
        "${APP_DIR}" ${KLAMSY_SOURCE_DIRS} "${CMAKE_CURRENT_BINARY_DIR}/${_brand}")
    target_link_libraries(${_test} PRIVATE
        Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Sql Qt6::Test Qt6::Xml Qt6::Concurrent)
    add_test(NAME ${_test} COMMAND ${_test})
endforeach()
add_test(NAME tst_uploaddestination COMMAND tst_uploaddestination)

# The real send loop against a server on localhost.
add_executable(tst_sendloop
    tst_sendloop.cpp
    test_aimodelcontroller.h
    stub_datacontroller.cpp
    "${APP_DIR}/src/upload/uploaddestination.cpp"
    "${APP_DIR}/src/upload/huggingfaceupload.cpp"
    "${APP_DIR}/src/cloud/cloudconfig.cpp"
    "${APP_DIR}/src/data/sqldatamanager.cpp"
    "${APP_DIR}/src/data/projectstore.cpp"
    "${APP_DIR}/src/upload/aimodelcontroller.cpp"
    "${APP_DIR}/src/upload/uploadmanager.cpp"
    "${APP_DIR}/src/upload/aimodelcontroller.h"
    "${APP_DIR}/src/cloud/cloudapi.h"
    "${APP_DIR}/src/data/dataobject.h"
)
target_include_directories(tst_sendloop PRIVATE
    "${APP_DIR}"
    ${KLAMSY_SOURCE_DIRS}
    "${CMAKE_CURRENT_BINARY_DIR}/brand")
target_link_libraries(tst_sendloop PRIVATE
    Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Sql Qt6::Test Qt6::Xml Qt6::Concurrent)
add_test(NAME tst_sendloop COMMAND tst_sendloop)
