add_embedded_resources(vl_ui_brand "vl_brand.h" "vl::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/valence-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/valence-mark-on-dark.svg")

add_library(vl_ui STATIC
    include/vl/ui/editor.h
    include/vl/ui/model.h
    src/anim.h
    src/bench.cpp
    src/controls.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/kit_model.h
    src/field.h
    src/macros.cpp
    src/mod.h
    src/pages.cpp
    src/panels.h
    src/spectrum.cpp
    src/spectrum.h
    src/theme.h)

target_include_directories(vl_ui PUBLIC include)
target_compile_features(vl_ui PUBLIC cxx_std_20)
target_link_libraries(vl_ui PUBLIC vl_core vl_engine hba_visage_ui hba_studio_kit PRIVATE visage vl_ui_brand vl_warnings)

add_executable(vl-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(vl-ui-snapshot)
target_link_libraries(vl-ui-snapshot PRIVATE vl_ui vl_warnings)
