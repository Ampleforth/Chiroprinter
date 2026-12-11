cmake_minimum_required(VERSION 3.21)
project(chiroprinter VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Widgets PrintSupport Network Qml Quick QuickControls2 Test)

# Everything but main.cpp, shared by the app and the tests, so each source
# compiles once and a new file in src/ needs no line here.
file(GLOB chiroprinter_sources CONFIGURE_DEPENDS src/*.cpp src/*.h)
list(REMOVE_ITEM chiroprinter_sources ${CMAKE_SOURCE_DIR}/src/main.cpp)
add_library(chiroprinter_core STATIC ${chiroprinter_sources})
target_include_directories(chiroprinter_core PUBLIC src)
target_compile_definitions(chiroprinter_core PRIVATE CHIROPRINTER_VERSION="${PROJECT_VERSION}")
target_link_libraries(chiroprinter_core PUBLIC
  Qt6::Core Qt6::Gui Qt6::Widgets Qt6::PrintSupport Qt6::Network Qt6::Qml Qt6::Quick Qt6::QuickControls2)
if(WIN32)
  target_link_libraries(chiroprinter_core PUBLIC Advapi32 Comdlg32 Gdi32 User32 Winspool)
endif()
if(MSVC)
  target_compile_options(chiroprinter_core PUBLIC /W4 /utf-8)
else()
  target_compile_options(chiroprinter_core PUBLIC -Wall -Wextra)
endif()

qt_add_executable(chiroprinter WIN32 src/main.cpp src/resources.qrc)
target_link_libraries(chiroprinter PRIVATE chiroprinter_core)
if(WIN32)
  enable_language(RC)
  target_sources(chiroprinter PRIVATE share/chiroprinter.rc)
  target_include_directories(chiroprinter PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/share")
endif()

# The tests load the real Main.qml, so they carry the resources too.
enable_testing()
add_executable(chiroprinter_tests tests/chiroprinter_tests.cpp src/resources.qrc)
target_link_libraries(chiroprinter_tests PRIVATE chiroprinter_core Qt6::Test)
add_test(NAME chiroprinter_tests COMMAND chiroprinter_tests)
set_tests_properties(chiroprinter_tests PROPERTIES
  TIMEOUT 90
  ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_FORCE_STDERR_LOGGING=1;QT_QUICK_BACKEND=software")

# `cmake --install build --prefix ~/.local` puts the app in the launcher
# before it is packaged; a package installs the same files under /usr.
include(GNUInstallDirs)
install(TARGETS chiroprinter RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
set(icon_install_dir "${CMAKE_INSTALL_DATADIR}/icons/hicolor/256x256/apps")
install(FILES share/chiroprinter.png DESTINATION "${icon_install_dir}")
string(CONFIGURE [=[
    set(CHIROPRINTER_ICON_PATH "@icon_install_dir@/chiroprinter.png")
    cmake_path(ABSOLUTE_PATH CHIROPRINTER_ICON_PATH BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    set(desktop_file "@CMAKE_INSTALL_DATADIR@/applications/chiroprinter.desktop")
    cmake_path(ABSOLUTE_PATH desktop_file BASE_DIRECTORY "${CMAKE_INSTALL_PREFIX}" NORMALIZE)
    configure_file("@CMAKE_CURRENT_SOURCE_DIR@/share/chiroprinter.desktop.in" "$ENV{DESTDIR}${desktop_file}" @ONLY)
]=] desktop_install_code @ONLY)
install(CODE "${desktop_install_code}")
install(FILES LICENSE THIRD-PARTY-NOTICES DESTINATION ${CMAKE_INSTALL_DATADIR}/licenses/chiroprinter)
