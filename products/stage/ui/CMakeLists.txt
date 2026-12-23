# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(st_ui_brand "st_brand.h" "st::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/stage-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/stage-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/stage-tile.svg")

add_library(st_ui STATIC
    include/st/ui/editor.h
    include/st/ui/model.h
    include/st/ui/preset_print.h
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
target_include_directories(st_ui PUBLIC include PRIVATE src)
target_compile_features(st_ui PUBLIC cxx_std_20)
target_link_libraries(st_ui PUBLIC st_core hba_studio_kit PRIVATE hba_dsp visage st_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(st-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(st-ui-snapshot)
target_link_libraries(st-ui-snapshot PRIVATE st_ui st_engine st_warnings)
