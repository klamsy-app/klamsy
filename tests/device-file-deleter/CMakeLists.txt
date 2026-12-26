cmake_minimum_required(VERSION 3.16)

# Taking photo files off the device: what counts as gone and what stays.
project(device-file-deleter-test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Test)

set(APP_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

add_executable(tst_devicefiledeleter
    tst_devicefiledeleter.cpp
    "${APP_DIR}/src/platform/devicefiledeleter.cpp"
)
target_include_directories(tst_devicefiledeleter PRIVATE "${APP_DIR}/src/platform")
target_link_libraries(tst_devicefiledeleter PRIVATE Qt6::Core Qt6::Test)

enable_testing()
add_test(NAME tst_devicefiledeleter COMMAND tst_devicefiledeleter)
