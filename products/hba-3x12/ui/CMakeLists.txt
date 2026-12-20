add_embedded_resources(hx_ui_brand "hx_brand.h" "hx::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/hba-3x12-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/hba-3x12-mark-on-dark.svg")

add_library(hx_ui STATIC
    include/hx/ui/editor.h
    include/hx/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(hx_ui PUBLIC include)
target_compile_features(hx_ui PUBLIC cxx_std_20)
target_link_libraries(hx_ui PUBLIC hx_core hx_engine hba_studio_kit PRIVATE visage hx_ui_brand hx_warnings)

add_executable(hx-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(hx-ui-snapshot)
target_link_libraries(hx-ui-snapshot PRIVATE hx_ui hx_warnings)
