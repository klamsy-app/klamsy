cmake_minimum_required(VERSION 3.16)

# Desktop offscreen golden-screenshot suite for Klamsy (goldens made with Qt 6.7.3).
project(visual-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Qml Quick QuickControls2 Svg Test)
find_package(Python3 COMPONENTS Interpreter)
find_package(Qt6 REQUIRED COMPONENTS LinguistTools)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")
set(KLAMSY_SOURCE_ROOT "${APP_DIR}")
include("${APP_DIR}/cmake/SourceDirs.cmake")

set(VISUAL_RESOURCES
    "${APP_DIR}/resources/icons/material/NO.svg"
    "${APP_DIR}/resources/icons/material/OK.svg"
    "${APP_DIR}/resources/icons/material/OK2.svg"
    "${APP_DIR}/resources/icons/material/add.svg"
    "${APP_DIR}/resources/icons/material/add_box.svg"
    "${APP_DIR}/resources/icons/material/arrow_back.svg"
    "${APP_DIR}/resources/icons/material/backup.svg"
    "${APP_DIR}/resources/icons/material/build.svg"
    "${APP_DIR}/resources/icons/material/capture.svg"
    "${APP_DIR}/resources/icons/material/change_cam.svg"
    "${APP_DIR}/resources/icons/material/cleaning_services.svg"
    "${APP_DIR}/resources/icons/material/close.svg"
    "${APP_DIR}/resources/icons/material/cloud_sync.svg"
    "${APP_DIR}/resources/icons/material/cloud_upload.svg"
    "${APP_DIR}/resources/icons/material/delete.svg"
    "${APP_DIR}/resources/icons/material/more_horiz.svg"
    "${APP_DIR}/resources/icons/material/description.svg"
    "${APP_DIR}/resources/icons/material/expand_more.svg"
    "${APP_DIR}/resources/icons/material/file_export.svg"
    "${APP_DIR}/resources/icons/material/finger.svg"
    "${APP_DIR}/resources/icons/material/finger_checked.svg"
    "${APP_DIR}/resources/icons/custom/four_dots.svg"
    "${APP_DIR}/resources/icons/material/flash_auto.svg"
    "${APP_DIR}/resources/icons/material/flash_off.svg"
    "${APP_DIR}/resources/icons/material/flash_on.svg"
    "${APP_DIR}/resources/icons/material/flashlight_on.svg"
    "${APP_DIR}/resources/icons/material/grid_off.svg"
    "${APP_DIR}/resources/icons/material/grid_on.svg"
    "${APP_DIR}/resources/icons/material/hand.svg"
    "${APP_DIR}/resources/icons/material/hand_checked.svg"
    "${APP_DIR}/resources/icons/material/info.svg"
    "${APP_DIR}/resources/icons/material/ink_eraser.svg"
    "${APP_DIR}/resources/icons/material/folder.svg"
    "${APP_DIR}/resources/icons/material/label.svg"
    "${APP_DIR}/resources/icons/material/left.svg"
    "${APP_DIR}/resources/icons/material/light.svg"
    "${APP_DIR}/resources/icons/material/list.svg"
    "${APP_DIR}/resources/icons/material/manage_accounts.svg"
    "${APP_DIR}/resources/icons/material/message.svg"
    "${APP_DIR}/resources/icons/material/more_vert.svg"
    "${APP_DIR}/resources/icons/material/navi.svg"
    "${APP_DIR}/resources/icons/material/open.svg"
    "${APP_DIR}/resources/icons/material/pen.svg"
    "${APP_DIR}/resources/icons/material/percent.svg"
    "${APP_DIR}/resources/icons/material/photo.svg"
    "${APP_DIR}/resources/icons/material/photo_camera.svg"
    "${APP_DIR}/resources/icons/material/photo_library.svg"
    "${APP_DIR}/resources/icons/material/preview.svg"
    "${APP_DIR}/resources/icons/material/question.svg"
    "${APP_DIR}/resources/icons/material/remove.svg"
    "${APP_DIR}/resources/icons/material/retake.svg"
    "${APP_DIR}/resources/icons/material/right.svg"
    "${APP_DIR}/resources/icons/material/send-annotations.svg"
    "${APP_DIR}/resources/icons/material/send.svg"
    "${APP_DIR}/resources/icons/material/settings.svg"
    "${APP_DIR}/resources/icons/material/square.svg"
    "${APP_DIR}/resources/icons/material/square_checked.svg"
    "${APP_DIR}/resources/icons/material/statistics.svg"
    "${APP_DIR}/resources/icons/material/sync.svg"
    "${APP_DIR}/resources/icons/material/timer_10_alt_1.svg"
    "${APP_DIR}/resources/icons/material/timer_3_alt_1.svg"
    "${APP_DIR}/resources/icons/material/timer_off.svg"
    "${APP_DIR}/resources/icons/material/tool.svg"
    "${APP_DIR}/resources/icons/material/toolbutton.svg"
    "${APP_DIR}/resources/icons/material/wifi.svg"
    "${APP_DIR}/resources/images/start/placeholder.svg"
)

