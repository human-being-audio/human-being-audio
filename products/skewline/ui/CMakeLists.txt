# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(sk_ui_brand "sk_brand.h" "sk::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/skewline-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/skewline-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/skewline-tile.svg")

add_library(sk_ui STATIC
    include/sk/ui/editor.h
    include/sk/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/stage.cpp
    src/theme.h)
target_include_directories(sk_ui PUBLIC include PRIVATE src)
target_compile_features(sk_ui PUBLIC cxx_std_20)
target_link_libraries(sk_ui PUBLIC sk_core hba_studio_kit PRIVATE hba_dsp visage sk_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_library(sk_snapshot_model STATIC tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(sk_snapshot_model)
target_link_libraries(sk_snapshot_model PRIVATE sk_ui sk_engine sk_warnings hba_plugin_host_headers juce::juce_core)
target_compile_definitions(sk_snapshot_model PRIVATE JUCE_USE_CURL=0)

add_executable(sk-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(sk-ui-snapshot)
target_link_libraries(sk-ui-snapshot PRIVATE sk_snapshot_model sk_ui sk_engine sk_warnings)
