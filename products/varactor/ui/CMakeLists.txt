add_embedded_resources(vr_ui_brand "vr_brand.h" "vr::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/varactor-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/varactor-mark-on-dark.svg")

add_library(vr_ui STATIC
    include/vr/ui/editor.h
    include/vr/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(vr_ui PUBLIC include)
target_compile_features(vr_ui PUBLIC cxx_std_20)
target_link_libraries(vr_ui PUBLIC vr_core vr_engine hba_studio_kit PRIVATE visage vr_ui_brand vr_warnings)

add_executable(vr-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(vr-ui-snapshot)
target_link_libraries(vr-ui-snapshot PRIVATE vr_ui vr_warnings)
