# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(cr_ui_brand "cr_brand.h" "cr::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/crestline-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/crestline-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/crestline-tile.svg")

add_library(cr_ui STATIC
    include/cr/ui/editor.h
    include/cr/ui/model.h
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
target_include_directories(cr_ui PUBLIC include PRIVATE src)
target_compile_features(cr_ui PUBLIC cxx_std_20)
target_link_libraries(cr_ui PUBLIC cr_core hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage cr_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(cr-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(cr-ui-snapshot)
target_link_libraries(cr-ui-snapshot PRIVATE cr_ui cr_engine cr_warnings)
