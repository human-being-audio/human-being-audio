add_embedded_resources(tf_ui_brand "tf_brand.h" "tf::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/tract-form-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/tract-form-tile.svg")

add_library(tf_ui STATIC
    include/tf/ui/editor.h
    include/tf/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)

target_include_directories(tf_ui PUBLIC include)
target_compile_features(tf_ui PUBLIC cxx_std_20)
target_link_libraries(tf_ui PUBLIC tf_core tf_engine hba_studio_kit PRIVATE visage tf_ui_brand tf_warnings)

add_executable(tf-ui-snapshot tools/snapshot.cpp tools/fake_model.h)
hba_build_for_host_only(tf-ui-snapshot)
target_link_libraries(tf-ui-snapshot PRIVATE tf_ui tf_warnings)
