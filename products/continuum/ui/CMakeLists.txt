# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(cn_ui_brand "cn_brand.h" "cn::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/continuum-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/continuum-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/continuum-tile.svg")

add_library(cn_ui STATIC
    include/cn/ui/editor.h
    include/cn/ui/model.h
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
target_include_directories(cn_ui PUBLIC include PRIVATE src)
target_compile_features(cn_ui PUBLIC cxx_std_20)
target_link_libraries(cn_ui PUBLIC cn_core hba_studio_kit PRIVATE hba_dsp visage cn_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(cn-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(cn-ui-snapshot)
# The library's file actions act on a scratch folder through the plug-in's own preset_files.h.
target_link_libraries(cn-ui-snapshot PRIVATE cn_ui cn_engine hba_host_core cn_warnings)
