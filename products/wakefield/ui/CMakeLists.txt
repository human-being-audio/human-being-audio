add_embedded_resources(wk_ui_brand "wk_brand.h" "wk::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/wakefield-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/wakefield-tile.svg")

add_library(wk_ui STATIC
    include/wk/ui/editor.h
    include/wk/ui/model.h
    include/wk/ui/preset_print.h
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
target_include_directories(wk_ui PUBLIC include PRIVATE src)
target_compile_features(wk_ui PUBLIC cxx_std_20)
target_link_libraries(wk_ui PUBLIC wk_core hba_studio_kit PRIVATE hba_dsp wk_engine visage wk_warnings)

add_library(wk_snapshot_model STATIC tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(wk_snapshot_model)
target_link_libraries(wk_snapshot_model PRIVATE wk_ui wk_engine wk_warnings hba_plugin_host_headers juce::juce_core)
target_compile_definitions(wk_snapshot_model PRIVATE JUCE_USE_CURL=0)

add_executable(wk-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(wk-ui-snapshot)
target_link_libraries(wk-ui-snapshot PRIVATE wk_snapshot_model wk_ui wk_engine wk_warnings)
