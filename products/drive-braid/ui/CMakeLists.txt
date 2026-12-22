# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(xd_ui_brand "xd_brand.h" "xd::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/drive-braid-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/drive-braid-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/drive-braid-tile.svg")

add_library(xd_ui STATIC
    include/xd/ui/editor.h
    include/xd/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/pen.h
    src/pictures.cpp
    src/pictures.h
    src/stage.cpp
    src/theme.h)
target_include_directories(xd_ui PUBLIC include PRIVATE src)
target_compile_features(xd_ui PUBLIC cxx_std_20)
target_link_libraries(xd_ui PUBLIC xd_core hba_studio_kit PRIVATE hba_dsp visage xd_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(xd-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(xd-ui-snapshot)
target_link_libraries(xd-ui-snapshot PRIVATE xd_ui xd_engine xd_warnings)
