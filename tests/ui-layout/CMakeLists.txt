cmake_minimum_required(VERSION 3.16)

# Desktop test of the QML pages' layout: each page is shown in a window of a phone's size, upright
# and on its side, and measured (nothing outside the window, dialogs centred, every button
# reachable). It can also compare each page with a saved picture, see tst_uilayout.cpp.
project(ui-layout-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Test)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

add_executable(tst_uilayout
    tst_uilayout.cpp
    ../../src/app/appfeatures.cpp
    ../../src/app/appfeatures.h
    ../../src/app/brandtheme.cpp
    ../../src/app/brandtheme.h
    ../../src/data/classlistmodel.cpp
    ../../src/data/classlistmodel.h)
target_include_directories(tst_uilayout PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS})
target_compile_definitions(tst_uilayout PRIVATE
    TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    APP_DIR="${APP_DIR}")
target_link_libraries(tst_uilayout PRIVATE Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Test)

enable_testing()
add_test(NAME tst_uilayout COMMAND tst_uilayout)

# Optional brand layout scenes: brand/*/tests/ui-layout/scenes (private brands).
# Single directory only — fail configure if more than one brand contributes scenes.
file(GLOB _brand_ui_layout_dirs "${APP_DIR}/brand/*/tests/ui-layout/scenes")
list(LENGTH _brand_ui_layout_dirs _brand_ui_layout_count)
if(_brand_ui_layout_count GREATER 1)
    message(FATAL_ERROR
        "ui-layout: expected at most one brand/*/tests/ui-layout/scenes dir, found "
        "${_brand_ui_layout_count}: ${_brand_ui_layout_dirs}")
elseif(_brand_ui_layout_count EQUAL 1)
    list(GET _brand_ui_layout_dirs 0 _brand_ui_layout_scenes)
    target_compile_definitions(tst_uilayout PRIVATE
        BRAND_UI_LAYOUT_SCENES="${_brand_ui_layout_scenes}")
    message(STATUS "ui-layout brand scenes: ${_brand_ui_layout_scenes}")
endif()
