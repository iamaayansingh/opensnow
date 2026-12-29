set(opensnow_effect_SOURCES
    snoweffect.cpp
    snowphysics.cpp
    snowrenderer.cpp
    resources.qrc
)

list(APPEND CMAKE_AUTOMOC_MACRO_NAMES
    "KWIN_EFFECT_FACTORY"
    "KWIN_EFFECT_FACTORY_ENABLED"
    "KWIN_EFFECT_FACTORY_SUPPORTED"
    "KWIN_EFFECT_FACTORY_SUPPORTED_ENABLED"
)

kcoreaddons_add_plugin(opensnow
    SOURCES ${opensnow_effect_SOURCES}
    INSTALL_NAMESPACE "kwin/effects/plugins"
)

target_compile_options(opensnow PRIVATE -fno-gnu-unique)

target_link_libraries(opensnow PRIVATE
    KWin::kwin
    Qt6::Core
    Qt6::Gui
    Qt6::DBus
    KF6::ConfigCore
    KF6::CoreAddons
    KF6::WindowSystem
    epoxy::epoxy
)
