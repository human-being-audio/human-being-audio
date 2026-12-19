add_embedded_resources(vt_ui_brand "vt_brand.h" "vt::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/vitrelith-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/vitrelith-mark-on-dark.svg")

add_library(vt_ui STATIC
    include/vt/ui/editor.h
    include/vt/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(vt_ui PUBLIC include)
target_compile_features(vt_ui PUBLIC cxx_std_20)
target_link_libraries(vt_ui PUBLIC vt_core vt_engine hba_studio_kit PRIVATE visage vt_ui_brand vt_warnings)

add_executable(vt-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(vt-ui-snapshot)
target_link_libraries(vt-ui-snapshot PRIVATE vt_ui vt_warnings)
