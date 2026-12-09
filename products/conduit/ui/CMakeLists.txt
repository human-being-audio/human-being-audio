add_embedded_resources(cd_ui_brand "cd_brand.h" "cd::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/conduit-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/conduit-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/conduit-tile.svg")

add_library(cd_ui STATIC
    include/cd/ui/editor.h
    include/cd/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(cd_ui PUBLIC include)
target_compile_features(cd_ui PUBLIC cxx_std_20)
target_link_libraries(cd_ui PUBLIC cd_core hba_visage_ui hba_studio_kit PRIVATE visage cd_warnings)

add_executable(cd-ui-snapshot tools/snapshot.cpp src/fake_model.cpp include/cd/ui/fake_model.h)
hba_build_for_host_only(cd-ui-snapshot)
target_link_libraries(cd-ui-snapshot PRIVATE cd_ui cd_warnings)
