add_embedded_resources(ln_ui_brand "ln_brand.h" "ln::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/subprint-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/subprint-mark-on-dark.svg")

add_library(ln_ui STATIC
    include/ln/ui/editor.h
    include/ln/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/graph_curves.cpp
    src/graph_curves.h
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/print_row.cpp
    src/print_row.h
    src/stage.cpp
    src/strata_art.cpp
    src/strata_art.h
    src/theme.h)

target_include_directories(ln_ui PUBLIC include)
target_compile_features(ln_ui PUBLIC cxx_std_20)
target_link_libraries(ln_ui PUBLIC ln_core ln_engine hba_studio_kit PRIVATE visage ln_warnings)

# The off-screen harness's fake model is the snapshot tool's alone, never the plugin's.
add_executable(ln-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(ln-ui-snapshot)
target_link_libraries(ln-ui-snapshot PRIVATE ln_ui ln_warnings)
