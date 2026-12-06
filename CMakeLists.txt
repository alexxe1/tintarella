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

# Program and .tnt file icons for Windows (in the .exe) and macOS (inside the .app).
if(WIN32)
    target_sources(tintarella PRIVATE packaging/windows/tintarella.rc)
elseif(APPLE)
    set(MAC_ICONS packaging/macos/app.icns packaging/macos/tnt-file.icns)
    target_sources(tintarella PRIVATE ${MAC_ICONS})
    set_source_files_properties(${MAC_ICONS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set_target_properties(tintarella PROPERTIES
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_SOURCE_DIR}/packaging/macos/Info.plist.in
        MACOSX_BUNDLE_GUI_IDENTIFIER io.github.alexxe1.tintarella
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION})
endif()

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
# .tnt files: MIME type and their icon (the logo on a page).
install(FILES packaging/tintarella-mime.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/mime/packages
        RENAME tintarella.xml)
install(FILES resources/icons/tnt-file.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/mimetypes
        RENAME application-x-tintarella.svg)
# Refresh the desktop's caches when installing for real (not when packaging into a DESTDIR).
install(CODE [[
    if(NOT DEFINED ENV{DESTDIR} OR "$ENV{DESTDIR}" STREQUAL "")
        execute_process(COMMAND update-mime-database "${CMAKE_INSTALL_PREFIX}/share/mime" ERROR_QUIET)
        execute_process(COMMAND update-desktop-database "${CMAKE_INSTALL_PREFIX}/share/applications" ERROR_QUIET)
        execute_process(COMMAND gtk-update-icon-cache -f -t "${CMAKE_INSTALL_PREFIX}/share/icons/hicolor" ERROR_QUIET OUTPUT_QUIET)
    endif()
]])
