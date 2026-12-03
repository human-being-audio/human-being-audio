add_embedded_resources(cl_ui_brand "cl_brand.h" "cl::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/cutline-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/cutline-tile.svg")

add_library(cl_ui STATIC
    include/cl/ui/editor.h
    include/cl/ui/fake_model.h
    include/cl/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/fake_model.cpp
    src/grid_edit.cpp
    src/grid_edit.h
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/played.h
    src/stage.cpp
    src/theme.h)
target_include_directories(cl_ui PUBLIC include)
target_compile_features(cl_ui PUBLIC cxx_std_20)
target_compile_definitions(cl_ui PRIVATE CL_PATTERNS_DIR="${PROJECT_SOURCE_DIR}/patterns"
                                         CL_FILLS_DIR="${PROJECT_SOURCE_DIR}/fills")
target_link_libraries(cl_ui PUBLIC cl_core cl_engine hba_studio_kit PRIVATE visage cl_ui_brand cl_warnings)

add_executable(cl-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(cl-ui-snapshot)
target_link_libraries(cl-ui-snapshot PRIVATE cl_ui cl_warnings)
