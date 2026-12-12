add_embedded_resources(sn_ui_brand "sn_brand.h" "sn::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/strand-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/strand-mark-on-dark.svg")

add_library(sn_ui STATIC
    include/sn/ui/editor.h
    include/sn/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(sn_ui PUBLIC include)
target_compile_features(sn_ui PUBLIC cxx_std_20)
target_link_libraries(sn_ui PUBLIC sn_core sn_engine hba_studio_kit PRIVATE visage sn_ui_brand sn_warnings)

add_executable(sn-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(sn-ui-snapshot)
target_link_libraries(sn-ui-snapshot PRIVATE sn_ui sn_warnings)
