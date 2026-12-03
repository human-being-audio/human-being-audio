add_embedded_resources(bn_ui_brand "bn_brand.h" "bn::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/bench-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/bench-mark-on-dark.svg")

add_library(bn_ui STATIC
    include/bn/ui/editor.h
    include/bn/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(bn_ui PUBLIC include)
target_compile_features(bn_ui PUBLIC cxx_std_20)
target_link_libraries(bn_ui PUBLIC bn_core bn_engine hba_visage_ui hba_studio_kit PRIVATE visage bn_warnings)

# The off-screen harness's fake model is the snapshot tool's alone, never the plugin's.
add_executable(bn-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(bn-ui-snapshot)
target_link_libraries(bn-ui-snapshot PRIVATE bn_ui bn_warnings)
