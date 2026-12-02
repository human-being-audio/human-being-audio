# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(pf_ui_brand "pf_brand.h" "pf::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/pole-field-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/pole-field-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/pole-field-tile.svg")

# The interface, built on the studio kit (modules/visage-ui, hba_studio_kit).
add_library(pf_ui STATIC
    include/pf/ui/editor.h
    include/pf/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/hotspot.h
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/stage.cpp
    src/theme.h)
target_include_directories(pf_ui PUBLIC include PRIVATE src)
target_compile_features(pf_ui PUBLIC cxx_std_20)
target_link_libraries(pf_ui PUBLIC pf_core hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage pf_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(pf-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(pf-ui-snapshot)
target_link_libraries(pf-ui-snapshot PRIVATE pf_ui pf_engine pf_warnings)
