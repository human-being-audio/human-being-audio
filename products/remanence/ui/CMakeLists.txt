# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(rm_ui_brand "rm_brand.h" "rm::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/remanence-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/remanence-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/remanence-tile.svg")

add_library(rm_ui STATIC
    include/rm/ui/editor.h
    include/rm/ui/model.h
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
target_include_directories(rm_ui PUBLIC include PRIVATE src)
target_compile_features(rm_ui PUBLIC cxx_std_20)
target_link_libraries(rm_ui PUBLIC rm_core hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage rm_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(rm-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(rm-ui-snapshot)
target_link_libraries(rm-ui-snapshot PRIVATE rm_ui rm_engine rm_warnings)
# The library's file actions act on a scratch folder through the plug-in's own preset_files.h (no JUCE in it).
target_include_directories(rm-ui-snapshot PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/include")
