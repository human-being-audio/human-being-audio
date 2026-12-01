add_embedded_resources(lg_ui_brand "lg_brand.h" "lg::ui::brand"
    "${PROJECT_SOURCE_DIR}/brand/logo/ligature-logotype-on-dark.svg;${PROJECT_SOURCE_DIR}/brand/logo/ligature-mark-on-dark.svg")

# The interface, built on the studio kit (modules/visage-ui, hba_studio_kit). The Ligature Link satellite keeps its
# own compact editor (link_editor.cpp, link_look.*).
add_library(lg_ui STATIC
    include/lg/ui/editor.h
    include/lg/ui/link_editor.h
    include/lg/ui/model.h
    src/deck.cpp
    src/deck.h
    src/deck_harmony.cpp
    src/deck_song.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/link_editor.cpp
    src/link_look.cpp
    src/link_look.h
    src/pages.cpp
    src/panels.h
    src/score.cpp
    src/score.h
    src/stage.cpp
    src/theme.cpp
    src/theme.h)

target_include_directories(lg_ui PUBLIC include)
target_compile_features(lg_ui PUBLIC cxx_std_20)
# The editor reads the engine's telemetry types, so it takes the engine's headers rather than its library: the plugin
# links lg_engine itself.
target_include_directories(lg_ui PUBLIC "${PROJECT_SOURCE_DIR}/engine/include")
target_link_libraries(lg_ui PUBLIC lg_core hba_visage_ui hba_studio_kit PRIVATE hba_dsp visage lg_ui_brand lg_warnings)

# The off-screen harness: the real engine behind a model, shots and scripted sessions; the UI tests use it too.
add_library(lg_ui_harness STATIC tools/fake_model.cpp tools/fake_model.h)
target_include_directories(lg_ui_harness PUBLIC tools src)
target_link_libraries(lg_ui_harness PUBLIC lg_ui lg_engine PRIVATE lg_warnings)
add_executable(lg-ui-snapshot tools/snapshot.cpp)
hba_build_for_host_only(lg-ui-snapshot)
target_link_libraries(lg-ui-snapshot PRIVATE lg_ui_harness lg_warnings)
