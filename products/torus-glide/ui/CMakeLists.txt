# The logotype and the mark for the About page.
add_embedded_resources(tg_ui_brand "tg_brand.h" "tg::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/torus-glide-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/torus-glide-mark-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/icon/torus-glide-tile.svg")

# The interface, built on the studio kit (modules/visage-ui, hba_studio_kit).
add_library(tg_ui STATIC
    include/tg/ui/editor.h
    include/tg/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/hotspot.h
    src/kit_model.cpp
    src/pages.cpp
    src/panels.h
    src/pictures.cpp
    src/pictures.h
    src/played.h
    src/position.h
    src/stage.cpp
    src/theme.h
    src/world.cpp
    src/world.h)
target_include_directories(tg_ui PUBLIC include PRIVATE src)
target_compile_features(tg_ui PUBLIC cxx_std_20)
target_link_libraries(tg_ui PUBLIC tg_core tg_engine hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage tg_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions.
add_executable(tg-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(tg-ui-snapshot)
target_link_libraries(tg-ui-snapshot PRIVATE tg_ui tg_engine tg_warnings)
