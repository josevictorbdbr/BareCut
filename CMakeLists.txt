cmake_minimum_required(VERSION 3.21)
project(BareCut VERSION 0.5.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Concurrent Svg)
find_package(PkgConfig REQUIRED)
pkg_check_modules(MLT REQUIRED IMPORTED_TARGET mlt++-7)
pkg_get_variable(MLT_PREFIX mlt-framework-7 prefix)

qt_add_executable(barecut WIN32
    src/main.cpp
    src/core/Project.h src/core/Project.cpp
    src/core/Autosave.h src/core/Autosave.cpp
    src/core/Timecode.h
    src/commands/TimelineCommand.h
    src/engine/MltEngine.h src/engine/MltEngine.cpp
    src/engine/Player.h src/engine/Player.cpp
    src/engine/Exporter.h src/engine/Exporter.cpp
    src/engine/ProxyMaker.h src/engine/ProxyMaker.cpp
    src/ui/MainWindow.h src/ui/MainWindow.cpp
    src/ui/MediaBin.h src/ui/MediaBin.cpp
    src/ui/PreviewMonitor.h src/ui/PreviewMonitor.cpp
    src/ui/TimelineView.h src/ui/TimelineView.cpp
    src/ui/ExportDialog.h src/ui/ExportDialog.cpp
    src/ui/PropertiesPanel.h src/ui/PropertiesPanel.cpp
    src/ui/ProjectSettingsDialog.h src/ui/ProjectSettingsDialog.cpp
    src/ui/RelinkDialog.h src/ui/RelinkDialog.cpp
    src/ui/ShortcutDialog.h src/ui/ShortcutDialog.cpp
    src/ui/StartScreen.h src/ui/StartScreen.cpp
    src/ui/Icons.h src/ui/Icons.cpp
    src/ui/TitleBar.h src/ui/TitleBar.cpp
    src/ui/ResourcesPanel.h src/ui/ResourcesPanel.cpp
    src/ui/theme/ThemeManager.h src/ui/theme/ThemeManager.cpp
    src/ui/theme/ThemeDialog.h src/ui/theme/ThemeDialog.cpp
    resources/resources.qrc
)

if(WIN32)
    target_sources(barecut PRIVATE resources/barecut.rc) # exe icon in Explorer/installer
endif()

target_include_directories(barecut PRIVATE src)
target_compile_definitions(barecut PRIVATE
    BARECUT_VERSION="${PROJECT_VERSION}"
    BARECUT_MLT_PREFIX="${MLT_PREFIX}")
target_link_libraries(barecut PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Svg PkgConfig::MLT)
