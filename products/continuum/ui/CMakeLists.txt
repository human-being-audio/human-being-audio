add_embedded_resources(cn_ui_brand "cn_brand.h" "cn::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/continuum-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/continuum-mark-on-dark.svg")

add_library(cn_ui STATIC
    include/cn/ui/editor.h
    include/cn/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(cn_ui PUBLIC include)
target_compile_features(cn_ui PUBLIC cxx_std_20)
target_link_libraries(cn_ui PUBLIC cn_core cn_engine hba_visage_ui hba_studio_kit PRIVATE visage cn_warnings)

# The off-screen harness's fake model is the snapshot tool's alone, never the plugin's.
add_executable(cn-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(cn-ui-snapshot)
target_link_libraries(cn-ui-snapshot PRIVATE cn_ui cn_warnings)
