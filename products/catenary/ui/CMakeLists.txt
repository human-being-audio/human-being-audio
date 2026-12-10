add_embedded_resources(ct_ui_brand "ct_brand.h" "ct::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/catenary-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/catenary-mark-on-dark.svg")

add_library(ct_ui STATIC
    include/ct/ui/editor.h
    include/ct/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(ct_ui PUBLIC include)
target_compile_features(ct_ui PUBLIC cxx_std_20)
target_link_libraries(ct_ui PUBLIC ct_core ct_engine hba_visage_ui hba_studio_kit PRIVATE visage ct_ui_brand ct_warnings)

add_executable(ct-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(ct-ui-snapshot)
target_link_libraries(ct-ui-snapshot PRIVATE ct_ui ct_warnings)
