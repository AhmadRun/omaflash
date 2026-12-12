cmake_minimum_required(VERSION 3.21)
project(omaflash LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2 DBus Concurrent Test)
# xz images are decompressed while they are written.
find_package(PkgConfig REQUIRED)
pkg_check_modules(LZMA REQUIRED IMPORTED_TARGET liblzma)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB omaflash_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM omaflash_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(omaflash_core STATIC ${omaflash_sources})
target_include_directories(omaflash_core PUBLIC src)
target_link_libraries(omaflash_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2 Qt6::DBus Qt6::Concurrent
  PkgConfig::LZMA)
target_compile_options(omaflash_core PUBLIC -Wall -Wextra)

add_executable(omaflash src/main.cpp src/resources.qrc)
target_link_libraries(omaflash PRIVATE omaflash_core)

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(omaflash_tests tests/omaflash_tests.cpp src/resources.qrc)
target_link_libraries(omaflash_tests PRIVATE omaflash_core Qt6::Test)
add_test(NAME omaflash_tests COMMAND omaflash_tests)
set_tests_properties(omaflash_tests PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS omaflash RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES share/omaflash.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES share/omaflash.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
install(FILES LICENSE DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/omaflash)
