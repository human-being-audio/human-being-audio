add_embedded_resources(aps_ui_brand "aps_brand.h" "aps::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/apside-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/apside-mark-on-dark.svg")

add_library(aps_ui STATIC
    include/aps/ui/editor.h
    include/aps/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(aps_ui PUBLIC include)
target_compile_features(aps_ui PUBLIC cxx_std_20)
target_link_libraries(aps_ui PUBLIC aps_core aps_engine hba_studio_kit PRIVATE visage hba_host_core aps_ui_brand aps_warnings)

add_executable(aps-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(aps-ui-snapshot)
target_link_libraries(aps-ui-snapshot PRIVATE aps_ui aps_warnings)
