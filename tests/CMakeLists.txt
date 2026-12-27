find_package(Qt6 6.5 REQUIRED COMPONENTS Test)

function(voidhost_add_test name)
    qt_add_executable(${name} ${ARGN})
    target_include_directories(${name} PRIVATE ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(${name} PRIVATE Qt6::Network)
    if(WIN32)
        target_link_libraries(${name} PRIVATE dwmapi shell32 ole32 advapi32 uuid)
    endif()
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen"
        TIMEOUT 180
    )
endfunction()

set(CORE "${CMAKE_SOURCE_DIR}/src/core")
set(SRC "${CMAKE_SOURCE_DIR}/src")

voidhost_add_test(VoidHostTestTheme
    test_theme.cpp
    ${CORE}/settingsmanager.cpp ${CORE}/settingsmanager.h
    ${CORE}/thememanager.cpp ${CORE}/thememanager.h
    ${CMAKE_SOURCE_DIR}/resources/app.qrc
)

voidhost_add_test(VoidHostTestHostConfig
    test_hostconfig.cpp
    ${CORE}/hostconfig.cpp ${CORE}/hostconfig.h
    ${CORE}/hostregistry.cpp ${CORE}/hostregistry.h
)

voidhost_add_test(VoidHostTestHostProcess
    test_hostprocess.cpp
    ${CORE}/hostconfig.cpp ${CORE}/hostconfig.h
    ${CORE}/hostprocess.cpp ${CORE}/hostprocess.h
)

voidhost_add_test(VoidHostTestFirstRun
    test_firstrun.cpp
    ${CORE}/firstrun.cpp ${CORE}/firstrun.h
    ${CORE}/hostconfig.cpp ${CORE}/hostconfig.h
    ${CORE}/hostregistry.cpp ${CORE}/hostregistry.h
    ${CORE}/settingsmanager.cpp ${CORE}/settingsmanager.h
    ${CMAKE_SOURCE_DIR}/resources/app.qrc
)

voidhost_add_test(VoidHostTestHostWizard
    test_hostwizard.cpp
    ${SRC}/hostwizard.cpp ${SRC}/hostwizard.h
    ${CORE}/hostconfig.cpp ${CORE}/hostconfig.h
    ${CORE}/hostregistry.cpp ${CORE}/hostregistry.h
    ${CORE}/hostprocess.cpp ${CORE}/hostprocess.h
    ${CORE}/hostmanager.cpp ${CORE}/hostmanager.h
)

voidhost_add_test(VoidHostTestWizardScripts
    test_wizard_scripts.cpp
    ${SRC}/hostwizard.cpp ${SRC}/hostwizard.h
    ${CORE}/hostconfig.cpp ${CORE}/hostconfig.h
)

voidhost_add_test(VoidHostTestAutoStart
    test_autostart.cpp
    ${CORE}/autostart.cpp ${CORE}/autostart.h
)

voidhost_add_test(VoidHostTestSingleInstance
    test_singleinstance.cpp
    ${CORE}/singleinstance.cpp ${CORE}/singleinstance.h
)

voidhost_add_test(VoidHostTestUiSmoke
    test_ui_smoke.cpp
    ${SRC}/appicon.cpp ${SRC}/appicon.h
    ${SRC}/mainwindow.cpp ${SRC}/mainwindow.h
    ${SRC}/settingsdialog.cpp ${SRC}/settingsdialog.h
    ${SRC}/hostwizard.cpp ${SRC}/hostwizard.h
    ${CORE}/settingsmanager.cpp ${CORE}/settingsmanager.h
    ${CORE}/thememanager.cpp ${CORE}/thememanager.h
    ${CORE}/hostconfig.cpp ${CORE}/hostconfig.h
    ${CORE}/hostregistry.cpp ${CORE}/hostregistry.h
    ${CORE}/hostprocess.cpp ${CORE}/hostprocess.h
    ${CORE}/hostmanager.cpp ${CORE}/hostmanager.h
    ${CORE}/autostart.cpp ${CORE}/autostart.h
    ${CMAKE_SOURCE_DIR}/resources/app.qrc
)
target_link_libraries(VoidHostTestUiSmoke PRIVATE Qt6::Test)
foreach(widget_test VoidHostTestTheme VoidHostTestHostWizard VoidHostTestWizardScripts VoidHostTestUiSmoke)
    target_link_libraries(${widget_test} PRIVATE Qt6::Widgets Qt6::Gui)
endforeach()
