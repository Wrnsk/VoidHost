cmake_minimum_required(VERSION 3.21)

# CMake 4.0.x cannot parse localized MSVC /showIncludes output (for example
# Russian), so changed headers do not trigger object rebuilds. The legacy
# CMake dependency scanner works with the same compiler reliably.
set(CMAKE_DEPENDS_USE_COMPILER FALSE)

project(VoidHost VERSION 0.3.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# qt_standard_project_setup() enables AUTOMOC/AUTOUIC but not AUTORCC.
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network)

qt_standard_project_setup()

qt_add_executable(VoidHost
    WIN32
    MACOSX_BUNDLE
    src/main.cpp
    src/appicon.cpp
    src/appicon.h
    src/mainwindow.cpp
    src/mainwindow.h
    src/settingsdialog.cpp
    src/settingsdialog.h
    src/hostwizard.cpp
    src/hostwizard.h
    src/core/settingsmanager.cpp
    src/core/settingsmanager.h
    src/core/thememanager.cpp
    src/core/thememanager.h
    src/core/hostconfig.cpp
    src/core/hostconfig.h
    src/core/hostregistry.cpp
    src/core/hostregistry.h
    src/core/hostprocess.cpp
    src/core/hostprocess.h
    src/core/hostmanager.cpp
    src/core/hostmanager.h
    src/core/firstrun.cpp
    src/core/firstrun.h
    src/core/autostart.cpp
    src/core/autostart.h
    src/core/singleinstance.cpp
    src/core/singleinstance.h
    resources/app.qrc
)

target_include_directories(VoidHost PRIVATE src)

target_link_libraries(VoidHost PRIVATE Qt6::Widgets Qt6::Network)

if(WIN32)
    target_link_libraries(VoidHost PRIVATE dwmapi shell32 ole32 advapi32 uuid)
endif()

include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

install(TARGETS VoidHost
    BUNDLE DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET VoidHost
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
