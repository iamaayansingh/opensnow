set(opensnow_app_SOURCES
    main.cpp
    controlwindow.cpp
    windcompass.cpp
    resources.qrc
)

add_executable(opensnow-app ${opensnow_app_SOURCES})

target_link_libraries(opensnow-app PRIVATE
    Qt6::Core
    Qt6::Gui
    Qt6::Widgets
    Qt6::DBus
    Qt6::Network
)

# Installed file locations, used by the Uninstall button
target_compile_definitions(opensnow-app PRIVATE
    OPENSNOW_APP_PATH="${KDE_INSTALL_FULL_BINDIR}/opensnow-app"
    OPENSNOW_EFFECT_PATH="${KDE_INSTALL_FULL_QTPLUGINDIR}/kwin/effects/plugins/opensnow.so"
    OPENSNOW_ICON_PATH="${KDE_INSTALL_FULL_ICONDIR}/hicolor/scalable/apps/opensnow.svg"
)

install(TARGETS opensnow-app DESTINATION ${KDE_INSTALL_BINDIR})
