# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(rc_ui_brand "rc_brand.h" "rc::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/recoil-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/recoil-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/recoil-tile.svg")

add_library(rc_ui STATIC
    include/rc/ui/editor.h
    include/rc/ui/model.h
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
target_include_directories(rc_ui PUBLIC include PRIVATE src)
target_compile_features(rc_ui PUBLIC cxx_std_20)
target_link_libraries(rc_ui PUBLIC rc_core hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage rc_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(rc-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(rc-ui-snapshot)
target_link_libraries(rc-ui-snapshot PRIVATE rc_ui rc_engine rc_warnings)
target_include_directories(rc-ui-snapshot PRIVATE "${PROJECT_SOURCE_DIR}/../../modules/plugin-host/include")
