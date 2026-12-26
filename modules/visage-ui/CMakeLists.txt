if(NOT TARGET hba_visage_ui)
    add_embedded_resources(hba_inter_fonts "hba_fonts.h" "hba::ui::fonts"
        "${CMAKE_CURRENT_SOURCE_DIR}/fonts/Inter-Regular.ttf;${CMAKE_CURRENT_SOURCE_DIR}/fonts/Inter-Medium.ttf;${CMAKE_CURRENT_SOURCE_DIR}/fonts/Inter-SemiBold.ttf")

    add_library(hba_visage_ui STATIC
        include/hba/ui/accessible_controls.h
        include/hba/ui/controls.h
        include/hba/ui/editor_size.h
        include/hba/ui/editor_window.h
        include/hba/ui/held_press.h
        include/hba/ui/menu.h
        include/hba/ui/menu_look.h
        include/hba/ui/movement_edit.h
        include/hba/ui/preset_menu.h
        include/hba/ui/theme.h
        include/hba/ui/touch_router.h
        src/menu.cpp
        src/movement_edit.cpp
        src/touch_router.cpp)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_sources(hba_visage_ui PRIVATE src/x11_file_drag.cpp)
        set_source_files_properties(src/x11_file_drag.cpp PROPERTIES COMPILE_DEFINITIONS VISAGE_LINUX=1)
    endif()
    target_include_directories(hba_visage_ui PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(hba_visage_ui PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(hba_visage_ui PRIVATE /W4 /WX)
    else()
        target_compile_options(hba_visage_ui PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
    endif()
    target_link_libraries(hba_visage_ui PUBLIC hba_dsp visage hba_inter_fonts)
endif()

# The studio kit: the controls, modulation gestures, macros, libraries and text field every editor is built from (see
# include/hba/kit/model.h). The plug-in host's headers link it, as StudioPluginEditor hosts a kit editor.
if(NOT TARGET hba_studio_kit)
    add_library(hba_studio_kit STATIC
        include/hba/kit/anim.h
        include/hba/kit/context.h
        include/hba/kit/controls.h
        include/hba/kit/deck.h
        include/hba/kit/deck_editor.h
        include/hba/kit/editor.h
        include/hba/kit/field.h
        include/hba/kit/finger_row.h
        include/hba/kit/graph.h
        include/hba/kit/hit.h
        include/hba/kit/hotspot.h
        include/hba/kit/learn.h
        include/hba/kit/leaves.h
        include/hba/kit/library.h
        include/hba/kit/macros.h
        include/hba/kit/mapping.h
        include/hba/kit/mod.h
        include/hba/kit/model.h
        include/hba/kit/motion.h
        include/hba/kit/motion_pages.h
        include/hba/kit/narrow.h
        include/hba/kit/page.h
        include/hba/kit/pads.h
        include/hba/kit/sample_engine.h
        include/hba/kit/play.h
        include/hba/kit/script.h
        include/hba/kit/shell.h
        include/hba/kit/snapshot_gestures.h
        include/hba/kit/snapshot_main.h
        include/hba/kit/snapshot_spectrum.h
        include/hba/kit/station_tabs.h
        include/hba/kit/studio_context.h
        include/hba/kit/text.h
        include/hba/kit/tip.h
        include/hba/kit/typed_model.h
        include/hba/kit/top_bar.h
        include/hba/kit/touch.h
        include/hba/kit/voicing.h
        include/hba/kit/wheel.h
        src/kit/controls.cpp
        src/kit/editor.cpp
        src/kit/field.cpp
        src/kit/graph.cpp
        src/kit/learn.cpp
        src/kit/library.cpp
        src/kit/macros.cpp
        src/kit/mapping.cpp
        src/kit/matrix.cpp
        src/kit/mod.cpp
        src/kit/model.cpp
        src/kit/motion.cpp
        src/kit/motion_page.cpp
        src/kit/narrow.cpp
        src/kit/page.cpp
        src/kit/script.cpp
        src/kit/shape_banks.cpp
        src/kit/shapes.cpp
        src/kit/shell.cpp
        src/kit/snapshot_main.cpp
        src/kit/station_tabs.cpp
        src/kit/text.cpp
        src/kit/tip.cpp
        src/kit/top_bar.cpp
        src/kit/touch.cpp
        src/kit/voicing.cpp
        src/kit/play.cpp
        src/kit/hit.cpp
        src/kit/sample_engine.cpp)
    target_include_directories(hba_studio_kit PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/include")
    target_compile_features(hba_studio_kit PUBLIC cxx_std_20)
    if(MSVC)
        target_compile_options(hba_studio_kit PRIVATE /W4 /WX)
    else()
        target_compile_options(hba_studio_kit PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow -Werror)
    endif()
    target_link_libraries(hba_studio_kit PUBLIC hba_visage_ui hba_core visage)
    # The harness's command line (src/kit/snapshot_main.cpp) reads a test preset's HBA_DISPLAY_SCALE with the tests'
    # helper. Only a harness calls it, so no plug-in's binary takes that object from the archive.
    target_link_libraries(hba_studio_kit PRIVATE hba_core_testing)
endif()
