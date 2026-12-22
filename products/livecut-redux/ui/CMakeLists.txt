# The interface, built on the studio kit (modules/visage-ui, hba_studio_kit). It has no JUCE dependency: the plug-in
# hosts it through src/PluginModel, and the harness below drives the real plug-in behind it.
add_library(lc_ui STATIC
    include/lc/ui/editor.h
    include/lc/ui/model.h
    src/deck.cpp
    src/deck.h
    src/editor.cpp
    src/effects.cpp
    src/feel.cpp
    src/kit_model.cpp
    src/pages.cpp
    src/performance.h
    src/performance.cpp
    src/panels.h
    src/phrase.cpp
    src/phrase.h
    src/stage.cpp
    src/theme.h)
target_include_directories(lc_ui PUBLIC include PRIVATE src)
target_compile_features(lc_ui PUBLIC cxx_std_20)
target_link_libraries(lc_ui PUBLIC lc_core LivecutEngine hba_studio_kit PRIVATE hba_dsp visage lc_warnings)
