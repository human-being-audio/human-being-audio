# The logotype and the icon's tile for the About page.
add_embedded_resources(tl_ui_brand "tl_brand.h" "tl::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/timeslip-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/timeslip-tile.svg")

add_library(tl_ui STATIC
    include/tl/ui/editor.h
    include/tl/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/links.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/shape_page.cpp
    src/trace_page.cpp
    src/tile.h
    src/stage.cpp
    src/theme.h)
target_include_directories(tl_ui PUBLIC include PRIVATE src)
target_compile_features(tl_ui PUBLIC cxx_std_20)
target_link_libraries(tl_ui PUBLIC tl_core hba_studio_kit PRIVATE hba_dsp visage tl_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_library(tl_snapshot_model STATIC tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(tl_snapshot_model)
target_link_libraries(tl_snapshot_model PRIVATE tl_ui tl_engine tl_warnings hba_plugin_host_headers juce::juce_core)
target_compile_definitions(tl_snapshot_model PRIVATE JUCE_USE_CURL=0)

add_executable(tl-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(tl-ui-snapshot)
target_link_libraries(tl-ui-snapshot PRIVATE tl_snapshot_model tl_ui tl_engine tl_warnings)
