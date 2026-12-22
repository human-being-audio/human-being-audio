add_embedded_resources(so_ui_brand "so_brand.h" "so::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/isotidal-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/isotidal-mark-on-dark.svg")

add_library(so_ui STATIC
    include/so/ui/editor.h
    include/so/ui/model.h
    include/so/ui/rays.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(so_ui PUBLIC include)
target_compile_features(so_ui PUBLIC cxx_std_20)
target_link_libraries(so_ui PUBLIC so_core so_engine hba_studio_kit PRIVATE visage so_ui_brand so_warnings)

add_executable(so-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(so-ui-snapshot)
target_link_libraries(so-ui-snapshot PRIVATE so_ui so_warnings)
