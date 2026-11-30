# Livecut Redux's Visage UI library. It has no JUCE dependency, so snapshots and tests build without the plugin.
add_library(lc_ui STATIC
    include/lc/ui/editor.h
    include/lc/ui/fake_model.h
    include/lc/ui/model.h
    src/classic_panel.cpp
    src/classic_panel.h
    src/controls.cpp
    src/controls.h
    src/editor.cpp
    src/fake_model.cpp
    src/pad_art.cpp
    src/pad_art.h
    src/pad_panel.cpp
    src/pad_panel.h
    src/phrase_tape.cpp
    src/phrase_tape.h
    src/theme.h
    src/top_bar.cpp
    src/top_bar.h)

target_include_directories(lc_ui PUBLIC include)
target_compile_features(lc_ui PUBLIC cxx_std_20)
# The wordmark shows major.minor, so it tracks the project version.
target_compile_definitions(lc_ui PRIVATE LC_VERSION_TAG="${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}")
target_link_libraries(lc_ui PUBLIC LivecutEngine hba_visage_ui PRIVATE visage lc_warnings)

add_executable(lc-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(lc-ui-snapshot)
target_link_libraries(lc-ui-snapshot PRIVATE lc_ui lc_warnings)
