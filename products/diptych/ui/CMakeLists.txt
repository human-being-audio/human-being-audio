# The logotype, the mark and the icon's tile for the About page.
set(dp_marks "")
foreach(source hba-2x9 tract-form nitride kymogram)
    list(APPEND dp_marks "${PROJECT_SOURCE_DIR}/../${source}/brand/logo/${source}-mark-on-dark.svg")
endforeach()
add_embedded_resources(dp_ui_brand "dp_brand.h" "dp::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/diptych-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/diptych-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/diptych-tile.svg;${dp_marks}")

add_library(dp_ui STATIC
    include/dp/ui/editor.h
    include/dp/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/gallery.cpp
    src/gallery.h
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/stage.cpp
    src/theme.h)
target_include_directories(dp_ui PUBLIC include PRIVATE src)
target_compile_features(dp_ui PUBLIC cxx_std_20)
target_link_libraries(dp_ui PUBLIC dp_core hba_studio_kit PRIVATE dp_ui_brand hba_dsp visage dp_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(dp-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(dp-ui-snapshot)
target_link_libraries(dp-ui-snapshot PRIVATE dp_ui dp_engine dp_warnings)
