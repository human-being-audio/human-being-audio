# The logotype, the mark and the icon's tile for the About page.
add_embedded_resources(co_ui_brand "co_brand.h" "co::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/orbit-tension-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/orbit-tension-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/orbit-tension-tile.svg")

add_library(co_ui STATIC
    include/co/ui/editor.h
    include/co/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/stage.cpp
    src/theme.h)
target_include_directories(co_ui PUBLIC include PRIVATE src)
target_compile_features(co_ui PUBLIC cxx_std_20)
target_link_libraries(co_ui PUBLIC co_core hba_studio_kit PRIVATE hba_dsp visage co_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(co-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(co-ui-snapshot)
target_link_libraries(co-ui-snapshot PRIVATE co_ui co_engine co_warnings)
