add_embedded_resources(ts_ui_brand "ts_brand.h" "ts::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/tessera-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/tessera-mark-on-dark.svg")

add_library(ts_ui STATIC
    include/ts/ui/editor.h
    include/ts/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(ts_ui PUBLIC include)
target_compile_features(ts_ui PUBLIC cxx_std_20)
target_link_libraries(ts_ui PUBLIC ts_core ts_engine hba_visage_ui hba_studio_kit PRIVATE visage ts_ui_brand ts_warnings)

add_executable(ts-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(ts-ui-snapshot)
target_link_libraries(ts-ui-snapshot PRIVATE ts_ui ts_warnings)
