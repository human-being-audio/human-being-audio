add_embedded_resources(hl_ui_brand "hl_brand.h" "hl::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/nitride-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/nitride-mark-on-dark.svg")

add_library(hl_ui STATIC
    include/hl/ui/editor.h
    include/hl/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(hl_ui PUBLIC include)
target_compile_features(hl_ui PUBLIC cxx_std_20)
target_link_libraries(hl_ui PUBLIC hl_core hl_engine hba_studio_kit PRIVATE visage hba_host_core hl_ui_brand hl_warnings)

add_executable(hl-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(hl-ui-snapshot)
target_link_libraries(hl-ui-snapshot PRIVATE hl_ui hl_warnings)
