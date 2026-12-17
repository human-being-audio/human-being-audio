# Kindred's editor on the studio kit (hba_studio_kit): the model the plug-in implements, the stage, the deck and the
# macro bar.
add_library(kd_ui STATIC
    include/kd/ui/editor.h
    include/kd/ui/model.h
    src/deck.cpp
    src/editor.cpp
    src/kit_model.cpp
    src/map.cpp
    src/guide.cpp
    src/map.h
    src/maps_sheet.cpp
    src/mark.h
    src/pages.cpp
    src/panels.h
    src/stage.cpp
    src/theme.h)
target_include_directories(kd_ui PUBLIC include PRIVATE src)
target_compile_features(kd_ui PUBLIC cxx_std_20)
target_link_libraries(kd_ui PUBLIC kd_core hba_studio_kit PRIVATE hba_dsp visage kd_warnings)

# The off-screen harness: a synthetic library behind a model, shots and scripted sessions. Its name is written in this
# block alone: the ui.script tests and its own usage text read KD_UI_HARNESS.
add_executable(kd-kit-ui-snapshot tools/snapshot.cpp tools/fake_model.cpp tools/fake_model.h)
hba_build_for_host_only(kd-kit-ui-snapshot)
target_link_libraries(kd-kit-ui-snapshot PRIVATE kd_ui kd_warnings)
set(KD_UI_HARNESS kd-kit-ui-snapshot CACHE INTERNAL "The editor's off-screen harness")
target_compile_definitions(${KD_UI_HARNESS} PRIVATE KD_UI_HARNESS="${KD_UI_HARNESS}")
