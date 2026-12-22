add_embedded_resources(ss_ui_brand "ss_brand.h" "ss::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/hatflux-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/hatflux-mark-on-dark.svg")

add_library(ss_ui STATIC
    include/ss/ui/editor.h
    include/ss/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(ss_ui PUBLIC include)
target_compile_features(ss_ui PUBLIC cxx_std_20)
target_link_libraries(ss_ui PUBLIC ss_core ss_engine hba_studio_kit PRIVATE visage ss_ui_brand ss_warnings)

add_executable(ss-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(ss-ui-snapshot)
target_link_libraries(ss-ui-snapshot PRIVATE ss_ui ss_warnings)
