cmake_minimum_required(VERSION 3.21)
project(Tintarella VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Svg Network)

add_executable(tintarella
    src/main.cpp
    src/Document.h src/Document.cpp
    src/Theme.h
    src/I18n.h src/I18n.cpp
    src/ColorPicker.h src/ColorPicker.cpp
    src/Canvas.h src/Canvas.cpp
    src/MainWindow.h src/MainWindow.cpp
    src/Updater.h src/Updater.cpp
    resources/resources.qrc
)

target_link_libraries(tintarella PRIVATE Qt6::Widgets Qt6::Svg Qt6::Network)
target_compile_definitions(tintarella PRIVATE TINTARELLA_VERSION="${PROJECT_VERSION}")

# No console window on Windows, and an .app bundle on macOS (needed by macdeployqt).
set_target_properties(tintarella PROPERTIES WIN32_EXECUTABLE ON MACOSX_BUNDLE ON)

if(MSVC)
    target_compile_options(tintarella PRIVATE /W4)
else()
    target_compile_options(tintarella PRIVATE -Wall -Wextra -Wpedantic)
endif()

# cmake --install build --prefix ~/.local
include(GNUInstallDirs)
install(TARGETS tintarella RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR} BUNDLE DESTINATION .)
install(FILES packaging/tintarella.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES resources/icons/app.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps
        RENAME tintarella.svg)
