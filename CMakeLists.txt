cmake_minimum_required(VERSION 3.21)
project(Tintarella VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg)

add_executable(tintarella
    src/main.cpp
    src/Document.h src/Document.cpp
    src/Theme.h
    src/I18n.h src/I18n.cpp
    src/ColorPicker.h src/ColorPicker.cpp
    src/Canvas.h src/Canvas.cpp
    src/MainWindow.h src/MainWindow.cpp
    resources/resources.qrc
)

target_link_libraries(tintarella PRIVATE Qt6::Widgets Qt6::Svg)

if(MSVC)
    target_compile_options(tintarella PRIVATE /W4)
else()
    target_compile_options(tintarella PRIVATE -Wall -Wextra -Wpedantic)
endif()
