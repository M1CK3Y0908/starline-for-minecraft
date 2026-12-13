cmake_minimum_required(VERSION 3.20)
project(starline-inject LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTOUIC ON)
set(CMAKE_AUTORCC ON)

# Point CMake at Qt 6: pass -DCMAKE_PREFIX_PATH=<qt dir>, set QT_DIR, or add Qt to PATH.
if(NOT DEFINED CMAKE_PREFIX_PATH AND DEFINED ENV{QT_DIR})
    set(CMAKE_PREFIX_PATH "$ENV{QT_DIR}")
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets Network)

add_executable(starline-inject WIN32
    main_qt.cpp
    ui/StarlineWindow.h
    ui/StarlineWindow.cpp
    ui/style.h
    client_auth.hpp
    client_auth.cpp
    inject.hpp
    inject_windows.cpp
)

set_target_properties(starline-inject PROPERTIES OUTPUT_NAME "Starline")

target_link_libraries(starline-inject PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::Network
    psapi
    winhttp
    crypt32
    ws2_32
)