# Mascot drawings and the UI font keep their source-relative resource paths
# (qml/mascot/…, resources/fonts/…), as the app bundles them.
set(VISUAL_APP_FILES
    "${APP_DIR}/qml/mascot/hello.svg"
    "${APP_DIR}/qml/mascot/camera.svg"
    "${APP_DIR}/qml/mascot/drawing.svg"
    "${APP_DIR}/qml/mascot/oops.svg"
    "${APP_DIR}/qml/mascot/backpack.svg"
    "${APP_DIR}/qml/mascot/parcel.svg"
    "${APP_DIR}/qml/mascot/searching.svg"
    "${APP_DIR}/qml/mascot/yay.svg"
    "${APP_DIR}/resources/fonts/nunito/Nunito-Variable.ttf"
)

qt_add_executable(tst_visual
    tst_visual.cpp
    ../../src/app/appfeatures.cpp
    ../../src/app/appfeatures.h
    ../../src/app/brandtheme.cpp
    ../../src/app/brandtheme.h
    ../../src/data/classlistmodel.cpp
    ../../src/data/classlistmodel.h)

# Icons and images live under resources/ and keep their app resource paths (qrc:/icons/…).
qt_add_resources(tst_visual "visual_assets"
    PREFIX "/"
    BASE "${APP_DIR}/resources"
    FILES ${VISUAL_RESOURCES})
qt_add_resources(tst_visual "visual_app_files"
    PREFIX "/"
    BASE "${APP_DIR}"
    FILES ${VISUAL_APP_FILES})

# The app's Ukrainian strings, for the cases that show a screen in Ukrainian
set(VISUAL_UK_TS "${APP_DIR}/brand/klamsy/translations/klamsy_translation_ua.ts")
set(VISUAL_UK_QM "${CMAKE_CURRENT_BINARY_DIR}/klamsy_translation_ua.qm")
add_custom_command(OUTPUT "${VISUAL_UK_QM}"
    COMMAND Qt6::lrelease -silent "${VISUAL_UK_TS}" -qm "${VISUAL_UK_QM}"
    DEPENDS "${VISUAL_UK_TS}"
    VERBATIM)
add_custom_target(visual_translations DEPENDS "${VISUAL_UK_QM}")
add_dependencies(tst_visual visual_translations)

target_include_directories(tst_visual PRIVATE "${APP_DIR}" ${KLAMSY_SOURCE_DIRS})
target_compile_definitions(tst_visual PRIVATE
    TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
    APP_DIR="${APP_DIR}"
    VISUAL_UK_QM="${VISUAL_UK_QM}")
target_link_libraries(tst_visual PRIVATE
    Qt6::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::Svg Qt6::Test)

enable_testing()
add_test(NAME tst_visual COMMAND tst_visual)
