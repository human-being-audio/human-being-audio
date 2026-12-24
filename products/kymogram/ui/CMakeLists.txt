add_embedded_resources(vn_ui_brand "vn_brand.h" "vn::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/kymogram-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/kymogram-mark-on-dark.svg")

add_library(vn_ui STATIC
    include/vn/ui/editor.h
    include/vn/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/engine_pictures.h
    src/engine_pictures.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/seam.h
    src/stage.cpp
    src/theme.h)

target_include_directories(vn_ui PUBLIC include)
target_compile_features(vn_ui PUBLIC cxx_std_20)
target_link_libraries(vn_ui PUBLIC vn_core vn_engine hba_studio_kit PRIVATE visage hba_host_core vn_ui_brand vn_warnings)

add_executable(vn-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(vn-ui-snapshot)
target_link_libraries(vn-ui-snapshot PRIVATE vn_ui vn_warnings)
