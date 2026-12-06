# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(ap_ui_brand "ap_brand.h" "ap::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/aperture-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/aperture-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/aperture-tile.svg")

add_library(ap_ui STATIC
    include/ap/ui/editor.h
    include/ap/ui/model.h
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
target_include_directories(ap_ui PUBLIC include PRIVATE src)
target_compile_features(ap_ui PUBLIC cxx_std_20)
target_link_libraries(ap_ui PUBLIC ap_core hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage ap_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(ap-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(ap-ui-snapshot)
target_link_libraries(ap-ui-snapshot PRIVATE ap_ui ap_engine ap_warnings)
